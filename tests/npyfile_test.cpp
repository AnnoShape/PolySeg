#include "npyfile.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "npyfixture.h"

namespace
{

using npyfile::Header;
using npyfile::SampleType;
using npyfixture::Dict;

class NpyFileTest : public ::testing::Test
{
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.isValid()); }

  Header Read(const QByteArray& bytes)
  {
    QFile file(Path());
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    file.close();
    return npyfile::ReadHeader(Path());
  }

  // The file with this dict and `data` zero bytes of elements.
  QString Problem(const QByteArray& dict, int data = 0)
  {
    return Read(npyfixture::Header(dict) + QByteArray(data, '\0')).problem;
  }

  std::vector<float> Values(const QByteArray& bytes, std::optional<double> nodata = std::nullopt)
  {
    const Header header = Read(bytes);
    EXPECT_EQ(header.problem, "");
    QString error;
    const std::vector<float> values = npyfile::ReadValues(Path(), header, nodata, &error);
    EXPECT_EQ(error, "");
    return values;
  }

  QString Path() const { return dir_.filePath("a.npy"); }

  QTemporaryDir dir_;
};

// The 2 x 3 array (1, 2, 3), (4, 5, 6) in one type, both byte orders and both element orders.
template <typename T>
void CheckType(const std::function<std::vector<float>(const QByteArray&)>& values)
{
  for (const bool big_endian : {false, true})
  {
    const QByteArray descr = npyfixture::Descr<T>(big_endian);
    SCOPED_TRACE(descr.toStdString());
    const std::vector<float> expected{1, 2, 3, 4, 5, 6};
    EXPECT_EQ(values(npyfixture::Header(Dict(descr, "(2, 3)")) +
                     npyfixture::Elements<T>({1, 2, 3, 4, 5, 6}, big_endian)),
              expected);
    EXPECT_EQ(values(npyfixture::Header(Dict(descr, "(2, 3)", true)) +
                     npyfixture::Elements<T>({1, 4, 2, 5, 3, 6}, big_endian)),
              expected);
  }
}

}  // namespace

TEST_F(NpyFileTest, TypesAndOrders)
{
  const auto values = [this](const QByteArray& bytes) { return Values(bytes); };
  CheckType<quint8>(values);
  CheckType<quint16>(values);
  CheckType<qint16>(values);
  CheckType<qint32>(values);
  CheckType<float>(values);
  CheckType<double>(values);

  // The ends of the integer types
  EXPECT_EQ(Values(npyfixture::Npy<quint8>({0, 255}, 2, 1)), (std::vector<float>{0, 255}));
  EXPECT_EQ(Values(npyfixture::Npy<quint16>({0, 65535}, 2, 1)), (std::vector<float>{0, 65535}));
  EXPECT_EQ(Values(npyfixture::Npy<qint16>({-32768, 32767}, 2, 1)),
            (std::vector<float>{-32768, 32767}));
  constexpr qint32 kMin = std::numeric_limits<qint32>::min();
  constexpr qint32 kMax = std::numeric_limits<qint32>::max();
  EXPECT_EQ(Values(npyfixture::Npy<qint32>({kMin, kMax}, 2, 1)),
            (std::vector<float>{-2147483648.0f, 2147483648.0f}));
  // Some programs name a byte order for single bytes too
  EXPECT_EQ(Values(npyfixture::Header(Dict("<u1", "(1, 2)")) + "\x01\x02"),
            (std::vector<float>{1, 2}));
}

