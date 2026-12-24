#include <edgefit/temperature_file.h>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <sstream>

namespace edgefit
{

namespace
{

// Locale-independent float parsing (the GUI may run with a decimal-comma locale).
bool ParseFloat(const std::string& token, float* out)
{
  if (token.empty())
    return false;
  const char* begin = token.data();
  const char* end = token.data() + token.size();
  if (*begin == '+')
    ++begin;
  auto [ptr, ec] = std::from_chars(begin, end, *out);
  return ec == std::errc() && ptr == end;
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

bool ParseTokens(const std::vector<std::string>& tokens, std::vector<float>* row)
{
  row->clear();
  for (const auto& t : tokens)
  {
    float v = 0.0f;
    if (!ParseFloat(t, &v))
      return false;
    row->push_back(v);
  }
  return !row->empty();
}

// Returns true if the line is purely numeric; fills `row`.
bool ParseNumericLine(std::string line, std::vector<float>* row)
{
  if (!line.empty() && line.back() == '\r')
    line.pop_back();
  for (char& c : line)
    if (c == ';' || c == '\t')
      c = ' ';

  const bool has_comma = line.find(',') != std::string::npos;
  const bool has_dot = line.find('.') != std::string::npos;
  if (!has_comma)
    return ParseTokens(SplitWhitespace(line), row);

  if (has_dot)
  {
    std::replace(line.begin(), line.end(), ',', ' ');
    return ParseTokens(SplitWhitespace(line), row);
  }

  // Commas only: decide between decimal comma and comma separator.
  std::string as_decimal = line;
  std::replace(as_decimal.begin(), as_decimal.end(), ',', '.');
  std::vector<float> dec_row;
  const bool dec_ok = ParseTokens(SplitWhitespace(as_decimal), &dec_row);

  std::string as_sep = line;
  std::replace(as_sep.begin(), as_sep.end(), ',', ' ');
  std::vector<float> sep_row;
  const bool sep_ok = ParseTokens(SplitWhitespace(as_sep), &sep_row);

  // Whitespace-separated tokens each holding one comma -> decimal comma.
  const auto ws_tokens = SplitWhitespace(line);
  const bool every_token_one_comma =
      !ws_tokens.empty() && ws_tokens.size() > 1 &&
      std::all_of(ws_tokens.begin(), ws_tokens.end(),
                  [](const std::string& t) { return std::count(t.begin(), t.end(), ',') == 1; });
  if (dec_ok && every_token_one_comma)
  {
    *row = std::move(dec_row);
    return true;
  }
  if (sep_ok)
  {
    *row = std::move(sep_row);
    return true;
  }
  if (dec_ok)
  {
    *row = std::move(dec_row);
    return true;
  }
  return false;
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

  // Collect blocks of consecutive numeric rows (blank lines do not break a block).
  std::vector<std::vector<std::vector<float>>> blocks;
  std::vector<std::vector<float>> current;
  std::istringstream is(text);
  std::string line;
  std::vector<float> row;
  while (std::getline(is, line))
  {
    if (line.find_first_not_of(" \t\r") == std::string::npos)
      continue;
    if (ParseNumericLine(line, &row))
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
    if (error)
      error->clear();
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
    if (error)
      error->clear();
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
