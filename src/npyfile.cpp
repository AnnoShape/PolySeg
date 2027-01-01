#include "npyfile.h"

#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

#include "numerictiff.h"

namespace npyfile
{

namespace
{

constexpr char kMagic[] = "\x93NUMPY";
constexpr int kMagicSize = 6;
// The header of a plain array has about 120 bytes; only structured types need more
constexpr quint32 kMaxHeaderLength = 65535;
constexpr int kMaxDimensions = 64;  // of NumPy
constexpr int kMaxDigits = 18;      // always fits into qint64

int SampleBytes(SampleType type)
{
  switch (type)
  {
    case SampleType::kUInt8:
      return 1;
    case SampleType::kUInt16:
    case SampleType::kInt16:
      return 2;
    case SampleType::kInt32:
    case SampleType::kFloat32:
      return 4;
    case SampleType::kFloat64:
      break;
  }
  return 8;
}

// The values of the three keys of a header.
struct Fields
{
  std::optional<QByteArray> descr;
  std::optional<bool> fortran_order;
  std::optional<std::vector<qint64>> shape;
};

enum class ParseStatus
{
  kOk,
  kDamaged,
  kStructured,  // descr is not a string
};

// Parser for the dict literal of a header. It goes once through the text, without recursion.
class HeaderParser
{
 public:
  explicit HeaderParser(const QByteArray& text) : text_(text) {}

  ParseStatus Parse(Fields* fields)
  {
    if (!Accept('{'))
      return ParseStatus::kDamaged;
    while (!Accept('}'))
    {
      QByteArray key;
      if (!ReadString(&key) || !Accept(':'))
        return ParseStatus::kDamaged;
      if (key == "descr" && !fields->descr.has_value())
      {
        if (Accept('[') || Accept('(') || Accept('{'))
          return ParseStatus::kStructured;
        QByteArray descr;
        if (!ReadString(&descr))
          return ParseStatus::kDamaged;
        fields->descr = descr;
      }
      else if (key == "fortran_order" && !fields->fortran_order.has_value())
      {
        if (AcceptWord("True"))
          fields->fortran_order = true;
        else if (AcceptWord("False"))
          fields->fortran_order = false;
        else
          return ParseStatus::kDamaged;
      }
      else if (key == "shape" && !fields->shape.has_value())
      {
        std::vector<qint64> shape;
        if (!ReadShape(&shape))
          return ParseStatus::kDamaged;
        fields->shape = std::move(shape);
      }
      else
      {
        return ParseStatus::kDamaged;  // another key, or one of the three twice
      }
      if (!Accept(',') && !At('}'))
        return ParseStatus::kDamaged;
    }
    SkipSpace();
    const bool complete =
        fields->descr.has_value() && fields->fortran_order.has_value() && fields->shape.has_value();
    return complete && pos_ == text_.size() ? ParseStatus::kOk : ParseStatus::kDamaged;
  }

 private:
  static bool IsDigit(char c) { return c >= '0' && c <= '9'; }

  void SkipSpace()
  {
    while (pos_ < text_.size() &&
           (text_[pos_] == ' ' || (text_[pos_] >= '\t' && text_[pos_] <= '\r')))
      ++pos_;
  }

  // True when the next character after white space is `c`.
  bool At(char c)
  {
    SkipSpace();
    return pos_ < text_.size() && text_[pos_] == c;
  }

  // The same, and goes past it.
  bool Accept(char c)
  {
    if (!At(c))
      return false;
    ++pos_;
    return true;
  }

  bool AcceptWord(const char* word)
  {
    SkipSpace();
    const QByteArrayView rest = QByteArrayView(text_).sliced(pos_);
    if (!rest.startsWith(word))
      return false;
    pos_ += static_cast<qsizetype>(qstrlen(word));
    return true;
  }

  // A string in single or double quotes. The format needs no escape sequences.
  bool ReadString(QByteArray* value)
  {
    const char quote = At('"') ? '"' : '\'';
    if (!Accept(quote))
      return false;
    const qsizetype end = text_.indexOf(quote, pos_);
    if (end < 0)
      return false;
    *value = text_.mid(pos_, end - pos_);
    pos_ = end + 1;
    return !value->contains('\\');
  }

  // A number without a sign. Python 2 may have written it as 480L.
  bool ReadNumber(qint64* value)
  {
    SkipSpace();
    const qsizetype start = pos_;
    *value = 0;
    while (pos_ < text_.size() && IsDigit(text_[pos_]))
    {
      if (pos_ - start >= kMaxDigits)
        return false;
      *value = *value * 10 + (text_[pos_++] - '0');
    }
    if (pos_ == start)
      return false;
    if (pos_ < text_.size() && text_[pos_] == 'L')
      ++pos_;
    return true;
  }

