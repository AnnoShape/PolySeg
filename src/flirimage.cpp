#include "flirimage.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMap>
#include <QtEndian>

#include <cmath>
#include <cstdlib>
#include <limits>

#include "numerictiff.h"

namespace flirimage
{

namespace
{

constexpr double kZeroCelsius = 273.15;
constexpr int kMaxSide = 32767;  // largest side of a QPixmap
constexpr quint32 kMaxRecords = 4096;
constexpr quint16 kRawDataRecord = 1;
constexpr quint16 kCameraRecord = 32;
constexpr qsizetype kRawHeaderSize = 32;
constexpr qsizetype kCameraSize = 0x310;  // up to the last parameter read here
constexpr char kPngSignature[] = "\x89PNG\r\n\x1a\n";

// Number at `offset`, which the caller has checked.
template <typename T>
T Read(const QByteArray& bytes, qsizetype offset, bool big_endian)
{
  const char* at = bytes.constData() + offset;
  return big_endian ? qFromBigEndian<T>(at) : qFromLittleEndian<T>(at);
}

// Joins the FFF record from its parts in the APP1 segments; empty when there is none or a part
// is missing.
QByteArray ReadFff(QIODevice* device)
{
  if (device->read(2) != QByteArray("\xff\xd8", 2))
    return {};
  QMap<int, QByteArray> parts;
  int last = -1;
  while (true)
  {
    char byte = 0;
    if (!device->getChar(&byte) || byte != '\xff')
      break;
    while (byte == '\xff' && device->getChar(&byte))  // fill bytes before the marker
    {
    }
    const auto marker = static_cast<quint8>(byte);
    if (marker == 0xda || marker == 0xd9 || marker == 0xff)  // picture, end, or cut off
      break;
    const QByteArray length_bytes = device->read(2);
    if (length_bytes.size() < 2)
      break;
    const int length = Read<quint16>(length_bytes, 0, true) - 2;
    if (length < 0)
      break;
    if (marker != 0xe1)
    {
      if (device->skip(length) != length)
        break;
      continue;
    }
    const QByteArray segment = device->read(length);
    if (segment.size() != length)
      break;
    // "FLIR", 0, version 1, number of the part, number of the last part
    if (length >= 8 && segment.startsWith(QByteArray("FLIR\0\1", 6)))
    {
      parts.insert(static_cast<quint8>(segment[6]), segment.mid(8));
      last = static_cast<quint8>(segment[7]);
    }
  }
  if (last < 0 || parts.size() != last + 1 || parts.lastKey() != last)
    return {};
  QByteArray fff;
  for (const QByteArray& part : parts)
    fff += part;
  return fff;
}

// The first record of the type; empty when it is missing or reaches past the end.
QByteArray Record(const QByteArray& fff, quint16 type)
{
  constexpr qsizetype kHeaderSize = 0x20;
  constexpr qsizetype kEntrySize = 32;
  if (fff.size() < kHeaderSize || !fff.startsWith(QByteArray("FFF\0", 4)))
    return {};
  const auto version_fits = [&fff](bool big_endian)
  {
    const auto version = Read<quint32>(fff, 0x14, big_endian);
    return version >= 100 && version < 200;
  };
  const bool big_endian = version_fits(true);
  if (!big_endian && !version_fits(false))
    return {};
  const qsizetype directory = Read<quint32>(fff, 0x18, big_endian);
  const quint32 count = qMin(Read<quint32>(fff, 0x1c, big_endian), kMaxRecords);
  for (quint32 i = 0; i < count; ++i)
  {
    const qsizetype entry = directory + static_cast<qsizetype>(i) * kEntrySize;
    if (entry + kEntrySize > fff.size())
      break;
    if (Read<quint16>(fff, entry, big_endian) != type)
      continue;
    const qsizetype offset = Read<quint32>(fff, entry + 12, big_endian);
    const qsizetype length = Read<quint32>(fff, entry + 16, big_endian);
    return offset + length <= fff.size() ? fff.mid(offset, length) : QByteArray();
  }
  return {};
}

// Both records start with the number 2, which tells their byte order.
std::optional<bool> IsBigEndian(const QByteArray& record)
{
  for (const bool big_endian : {false, true})
  {
    if (Read<quint16>(record, 0, big_endian) == 2)
      return big_endian;
  }
  return std::nullopt;
}

std::optional<Camera> ParseCamera(const QByteArray& record)
{
  if (record.size() < kCameraSize)
    return std::nullopt;
  const std::optional<bool> big_endian = IsBigEndian(record);
  if (!big_endian.has_value())
    return std::nullopt;
  const auto real = [&](qsizetype offset)
  { return static_cast<double>(Read<float>(record, offset, *big_endian)); };
  Camera camera;
  camera.emissivity = real(0x20);
  camera.distance = real(0x24);
  camera.reflected = real(0x28);
  camera.atmosphere = real(0x2c);
  camera.window = real(0x30);
  camera.window_transmission = real(0x34);
  camera.humidity = real(0x3c);
  camera.r1 = real(0x58);
  camera.b = real(0x5c);
  camera.f = real(0x60);
  camera.alpha1 = real(0x70);
  camera.alpha2 = real(0x74);
  camera.beta1 = real(0x78);
  camera.beta2 = real(0x7c);
  camera.x = real(0x80);
  camera.o = Read<qint32>(record, 0x308, *big_endian);
  camera.r2 = real(0x30c);
  return camera;
}

// Transmission of the air over half the distance; the formula applies it on both sides of an
// external window.
double HalfAirTransmission(const Camera& camera)
{
  const double t = camera.atmosphere - kZeroCelsius;
  const double water = camera.humidity * std::exp(1.5587 + 0.06939 * t - 0.00027816 * t * t +
                                                  0.00000068455 * t * t * t);
  const double path = std::sqrt(camera.distance / 2.0);
  const double root = std::sqrt(water);
  return camera.x * std::exp(-path * (camera.alpha1 + camera.beta1 * root)) +
         (1.0 - camera.x) * std::exp(-path * (camera.alpha2 + camera.beta2 * root));
}

// The raw count of a black body at `kelvin`.
double RawAt(const Camera& camera, double kelvin)
{
  return camera.r1 / (camera.r2 * (std::exp(camera.b / kelvin) - camera.f)) - camera.o;
}

// Raw counts to temperatures with everything that does not depend on the pixel computed once.
class Converter
{
 public:
  explicit Converter(const Camera& camera) : camera_(camera)
  {
    const double air = HalfAirTransmission(camera);
    const double window = camera.window_transmission;
    const double emissivity = camera.emissivity;
    const double from_air = RawAt(camera, camera.atmosphere);
    gain_ = 1.0 / (emissivity * air * window * air);
    background_ = (1.0 - emissivity) / emissivity * RawAt(camera, camera.reflected) +
                  (1.0 - air) / (emissivity * air) * from_air +
                  (1.0 - window) / (emissivity * air * window) * RawAt(camera, camera.window) +
                  (1.0 - air) * gain_ * from_air;
  }