// Files written by NumPy 2.3.5 with numpy.lib.format.write_array().
TEST_F(NpyFileTest, FilesOfNumPy)
{
  const std::vector<float> expected{1, 2, 3, 250, 5, 6};
  const auto check = [&](const char* base64, SampleType type, bool fortran)
  {
    const QByteArray bytes = QByteArray::fromBase64(base64);
    const Header header = Read(bytes);
    EXPECT_EQ(header.size, QSize(3, 2));
    EXPECT_EQ(header.type, type);
    EXPECT_EQ(header.fortran_order, fortran);
    EXPECT_EQ(header.data_offset, 128);
    EXPECT_EQ(Values(bytes), expected);
  };
  // float32, 1.0
  check(
      "k05VTVBZAQB2AHsnZGVzY3InOiAnPGY0JywgJ2ZvcnRyYW5fb3JkZXInOiBGYWxzZSwgJ3NoYXBlJzogKDIsIDMp"
      "LCB9ICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgIAoAAIA/"
      "AAAAQAAAQEAAAHpDAACgQAAAwEA=",
      SampleType::kFloat32, false);
  // int16, big endian, Fortran order, 1.0
  check(
      "k05VTVBZAQB2AHsnZGVzY3InOiAnPmkyJywgJ2ZvcnRyYW5fb3JkZXInOiBUcnVlLCAnc2hhcGUnOiAoMiwgMyks"
      "IH0gICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgIAoAAQD6"
      "AAIABQADAAY=",
      SampleType::kInt16, true);
  // float64, 2.0
  check(
      "k05VTVBZAgB0AAAAeydkZXNjcic6ICc8ZjgnLCAnZm9ydHJhbl9vcmRlcic6IEZhbHNlLCAnc2hhcGUnOiAoMiwg"
      "MyksIH0gICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgIAoAAAAA"
      "AADwPwAAAAAAAABAAAAAAAAACEAAAAAAAEBvQAAAAAAAABRAAAAAAAAAGEA=",
      SampleType::kFloat64, false);
  // uint8, shape (2, 3, 1), 3.0
  check(
      "k05VTVBZAwB0AAAAeydkZXNjcic6ICd8dTEnLCAnZm9ydHJhbl9vcmRlcic6IEZhbHNlLCAnc2hhcGUnOiAoMiwg"
      "MywgMSksIH0gICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgIAoBAgP6"
      "BQY=",
      SampleType::kUInt8, false);

  // An object array [[1, None]] with its pickle
  const Header object = Read(QByteArray::fromBase64(
      "k05VTVBZAQB2AHsnZGVzY3InOiAnfE8nLCAnZm9ydHJhbl9vcmRlcic6IEZhbHNlLCAnc2hhcGUnOiAoMSwgMiks"
      "IH0gICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgIAqABJWP"
      "AAAAAAAAAIwWbnVtcHkuX2NvcmUubXVsdGlhcnJheZSMDF9yZWNvbnN0cnVjdJSTlIwFbnVtcHmUjAduZGFycmF5"
      "lJOUSwCFlEMBYpSHlFKUKEsBSwFLAoaUaAOMBWR0eXBllJOUjAJPOJSJiIeUUpQoSwOMAXyUTk5OSv////9K////"
      "/0s/dJRiiV2UKEsBTmV0lGIu"));
  EXPECT_TRUE(object.problem.contains("pickle")) << object.problem.toStdString();
  // A structured array with two fields
  const Header fields = Read(QByteArray::fromBase64(
      "k05VTVBZAQB2AHsnZGVzY3InOiBbKCdhJywgJzxmNCcpLCAoJ2InLCAnPGkyJyldLCAnZm9ydHJhbl9vcmRlcic6"
      "IEZhbHNlLCAnc2hhcGUnOiAoMSwgMSksIH0gICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgICAgIAoAAAAA"
      "AAA="));
  EXPECT_TRUE(fields.problem.contains("structured")) << fields.problem.toStdString();
}

// Any order of the keys, any white space, either quotes, no last comma, numbers of Python 2.
TEST_F(NpyFileTest, HeaderSpellings)
{
  for (const char* dict :
       {"{'shape':(1,2),'descr':'|u1','fortran_order':False}",
        " \t{ \"fortran_order\" : False , \"shape\" : ( 1 , 2 , ) , \"descr\" : \"|u1\" , } \n",
        "{'descr': '|u1', 'fortran_order': False, 'shape': (1L, 2L), }"})
  {
    const Header header = Read(npyfixture::Header(dict) + "ab");
    EXPECT_EQ(header.problem, "") << dict;
    EXPECT_EQ(header.size, QSize(2, 1)) << dict;
  }
}