  // A tuple: (), (4,), (3, 4) or (3, 4,). A single number needs the comma, as in Python.
  bool ReadShape(std::vector<qint64>* shape)
  {
    if (!Accept('('))
      return false;
    bool comma = true;
    while (!Accept(')'))
    {
      qint64 number = 0;
      if (!comma || shape->size() >= kMaxDimensions || !ReadNumber(&number))
        return false;
      shape->push_back(number);
      comma = Accept(',');
    }
    return shape->size() != 1 || comma;
  }

  const QByteArray& text_;
  qsizetype pos_ = 0;
};

// Name of a data type for messages. Nothing of the file is quoted in them.
QString TypeName(const QByteArray& descr)
{
  const char kind = descr.size() > 1 ? descr[1] : '\0';
  bool ok = false;
  const int bytes = descr.mid(2).toInt(&ok);
  const QString bits = ok && bytes > 0 && bytes <= 64 ? QString::number(bytes * 8) : QString();
  switch (kind)
  {
    case 'b':
      return "bool";
    case 'i':
      return "int" + bits;
    case 'u':
      return "uint" + bits;
    case 'f':
      return "float" + bits;
    case 'c':
      return "complex" + bits;
    case 'S':
    case 'a':
    case 'U':
      return "text";
    case 'M':
    case 'm':
      return "dates or times";
    case 'V':
      return "raw bytes";
    default:
      return "an unknown data type";
  }
}

// Sets type and byte order; the reason when the data type is not supported.
QString ReadType(const QByteArray& descr, Header* header)
{
  const char order = descr.isEmpty() ? '\0' : descr[0];
  const QByteArray type = descr.mid(1);
  if (type.startsWith('O'))
    return "The array holds Python objects (pickle). They can run code when they are loaded, so "
           "PolySeg never reads them";
  if (type == "u1")
    header->type = SampleType::kUInt8;
  else if (type == "u2")
    header->type = SampleType::kUInt16;
  else if (type == "i2")
    header->type = SampleType::kInt16;
  else if (type == "i4")
    header->type = SampleType::kInt32;
  else if (type == "f4")
    header->type = SampleType::kFloat32;
  else if (type == "f8")
    header->type = SampleType::kFloat64;
  else
    return QString(
               "The array holds %1; supported are uint8, uint16, int16, int32, float32 and "
               "float64")
        .arg(TypeName(descr));
  header->big_endian = order == '>';
  // One byte has no order: NumPy writes '|', some other programs '<'
  if (order != '<' && order != '>' && !(order == '|' && header->type == SampleType::kUInt8))
    return "The NumPy header does not name the byte order of the values (little or big endian)";
  return {};
}

// Sets the image size; the reason when the array is not one image. No multiplication here can
// overflow: both sides are checked first.
QString ReadSize(std::vector<qint64> shape, Header* header)
{
  QStringList sides;
  for (const qint64 side : shape)
    sides.append(QString::number(side));
  const QString text = "(" + sides.join(", ") + (sides.size() == 1 ? ",)" : ")");
  // One band, written last or first
  if (shape.size() == 3 && shape.back() == 1)
    shape.pop_back();
  else if (shape.size() == 3 && shape.front() == 1)
    shape.erase(shape.begin());
  if (shape.size() != 2)
    return QString(
               "The array has the shape %1; only two-dimensional arrays (height, width) can be "
               "annotated")
        .arg(text);
  const qint64 height = shape[0];
  const qint64 width = shape[1];
  if (width == 0 || height == 0)
    return QString("The array is empty: its shape is %1").arg(text);
  const QString size = QString("The image is %1 x %2 pixels").arg(width).arg(height);
  if (width > kMaxSide || height > kMaxSide)
    return size + QString("; the largest supported side is %1").arg(kMaxSide);
  if (width * height > numerictiff::kMaxPixels)
    return size + QString("; NumPy files may have up to %1 pixels").arg(numerictiff::kMaxPixels);
  header->size = QSize(static_cast<int>(width), static_cast<int>(height));
  return {};
}

// Reads the header into `header` and returns why the file is refused.
QString ReadFrom(QFile* file, Header* header)
{
  const QString kDamaged = "The NumPy header cannot be read: the file is truncated or damaged";
  const QByteArray start = file->read(kMagicSize + 2);
  if (!start.startsWith(QByteArrayView(kMagic, kMagicSize)))
    return "This is not a NumPy .npy file";
  if (start.size() < kMagicSize + 2)
    return kDamaged;
  const int major = static_cast<quint8>(start[kMagicSize]);
  const int minor = static_cast<quint8>(start[kMagicSize + 1]);
  if (major < 1 || major > 3 || minor != 0)
    return QString("The file has version %1.%2 of the NumPy format; supported are 1.0, 2.0 and 3.0")
        .arg(major)
        .arg(minor);

  const int length_size = major == 1 ? 2 : 4;
  const QByteArray length_bytes = file->read(length_size);
  if (length_bytes.size() != length_size)
    return kDamaged;
  const quint32 length = major == 1 ? qFromLittleEndian<quint16>(length_bytes.constData())
                                    : qFromLittleEndian<quint32>(length_bytes.constData());
  if (length > kMaxHeaderLength)
    return QString("The NumPy header claims %1 bytes; up to %2 are supported")
        .arg(length)
        .arg(kMaxHeaderLength);
  header->data_offset = qint64{kMagicSize} + 2 + length_size + length;
  if (header->data_offset > file->size())
    return kDamaged;
  const QByteArray text = file->read(length);
  Fields fields;
  const ParseStatus status = text.size() == static_cast<qsizetype>(length)
                                 ? HeaderParser(text).Parse(&fields)
                                 : ParseStatus::kDamaged;
  if (status == ParseStatus::kStructured)
    return "The array has a structured data type (several fields per element); save one field as "
           "its own array";
  if (status != ParseStatus::kOk || !fields.descr || !fields.fortran_order || !fields.shape)
    return kDamaged;

  const QString type_problem = ReadType(*fields.descr, header);
  if (!type_problem.isEmpty())
    return type_problem;
  const QString size_problem = ReadSize(*fields.shape, header);
  if (!size_problem.isEmpty())
    return size_problem;
  header->fortran_order = *fields.fortran_order;

  const qint64 expected =
      qint64{header->size.width()} * header->size.height() * SampleBytes(header->type);
  const qint64 present = file->size() - header->data_offset;
  if (present < expected)
    return QString("The file is truncated: the array needs %1 bytes, the file has %2")
        .arg(expected)
        .arg(present);
  if (present > expected)
    return QString(
               "The file has %1 bytes after the array: it is damaged or holds several arrays; save "
               "each array to its own file")
        .arg(present - expected);
  return {};
}

// Converts `count` stored numbers to float32, writing every `step`-th element of `out`. T is the
// stored type.
template <typename T>
void Convert(const char* bytes, int count, bool big_endian, const std::optional<double>& nodata,
             float* out, qsizetype step)
{
  constexpr double kMax = std::numeric_limits<float>::max();
  std::optional<double> missing = nodata;
  // Compared as float32: a number typed as 0.1 means the float32 nearest to it
  if (missing.has_value() && std::is_same_v<T, float>)
    missing = static_cast<double>(static_cast<float>(std::clamp(*missing, -kMax, kMax)));
  for (int i = 0; i < count; ++i)
  {
    const char* at = bytes + static_cast<qsizetype>(i) * static_cast<qsizetype>(sizeof(T));
    const T stored = big_endian ? qFromBigEndian<T>(at) : qFromLittleEndian<T>(at);
    const auto value = static_cast<double>(stored);  // exact for every supported type
    // The first comparison is false for NaN as well
    const bool valid = std::abs(value) <= kMax && !(missing.has_value() && value == *missing);
    out[i * step] = valid ? static_cast<float>(value) : std::numeric_limits<float>::quiet_NaN();
  }
}

}  // namespace

bool HasNpySuffix(const QString& file)
{
  return QFileInfo(file).suffix().compare("npy", Qt::CaseInsensitive) == 0;
}

Header ReadHeader(const QString& path)
{
  Header header;
  QFile file(path);
  header.problem = file.open(QIODevice::ReadOnly) ? ReadFrom(&file, &header)
                                                  : "Cannot open file: " + file.errorString();
  return header;
}

std::vector<float> ReadValues(const QString& path, const Header& header,
                              const std::optional<double>& nodata, QString* error)
{
  auto convert = &Convert<double>;
  switch (header.type)
  {
    case SampleType::kUInt8:
      convert = &Convert<quint8>;
      break;
    case SampleType::kUInt16:
      convert = &Convert<quint16>;
      break;
    case SampleType::kInt16:
      convert = &Convert<qint16>;
      break;
    case SampleType::kInt32:
      convert = &Convert<qint32>;
      break;
    case SampleType::kFloat32:
      convert = &Convert<float>;
      break;
    case SampleType::kFloat64:
      break;
  }

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly) || !file.seek(header.data_offset))
  {
    *error = "Cannot open file: " + file.errorString();
    return {};
  }
  const int width = header.size.width();
  const int height = header.size.height();
  std::vector<float> values(static_cast<size_t>(width) * height);
  // A line is a row, or a column in Fortran order
  const int lines = header.fortran_order ? width : height;
  const int length = header.fortran_order ? height : width;
  const qsizetype line_start = header.fortran_order ? 1 : width;
  const qsizetype step = header.fortran_order ? width : 1;
  const qint64 line_bytes = qint64{length} * SampleBytes(header.type);
  for (int line = 0; line < lines; ++line)
  {
    const QByteArray bytes = file.read(line_bytes);
    if (bytes.size() != line_bytes)
    {
      *error = "The file is truncated or cannot be read";
      return {};
    }
    convert(bytes.constData(), length, header.big_endian, nodata, values.data() + line * line_start,
            step);
  }
  return values;
}

}  // namespace npyfile
