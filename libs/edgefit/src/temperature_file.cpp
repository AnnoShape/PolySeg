#include <edgefit/temperature_file.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

namespace edgefit
{

namespace
{

// Largest accepted value in a "width height" header row.
constexpr float kMaxHeaderDimension = 1.0e6f;

enum class TokenStatus
{
  kOk,
  kNonFinite,
  kInvalid
};

enum class LineKind
{
  kNumeric,
  kNonFinite,
  kText
};

bool IsMissingValue(double v)
{
  return v <= kNoDataThreshold || v == kNoDataValue;
}

// Locale-independent number parsing (the GUI may run with a decimal-comma locale).
// Parses in double so that NODATA markers beyond the float range (e.g. -3.4028235e+38,
// which rounds past -FLT_MAX) are still recognised; they are stored as the lowest float.
TokenStatus ParseValue(const std::string& token, float* out)
{
  if (token.empty())
    return TokenStatus::kInvalid;
  const char* begin = token.data();
  const char* end = token.data() + token.size();
  if (*begin == '+')
  {
    // from_chars rejects a leading '+'; skip one, but not in front of another sign ("+-5").
    ++begin;
    if (begin == end || *begin == '+' || *begin == '-')
      return TokenStatus::kInvalid;
  }
  double v = 0.0;
  auto [ptr, ec] = std::from_chars(begin, end, v);
  if (ptr != end)
    return TokenStatus::kInvalid;
  if (ec == std::errc::result_out_of_range)
    return TokenStatus::kNonFinite;
  if (ec != std::errc())
    return TokenStatus::kInvalid;
  if (!std::isfinite(v))
    return TokenStatus::kNonFinite;
  if (v <= kNoDataThreshold)
  {
    *out = std::numeric_limits<float>::lowest();
    return TokenStatus::kOk;
  }
  if (std::fabs(v) > static_cast<double>(std::numeric_limits<float>::max()))
    return TokenStatus::kNonFinite;
  *out = static_cast<float>(v);
  return TokenStatus::kOk;
}

std::vector<std::string> SplitWhitespace(const std::string& s)
{
  std::vector<std::string> out;
  std::istringstream is(s);
  std::string tok;
  while (is >> tok)
    out.push_back(tok);
  return out;
}

bool IsDigit(char c)
{
  return c >= '0' && c <= '9';
}

// A line that could hold numbers (digits, signs, separators, exponent and nan/inf letters).
bool IsDataLike(const std::string& line)
{
  static const std::string kAllowed = "+-.,; \teEnNaAiIfFtTyY";
  bool has_digit = false;
  for (char c : line)
  {
    if (IsDigit(c))
      has_digit = true;
    else if (kAllowed.find(c) == std::string::npos)
      return false;
  }
  return has_digit;
}

// Decides once per file whether ',' is a decimal separator. Rules, in order:
//   1. no comma in any data line           -> irrelevant (false)
//   2. a '.' in any data line              -> ',' separates values
//   3. a ';' or tab in any data line       -> ',' is decimal
//   4. every comma sits between two digits and no whitespace-delimited token holds more
//      than one comma (e.g. one value per line, or "21,5 22")  -> ',' is decimal,
//      except when only the two-column reading matches the expected grid (W == 2, one
//      line per row)
//   5. otherwise                           -> ',' separates values
bool CommaIsDecimal(const std::vector<std::string>& lines, int expected_width, int expected_height)
{
  bool any_comma = false;
  bool any_dot = false;
  bool any_strong_separator = false;
  bool commas_between_digits = true;
  bool max_one_comma_per_token = true;
  size_t data_lines = 0;
  for (const auto& line : lines)
  {
    if (!IsDataLike(line))
      continue;
    ++data_lines;
    for (size_t i = 0; i < line.size(); ++i)
    {
      const char c = line[i];
      if (c == ',')
      {
        any_comma = true;
        if (i == 0 || i + 1 == line.size() || !IsDigit(line[i - 1]) || !IsDigit(line[i + 1]))
          commas_between_digits = false;
      }
      else if (c == '.')
      {
        any_dot = true;
      }
      else if (c == ';' || c == '\t')
      {
        any_strong_separator = true;
      }
    }
    for (const auto& token : SplitWhitespace(line))
      if (std::count(token.begin(), token.end(), ',') > 1)
        max_one_comma_per_token = false;
  }
  if (!any_comma || any_dot)
    return false;
  if (any_strong_separator)
    return true;
  if (!commas_between_digits || !max_one_comma_per_token)
    return false;
  if (expected_width == 2 && expected_height > 0 &&
      data_lines == static_cast<size_t>(expected_height))
    return false;
  return true;
}

// Classifies a line and, for numeric lines, fills `row`.
LineKind ParseNumericLine(std::string line, bool comma_decimal, std::vector<float>* row)
{
  for (char& c : line)
  {
    if (c == ';' || c == '\t')
      c = ' ';
    else if (c == ',')
      c = comma_decimal ? '.' : ' ';
  }
  const auto tokens = SplitWhitespace(line);
  if (tokens.empty())
    return LineKind::kText;
  row->clear();
  bool non_finite = false;
  for (const auto& t : tokens)
  {
    float v = 0.0f;
    const TokenStatus status = ParseValue(t, &v);
    if (status == TokenStatus::kInvalid)
      return LineKind::kText;
    if (status == TokenStatus::kNonFinite)
      non_finite = true;
    row->push_back(v);
  }
  return non_finite ? LineKind::kNonFinite : LineKind::kNumeric;
}

// A "width height" header value: a whole number in [1, kMaxHeaderDimension]. Checked
// before any cast to int, so huge values (1e30) cannot overflow.
bool IsHeaderDimension(float v)
{
  return v >= 1.0f && v <= kMaxHeaderDimension && v == std::floor(v);
}

// The first column holds the row index 0..H-1 or 1..H and the rest is `width` wide.
bool HasRowIndexColumn(const std::vector<std::vector<float>>& rows, int width)
{
  if (width <= 0 || rows.empty())
    return false;
  const size_t cols = static_cast<size_t>(width) + 1;
  const float first = rows.front().empty() ? -1.0f : rows.front().front();
  if (first != 0.0f && first != 1.0f)
    return false;
  for (size_t i = 0; i < rows.size(); ++i)
    if (rows[i].size() != cols || rows[i].front() != first + static_cast<float>(i))
      return false;
  return true;
}

// Replaces each NODATA cell by the value of the nearest valid cell (4-neighbour
// distance, multi-source BFS) and records how many there were. Sources are seeded in
// row-major order and neighbours visited up, left, right, down, so ties are resolved
// deterministically.
bool FillMissing(TemperatureMatrix* m, std::string* error)
{
  const size_t count = m->values.size();
  std::vector<size_t> queue;
  queue.reserve(count);
  std::vector<bool> known(count, false);
  for (size_t i = 0; i < count; ++i)
  {
    if (!IsMissingValue(static_cast<double>(m->values[i])))
    {
      known[i] = true;
      queue.push_back(i);
    }
  }
  if (queue.empty())
  {
    if (error)
      *error = "all values are NODATA";
    return false;
  }
  const size_t missing = count - queue.size();
  const size_t width = static_cast<size_t>(m->width);
  for (size_t head = 0; head < queue.size() && queue.size() < count; ++head)
  {
    const size_t i = queue[head];
    const size_t x = i % width;
    const size_t neighbours[4] = {i >= width ? i - width : count, x > 0 ? i - 1 : count,
                                  x + 1 < width ? i + 1 : count,
                                  i + width < count ? i + width : count};
    for (size_t n : neighbours)
    {
      if (n == count || known[n])
        continue;
      known[n] = true;
      m->values[n] = m->values[i];
      queue.push_back(n);
    }
  }
  m->missing_count = missing;
  if (error)
    error->clear();
  return true;
}

// True when every data line is "<integer>,<integer>": the comma may be a decimal
// separator (one column) or a value separator (two columns).
bool IsAmbiguousCommaPairs(const std::vector<std::string>& lines)
{
  bool any = false;
  for (const auto& line : lines)
  {
    if (!IsDataLike(line))
      continue;
    const auto tokens = SplitWhitespace(line);
    if (tokens.size() != 1)
      return false;
    const std::string& t = tokens.front();
    const size_t comma = t.find(',');
    if (comma == std::string::npos || t.find(',', comma + 1) != std::string::npos)
      return false;
    auto is_integer = [](const std::string& s)
    {
      const size_t start = (!s.empty() && (s[0] == '+' || s[0] == '-')) ? 1 : 0;
      return s.size() > start &&
             std::all_of(s.begin() + static_cast<std::ptrdiff_t>(start), s.end(), IsDigit);
    };
    if (!is_integer(t.substr(0, comma)) || !is_integer(t.substr(comma + 1)))
      return false;
    any = true;
  }
  return any;
}

// Parses the numeric block of `lines` with a fixed comma rule and shapes it.
TemperatureMatrix ParseLines(const std::vector<std::string>& lines, bool comma_decimal,
                             int expected_width, int expected_height, std::string* error)
{
  TemperatureMatrix result;
  auto fail = [&](const std::string& msg)
  {
    if (error)
      *error = msg;
    return TemperatureMatrix{};
  };

  // Collect blocks of consecutive numeric rows (blank lines do not break a block).
  std::vector<std::vector<std::vector<float>>> blocks;
  std::vector<std::vector<float>> current;
  std::vector<float> row;
  for (size_t i = 0; i < lines.size(); ++i)
  {
    const std::string& line = lines[i];
    if (line.find_first_not_of(" \t") == std::string::npos)
      continue;
    const LineKind kind = ParseNumericLine(line, comma_decimal, &row);
    if (kind == LineKind::kNonFinite)
      return fail("non-finite or out-of-range value on line " + std::to_string(i + 1));
    if (kind == LineKind::kNumeric)
    {
      current.push_back(row);
    }
    else if (!current.empty())
    {
      blocks.push_back(std::move(current));
      current.clear();
    }
  }
  if (!current.empty())
    blocks.push_back(std::move(current));
  if (blocks.empty())
    return fail("no numeric data found");

  auto total = [](const std::vector<std::vector<float>>& b)
  {
    size_t t = 0;
    for (const auto& r : b)
      t += r.size();
    return t;
  };
  auto best = std::max_element(blocks.begin(), blocks.end(),
                               [&](const auto& l, const auto& r) { return total(l) < total(r); });
  std::vector<std::vector<float>> rows = *best;

  // The size in the header row; 0 without one.
  size_t header_width = 0;
  size_t header_height = 0;
  // Optional "width height" header row, followed by rows of any width other than two
  // (two-column rows would make a data row indistinguishable from the header).
  if (rows.size() > 1 && rows.front().size() == 2 && rows[1].size() != 2 &&
      IsHeaderDimension(rows.front()[0]) && IsHeaderDimension(rows.front()[1]))
  {
    const int hw = static_cast<int>(rows.front()[0]);
    const int hh = static_cast<int>(rows.front()[1]);
    if (static_cast<size_t>(hw) * static_cast<size_t>(hh) == total(rows) - 2)
    {
      header_width = static_cast<size_t>(hw);
      header_height = static_cast<size_t>(hh);
      if (expected_width <= 0)
        expected_width = hw;
      if (expected_height <= 0)
        expected_height = hh;
      rows.erase(rows.begin());
    }
  }
  if (rows.empty())
    return fail("no numeric data found");

  // Leading row-index column: only dropped when it really counts 0..H-1 or 1..H.
  if (HasRowIndexColumn(rows, expected_width))
    for (auto& r : rows)
      r.erase(r.begin());

  const size_t cols = rows.front().size();
  const bool uniform =
      std::all_of(rows.begin(), rows.end(), [cols](const auto& r) { return r.size() == cols; });
  const size_t n = total(rows);

  // With W*H values the data is reshaped to the expected size (flat list, one value per
  // line, rows wrapped at any other width), except when the rows already are W x H or are
  // the exact transpose H x W: a transposed file keeps its own shape instead of being
  // scrambled.
  const bool has_expected = expected_width > 0 && expected_height > 0;
  const auto w = static_cast<size_t>(std::max(expected_width, 0));
  const auto h = static_cast<size_t>(std::max(expected_height, 0));
  const bool transposed = uniform && cols == h && rows.size() == w;
  // Some cameras write one line per image column: the header tells it from a matrix of H x W,
  // unless the image has the shape of the lines.
  const bool column_wise = transposed && header_width == w && header_height == h && w != h;
  if (column_wise)
  {
    result.width = expected_width;
    result.height = expected_height;
    result.values.reserve(n);
    for (size_t y = 0; y < h; ++y)
      for (const auto& column : rows)
        result.values.push_back(column[y]);
    return FillMissing(&result, error) ? result : TemperatureMatrix{};
  }
  if (has_expected && n == w * h && !transposed)
  {
    // Irregular rows, flat list, one value per line or wrapped rows.
    result.width = expected_width;
    result.height = expected_height;
  }
  else if (uniform && cols > 1)
  {
    result.width = static_cast<int>(cols);
    result.height = static_cast<int>(rows.size());
  }
  else
  {
    return fail("numeric block has irregular rows (" + std::to_string(rows.size()) + " rows, " +
                std::to_string(n) + " values)");
  }
  result.values.reserve(n);
  for (const auto& r : rows)
    result.values.insert(result.values.end(), r.begin(), r.end());
  if (!FillMissing(&result, error))
    return TemperatureMatrix{};
  return result;
}

}  // namespace

TemperatureMatrix ParseTemperatureText(const std::string& text, int expected_width,
                                       int expected_height, std::string* error)
{
  // A UTF-8 byte order mark would otherwise turn the first data row into text.
  static const std::string kUtf8Bom = "\xEF\xBB\xBF";
  const bool has_bom = text.compare(0, kUtf8Bom.size(), kUtf8Bom) == 0;

  std::vector<std::string> lines;
  {
    std::istringstream is(has_bom ? text.substr(kUtf8Bom.size()) : text);
    std::string line;
    while (std::getline(is, line))
    {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(std::move(line));
    }
  }
  const bool comma_decimal = CommaIsDecimal(lines, expected_width, expected_height);
  TemperatureMatrix result =
      ParseLines(lines, comma_decimal, expected_width, expected_height, error);
  if (result.IsValid() || !comma_decimal || !IsAmbiguousCommaPairs(lines))
    return result;

  // "20,21" lines read as one decimal column did not fit; the two-column reading is
  // only trusted when it matches the expected image size.
  const TemperatureMatrix pairs =
      ParseLines(lines, false, expected_width, expected_height, nullptr);
  if (pairs.IsValid() && pairs.width == 2 && expected_width > 0 && expected_height > 0 &&
      pairs.width == expected_width && pairs.height == expected_height)
  {
    if (error)
      error->clear();
    return pairs;
  }
  if (pairs.IsValid() && pairs.width == 2 && error)
    *error = "ambiguous comma: decimal or separator; provide the image size or use ';'/tab";
  return result;
}

TemperatureMatrix LoadTemperatureFile(const std::string& path, int expected_width,
                                      int expected_height, std::string* error)
{
  // u8path: on Windows a narrow file name would be read in the ANSI code page
  std::ifstream f(std::filesystem::u8path(path), std::ios::binary);
  if (!f)
  {
    if (error)
      *error = "cannot open " + path;
    return {};
  }
  std::ostringstream ss;
  ss << f.rdbuf();
  return ParseTemperatureText(ss.str(), expected_width, expected_height, error);
}

bool CropTemperature(const TemperatureMatrix& m, int x, int y, int width, int height,
                     std::vector<float>* out)
{
  if (!m.IsValid() || out == nullptr || width <= 0 || height <= 0 || x < 0 || y < 0 ||
      x > m.width - width || y > m.height - height)
    return false;
  out->resize(static_cast<size_t>(width) * static_cast<size_t>(height));
  for (int row = 0; row < height; ++row)
  {
    const auto src = m.values.begin() +
                     static_cast<std::ptrdiff_t>(static_cast<size_t>(y + row) * m.width + x);
    std::copy(src, src + width,
              out->begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(row) * width));
  }
  return true;
}

std::vector<float> GrayToTemperature(const std::vector<unsigned char>& gray, float t_min,
                                     float t_max)
{
  std::vector<float> out(gray.size());
  const float scale = (t_max - t_min) / 255.0f;
  for (size_t i = 0; i < gray.size(); ++i)
    out[i] = t_min + static_cast<float>(gray[i]) * scale;
  return out;
}

}  // namespace edgefit