TEST_F(NpyFileTest, Shapes)
{
  const auto size = [this](const char* shape)
  { return Read(npyfixture::Header(Dict("|u1", shape)) + QByteArray(6, '\0')).size; };
  EXPECT_EQ(size("(2, 3)"), QSize(3, 2));
  EXPECT_EQ(size("(2, 3, 1)"), QSize(3, 2));
  EXPECT_EQ(size("(1, 2, 3)"), QSize(3, 2));
  EXPECT_EQ(size("(1, 6, 1)"), QSize(6, 1));
  EXPECT_EQ(size("(1, 1, 6)"), QSize(6, 1));

  for (const char* shape : {"()", "(6,)", "(2, 3, 4)", "(1, 1, 2, 3)", "(3, 2, 2)"})
  {
    const QString problem = Problem(Dict("|u1", shape), 6);
    EXPECT_TRUE(problem.contains(QString("shape %1;").arg(shape))) << problem.toStdString();
  }
  EXPECT_TRUE(Problem(Dict("|u1", "(0, 3)")).contains("empty"));
  EXPECT_TRUE(Problem(Dict("|u1", "(3, 0, 1)")).contains("empty"));
}

// Claimed sizes are refused before anything is allocated or multiplied out of range.
TEST_F(NpyFileTest, Limits)
{
  EXPECT_TRUE(Problem(Dict("<f8", "(32768, 1)")).contains("largest supported side"));
  EXPECT_TRUE(Problem(Dict("<f8", "(999999999999999999, 999999999999999999)"))
                  .contains("largest supported side"));
  EXPECT_TRUE(Problem(Dict("<f8", "(1, 1000000000000000000)")).contains("damaged"));
  EXPECT_TRUE(Problem(Dict("<f8", "(32767, 32767)")).contains("33554432 pixels"));
  EXPECT_TRUE(Problem(Dict("<f8", "(4096, 8192)")).contains("needs 268435456 bytes"));
  EXPECT_TRUE(Problem(Dict("|u1", "(" + QByteArray("1, ").repeated(65) + ")")).contains("damaged"));
}

TEST_F(NpyFileTest, RefusedTypesAreNamed)
{
  const std::vector<std::pair<const char*, const char*>> types{
      {"|b1", "bool"},    {"|i1", "int8"},         {"<i8", "int64"},      {"<u4", "uint32"},
      {"<f2", "float16"}, {"<f16", "float128"},    {"<c8", "complex64"},  {"<U5", "text"},
      {"|S3", "text"},    {"<M8[ns]", "dates"},    {"|V8", "raw bytes"},  {"", "unknown data type"},
      {"<x4", "unknown"}, {"=f4", "byte order"},   {"|f4", "byte order"}, {"|O", "pickle"},
      {"f4", "unknown"},  {"<f4x", "holds float;"}};
  for (const auto& [descr, expected] : types)
  {
    const QString problem = Problem(Dict(descr, "(1, 1)"), 16);
    EXPECT_TRUE(problem.contains(expected)) << descr << ": " << problem.toStdString();
  }
  // Also when the structured type is not written as a list
  EXPECT_TRUE(Problem("{'descr': ('<f4', (2,)), 'fortran_order': False, 'shape': (1, 1), }")
                  .contains("structured"));
}

TEST_F(NpyFileTest, DamagedHeaders)
{
  for (const char* dict :
       {"",
        "{",
        "}",
        "{}",
        "[1]",
        "{'descr'",
        "{'descr'}",
        "{'descr': }",
        "{'descr': '<f4}",
        "{'descr': <f4}",
        "{'descr': '<f4', 'fortran_order': False, }",
        "{'descr': '<f4', 'fortran_order': 0, 'shape': (1, 1), }",
        "{'descr': '<f4', 'fortran_order': Falsey, 'shape': (1, 1), }",
        "{'descr': '<f4' 'fortran_order': False, 'shape': (1, 1), }",
        "{'descr': '<f4', 'descr': '<f4', 'fortran_order': False, 'shape': (1, 1), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1, 1), 'more': 1, }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1, 1), } + 1",
        "{'descr': '<\\x664', 'fortran_order': False, 'shape': (1, 1), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (-1, 1), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1.0, 1), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1 1), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (,), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1), }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': [1, 1], }",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1, 1",
        "{'descr': '<f4', 'fortran_order': False, 'shape': (1, 1),, }",
        "__import__('os').system('true')"})
  {
    const QString problem = Problem(dict, 4);
    EXPECT_TRUE(problem.contains("damaged")) << dict << ": " << problem.toStdString();
  }

  const QByteArray whole = npyfixture::Npy<float>({1, 2}, 2, 1);
  for (const int length : {0, 5, 6, 7, 8, 9, 10, 50, 127, 128, 135})
    EXPECT_FALSE(Read(whole.left(length)).problem.isEmpty()) << length;
  EXPECT_TRUE(Read(whole.left(135)).problem.contains("truncated"));
  EXPECT_TRUE(Read(whole + "x").problem.contains("1 bytes after the array"));
  EXPECT_TRUE(Read(whole + whole).problem.contains("several arrays"));
  EXPECT_TRUE(Read("PK\x03\x04 an .npz file").problem.contains("not a NumPy"));

  QByteArray version = whole;
  version[6] = 4;
  EXPECT_TRUE(Read(version).problem.contains("version 4.0"));
  version[6] = 1;
  version[7] = 1;
  EXPECT_TRUE(Read(version).problem.contains("version 1.1"));
  // A header of 4 GB
  EXPECT_TRUE(Read(QByteArray("\x93NUMPY\x02\x00\xff\xff\xff\xff", 12) + whole)
                  .problem.contains("4294967295 bytes"));

  EXPECT_TRUE(npyfile::ReadHeader(dir_.filePath("missing.npy")).problem.startsWith("Cannot open"));
}

