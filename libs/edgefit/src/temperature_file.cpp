#include <edgefit/temperature_file.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>

namespace edgefit
{

namespace
{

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
    ++begin;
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

// Replaces NODATA cells by the lowest valid value and records how many there were.
bool FillMissing(TemperatureMatrix* m, std::string* error)
{
  size_t missing = 0;
  float lowest = std::numeric_limits<float>::max();
  for (float v : m->values)
  {
    if (IsMissingValue(static_cast<double>(v)))
      ++missing;
    else
      lowest = std::min(lowest, v);
  }
  if (missing == m->values.size())
  {
    if (error)
      *error = "all values are NODATA";
    return false;
  }
  if (missing > 0)
    for (float& v : m->values)
      if (IsMissingValue(static_cast<double>(v)))
        v = lowest;
  m->missing_count = missing;
  if (error)
    error->clear();
  return true;
}

}  // namespace

TemperatureMatrix ParseTemperatureText(const std::string& text, int expected_width,
                                       int expected_height, std::string* error)
{
  TemperatureMatrix result;
  auto fail = [&](const std::string& msg)
  {
    if (error)
      *error = msg;
    return TemperatureMatrix{};
  };

  std::vector<std::string> lines;
  {
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line))
    {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(std::move(line));
    }
  }
  const bool comma_decimal = CommaIsDecimal(lines, expected_width, expected_height);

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

  // Optional "width height" header row.
  if (rows.size() > 1 && rows.front().size() == 2 && rows[1].size() > 2)
  {
    const int hw = static_cast<int>(rows.front()[0]);
    const int hh = static_cast<int>(rows.front()[1]);
    if (hw > 0 && hh > 0 && static_cast<size_t>(hw) * hh == total(rows) - 2)
    {
      if (expected_width <= 0)
        expected_width = hw;
      if (expected_height <= 0)
        expected_height = hh;
      rows.erase(rows.begin());
    }
  }

  if (rows.empty())
    return fail("no numeric data found");
  const size_t cols = rows.front().size();
  const bool uniform =
      std::all_of(rows.begin(), rows.end(), [cols](const auto& r) { return r.size() == cols; });

  if (uniform && cols > 1)
  {
    size_t skip = 0;
    // Leading row-index column (W+1 values per row, first column = 0..H-1 or 1..H).
    if (expected_width > 0 && cols == static_cast<size_t>(expected_width) + 1)
      skip = 1;
    result.width = static_cast<int>(cols - skip);
    result.height = static_cast<int>(rows.size());
    result.values.reserve(static_cast<size_t>(result.width) * result.height);
    for (const auto& r : rows)
      result.values.insert(result.values.end(), r.begin() + static_cast<std::ptrdiff_t>(skip),
                           r.end());
    if (!FillMissing(&result, error))
      return TemperatureMatrix{};
    return result;
  }

  const size_t n = total(rows);
  if (expected_width > 0 && expected_height > 0 &&
      n == static_cast<size_t>(expected_width) * expected_height)
  {
    result.width = expected_width;
    result.height = expected_height;
    for (const auto& r : rows)
      result.values.insert(result.values.end(), r.begin(), r.end());
    if (!FillMissing(&result, error))
      return TemperatureMatrix{};
    return result;
  }
  return fail("numeric block has irregular rows (" + std::to_string(rows.size()) + " rows, " +
              std::to_string(n) + " values)");
}

TemperatureMatrix LoadTemperatureFile(const std::string& path, int expected_width,
                                      int expected_height, std::string* error)
{
  std::ifstream f(path, std::ios::binary);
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