  double Celsius(double raw) const
  {
    const double object = raw * gain_ - background_;
    const double kelvin =
        camera_.b / std::log(camera_.r1 / (camera_.r2 * (object + camera_.o)) + camera_.f);
    // Below the coldest signal the logarithm has no value or a negative one
    return std::isfinite(kelvin) && kelvin > 0.0 ? kelvin - kZeroCelsius
                                                 : std::numeric_limits<double>::quiet_NaN();
  }

 private:
  Camera camera_;
  double gain_ = 1.0;
  double background_ = 0.0;
};

bool IsUsable(const Camera& camera)
{
  const auto fraction = [](double value) { return value > 0.0 && value <= 1.0; };
  const auto positive = [](double value) { return value > 0.0 && std::isfinite(value); };
  if (!fraction(camera.emissivity) || !fraction(camera.window_transmission) ||
      !positive(camera.r1) || !positive(camera.r2) || !positive(camera.b) ||
      !positive(camera.reflected) || !positive(camera.atmosphere) || !positive(camera.window) ||
      !(camera.distance >= 0.0) || !(camera.humidity >= 0.0))
    return false;
  const double air = HalfAirTransmission(camera);
  return positive(air) && std::isfinite(Converter(camera).Celsius(RawAt(camera, 300.0)));
}

// Sum of the steps between neighbours in a row. With the two bytes of each pixel exchanged a
// picture turns into noise, so the right order has the smaller sum.
qint64 Roughness(const std::vector<quint16>& pixels, int width)
{
  qint64 sum = 0;
  for (size_t i = 1; i < pixels.size(); ++i)
  {
    if (i % static_cast<size_t>(width) != 0)
      sum += std::abs(static_cast<int>(pixels[i]) - static_cast<int>(pixels[i - 1]));
  }
  return sum;
}

// The raw counts of the PNG; empty when it cannot be decoded. Most cameras write the bytes of a
// pixel in the wrong order, some in the right one.
std::vector<quint16> DecodePng(const Frame& frame)
{
  const QImage image = QImage::fromData(frame.raw, "PNG");
  if (image.format() != QImage::Format_Grayscale16 || image.size() != frame.size)
    return {};
  std::vector<quint16> pixels;
  pixels.reserve(static_cast<size_t>(image.width()) * image.height());
  for (int y = 0; y < image.height(); ++y)
  {
    const auto* line = reinterpret_cast<const quint16*>(image.constScanLine(y));
    pixels.insert(pixels.end(), line, line + image.width());
  }
  std::vector<quint16> swapped(pixels.size());
  for (size_t i = 0; i < pixels.size(); ++i)
    swapped[i] = qbswap(pixels[i]);
  return Roughness(pixels, image.width()) < Roughness(swapped, image.width()) ? pixels : swapped;
}

}  // namespace

bool HasJpegSuffix(const QString& file)
{
  const QString suffix = QFileInfo(file).suffix();
  return suffix.compare("jpg", Qt::CaseInsensitive) == 0 ||
         suffix.compare("jpeg", Qt::CaseInsensitive) == 0;
}

std::optional<Frame> ReadFrame(const QString& path)
{
  QFile file(path);
  if (!HasJpegSuffix(path) || !file.open(QIODevice::ReadOnly))
    return std::nullopt;
  const QByteArray fff = ReadFff(&file);
  const QByteArray record = Record(fff, kRawDataRecord);
  const std::optional<Camera> camera = ParseCamera(Record(fff, kCameraRecord));
  if (record.size() <= kRawHeaderSize || !camera.has_value() || !IsUsable(*camera))
    return std::nullopt;
  const std::optional<bool> big_endian = IsBigEndian(record);
  if (!big_endian.has_value())
    return std::nullopt;

  Frame frame;
  frame.big_endian = *big_endian;
  frame.camera = *camera;
  const int width = Read<quint16>(record, 2, *big_endian);
  const int height = Read<quint16>(record, 4, *big_endian);
  const qint64 pixels = static_cast<qint64>(width) * height;
  if (width < 2 || height < 2 || width > kMaxSide || height > kMaxSide ||
      pixels > numerictiff::kMaxPixels)
    return std::nullopt;
  frame.size = QSize(width, height);
  frame.raw = record.mid(kRawHeaderSize);
  frame.is_png = frame.raw.startsWith(kPngSignature);
  if (!frame.is_png && frame.raw.size() < pixels * 2)
    return std::nullopt;
  return frame;
}

double Temperature(const Camera& camera, double raw)
{
  return Converter(camera).Celsius(raw);
}

std::vector<float> Temperatures(const Frame& frame, QString* error)
{
  std::vector<quint16> raw;
  if (frame.is_png)
  {
    raw = DecodePng(frame);
    if (raw.empty())
    {
      *error = "The sensor data of the FLIR image is damaged";
      return {};
    }
  }
  else
  {
    raw.resize(static_cast<size_t>(frame.size.width()) * frame.size.height());
    for (size_t i = 0; i < raw.size(); ++i)
      raw[i] = Read<quint16>(frame.raw, static_cast<qsizetype>(i) * 2, frame.big_endian);
  }
  const Converter converter(frame.camera);
  std::vector<float> table(std::numeric_limits<quint16>::max() + size_t{1});
  for (size_t i = 0; i < table.size(); ++i)
    table[i] = static_cast<float>(converter.Celsius(static_cast<double>(i)));
  std::vector<float> values;
  values.reserve(raw.size());
  for (const quint16 count : raw)
    values.push_back(table[count]);
  return values;
}

}  // namespace flirimage