TEST_F(NpyFileTest, MissingValues)
{
  constexpr double kInf = std::numeric_limits<double>::infinity();
  constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
  const auto missing = [this](const QByteArray& bytes, std::optional<double> nodata = std::nullopt)
  {
    std::vector<int> found;
    const std::vector<float> values = Values(bytes, nodata);
    for (size_t i = 0; i < values.size(); ++i)
    {
      if (std::isnan(values[i]))
        found.push_back(static_cast<int>(i));
    }
    return found;
  };
  // Also float64 numbers that float32 cannot hold
  EXPECT_EQ(missing(npyfixture::Npy<double>({1, kNan, kInf, -kInf, 1e39, -1e300, 1e-300}, 7, 1)),
            (std::vector<int>{1, 2, 3, 4, 5}));
  EXPECT_EQ(missing(npyfixture::Npy<float>({1, std::nanf(""), HUGE_VALF}, 3, 1)),
            (std::vector<int>{1, 2}));

  // The NoData value is compared before the conversion: 16777216 is the same float32 as 16777217
  EXPECT_EQ(missing(npyfixture::Npy<qint32>({16777216, 16777217}, 2, 1), 16777217.0),
            (std::vector<int>{1}));
  EXPECT_EQ(missing(npyfixture::Npy<double>({0.1, 0.1 + 1e-12}, 2, 1), 0.1), (std::vector<int>{0}));
  EXPECT_EQ(missing(npyfixture::Npy<float>({0.1f, 0.2f}, 2, 1), 0.1), (std::vector<int>{0}));
  EXPECT_EQ(missing(npyfixture::Npy<float>({1, std::numeric_limits<float>::max()}, 2, 1), 1e300),
            (std::vector<int>{1}));
  EXPECT_EQ(missing(npyfixture::Npy<quint8>({0, 255}, 2, 1), 255.0), (std::vector<int>{1}));
}

// The file was replaced between ReadHeader() and ReadValues().
TEST_F(NpyFileTest, FileChangedAfterTheHeaderWasRead)
{
  const QByteArray whole = npyfixture::Npy<float>({1, 2, 3, 4}, 2, 2);
  const Header header = Read(whole);
  Read(whole.left(whole.size() - 4));
  QString error;
  EXPECT_TRUE(npyfile::ReadValues(Path(), header, std::nullopt, &error).empty());
  EXPECT_TRUE(error.contains("truncated")) << error.toStdString();
  ASSERT_TRUE(QFile::remove(Path()));
  EXPECT_TRUE(npyfile::ReadValues(Path(), header, std::nullopt, &error).empty());
  EXPECT_TRUE(error.contains("Cannot open")) << error.toStdString();
}

TEST_F(NpyFileTest, Suffix)
{
  EXPECT_TRUE(npyfile::HasNpySuffix("/p/images/a.b.NPY"));
  EXPECT_FALSE(npyfile::HasNpySuffix("npy"));
  EXPECT_FALSE(npyfile::HasNpySuffix("a.npz"));
  EXPECT_FALSE(npyfile::HasNpySuffix("a.npy.png"));
}
