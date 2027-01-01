#ifndef NPYFIXTURE_H
#define NPYFIXTURE_H

#include <QByteArray>

#include <algorithm>
#include <type_traits>
#include <vector>

// Writes small .npy files for the tests, also damaged ones.
namespace npyfixture
{

// The bytes numpy.lib.format writes for the header `dict`, padded to a multiple of 64.
inline QByteArray Header(QByteArray dict, int major = 1)
{
  const int fixed = major == 1 ? 10 : 12;
  while ((fixed + dict.size() + 1) % 64 != 0)
    dict += ' ';
  dict += '\n';
  QByteArray bytes("\x93NUMPY");
  bytes += static_cast<char>(major);
  bytes += '\0';
  for (int i = 0; i < fixed - 8; ++i)
    bytes += static_cast<char>((dict.size() >> (8 * i)) & 0xff);
  return bytes + dict;
}

inline QByteArray Dict(const QByteArray& descr, const QByteArray& shape, bool fortran = false)
{
  return "{'descr': '" + descr + "', 'fortran_order': " + (fortran ? "True" : "False") +
         ", 'shape': " + shape + ", }";
}

// The elements in the order of the file. Little endian unless `big_endian`; the tests run on
// little endian machines only.
template <typename T>
QByteArray Elements(const std::vector<T>& values, bool big_endian = false)
{
  QByteArray bytes;
  for (const T value : values)
  {
    QByteArray element(reinterpret_cast<const char*>(&value), sizeof(T));
    if (big_endian)
      std::reverse(element.begin(), element.end());
    bytes += element;
  }
  return bytes;
}

// "<f4" and the like.
template <typename T>
QByteArray Descr(bool big_endian = false)
{
  const char kind = std::is_floating_point_v<T> ? 'f' : (std::is_signed_v<T> ? 'i' : 'u');
  const char order = sizeof(T) == 1 ? '|' : (big_endian ? '>' : '<');
  return QByteArray(1, order) + kind + QByteArray::number(static_cast<int>(sizeof(T)));
}

// What numpy.save() writes for an array of `height` rows, given row by row.
template <typename T>
QByteArray Npy(const std::vector<T>& values, int width, int height)
{
  const QByteArray shape =
      "(" + QByteArray::number(height) + ", " + QByteArray::number(width) + ")";
  return Header(Dict(Descr<T>(), shape)) + Elements(values);
}

}  // namespace npyfixture

#endif  // NPYFIXTURE_H
