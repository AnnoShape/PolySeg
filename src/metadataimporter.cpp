#include "metadataimporter.h"

#include <edgefit/temperature_file.h>

#include <QApplication>
#include <QFile>
#include <QRegularExpression>
#include <QStringList>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "logger.h"

namespace
{

// Reads a file with a free-text header through edgefit (see HasTextHeader). Returns an invalid
// matrix and sets `error` when the file cannot be read or holds no usable matrix.
edgefit::TemperatureMatrix ReadTextHeaderFile(const QString& filepath,
                                              MetadataImporter::ImportError& error)
{
  QFile file(filepath);
  if (!file.open(QIODevice::ReadOnly))
  {
    error.type = MetadataImporter::ImportError::FILE_NOT_FOUND;
    error.message = QString("Cannot open file: %1").arg(filepath);
    return {};
  }
  std::string parse_error;
  edgefit::TemperatureMatrix matrix =
      edgefit::ParseTemperatureText(file.readAll().toStdString(), 0, 0, &parse_error);
  if (!matrix.IsValid())
  {
    error.type = MetadataImporter::ImportError::INVALID_HEADER_FORMAT;
    error.message = QString(
                        "No 'width height' header and no readable matrix after the text "
                        "header: %1")
                        .arg(QString::fromStdString(parse_error));
  }
  return matrix;
}

// See HoldsColumns.
bool HasColumnLines(const QString& filepath)
{
  QFile file(filepath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    return false;
  }
  QTextStream stream(&file);
  const QString header = stream.readLine();
  return HoldsColumns(header, stream.readLine());
}

// The first line of `filepath` as QTextStream reads it (a byte order mark is skipped).
bool ReadFirstLine(const QString& filepath, QString* line, MetadataImporter::ImportError& error)
{
  QFile file(filepath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    error.type = MetadataImporter::ImportError::FILE_NOT_FOUND;
    error.message = QString("Cannot open file: %1").arg(filepath);
    return false;
  }
  QTextStream stream(&file);
  if (stream.atEnd())
  {
    error.type = MetadataImporter::ImportError::INVALID_HEADER_FORMAT;
    error.message = "File is empty.\n\nExpected header format: 'width height'";
    return false;
  }
  *line = stream.readLine().trimmed();
  return true;
}

}  // namespace

bool HasTextHeader(const QString& first_line)
{
  QString line = first_line.trimmed();
  if (line.startsWith(QChar(0xFEFF)))
  {
    line = line.mid(1).trimmed();
  }
  if (line.startsWith('['))
  {
    return true;  // "[Settings]" block of a camera export
  }
  static const QStringList kEsriKeys{"ncols",     "nrows",     "xllcorner", "yllcorner",
                                     "xllcenter", "yllcenter", "cellsize",  "nodata_value"};
  const QStringList parts = MetadataImporter::SplitValues(line);
  return !parts.isEmpty() && kEsriKeys.contains(parts.first().toLower());
}

bool HoldsColumns(const QString& header, const QString& first_data_line)
{
  const QStringList size = MetadataImporter::SplitValues(header.trimmed());
  if (size.size() != 2)
    return false;
  const qsizetype values = MetadataImporter::SplitValues(first_data_line.trimmed()).size();
  return values != size[0].toInt() && values == size[1].toInt();
}

QStringList MetadataImporter::SplitValues(const QString& line)
{
  // Space and tab both separate columns.
  static const QRegularExpression kWhitespace("[ \\t]+");
  return line.split(kWhitespace, Qt::SkipEmptyParts);
}

double MetadataImporter::ParseValue(const QString& token, bool* ok)
{
  // QString::toDouble always uses '.', whatever the UI locale. Columns are separated by
  // whitespace only, so a single ',' inside a token can only be a decimal comma.
  const double value = token.toDouble(ok);
  if (*ok || token.count(',') != 1 || token.contains('.'))
  {
    return value;
  }
  QString dotted = token;
  dotted.replace(',', '.');
  return dotted.toDouble(ok);
}

QImage MetadataImporter::ImportMetadataFile(const QString& filepath,
                                          const ImportSettings& settings)
{
    // Parse header to get dimensions
    int width, height;
    if (!ParseHeader(filepath, width, height))
    {
        spdlog::warn("Failed to parse header for file: {}", filepath.toStdString());
        return QImage();
    }

    // Process data stream with memory optimization
    return ProcessDataStream(filepath, settings, width, height);
}

bool MetadataImporter::ParseHeader(const QString& filepath, int& width, int& height)
{
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        spdlog::warn("Cannot open file: {}", filepath.toStdString());
        return false;
    }

    QTextStream stream(&file);
    if (stream.atEnd())
    {
        spdlog::warn("Empty file: {}", filepath.toStdString());
        return false;
    }

    QString firstLine = stream.readLine().trimmed();
    QStringList parts = SplitValues(firstLine);

    return ValidateHeader(parts, width, height);
}

bool MetadataImporter::ValidateHeader(const QStringList& header_parts, int& width, int& height)
{
    if (header_parts.size() != 2)
    {
        return false;
    }

    bool ok1, ok2;
    width = header_parts[0].toInt(&ok1);
    height = header_parts[1].toInt(&ok2);

    return ok1 && ok2 && width >= MIN_DIMENSION && height >= MIN_DIMENSION;
}

QImage MetadataImporter::ProcessDataStream(const QString& filepath,
                                         const ImportSettings& settings,
                                         int width, int height)
{
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        spdlog::warn("Cannot open file for data processing: {}", filepath.toStdString());
        return QImage();
    }

    QTextStream stream(&file);

    // Skip header line
    if (!stream.atEnd())
    {
        stream.readLine();
    }

    // Calculate effective dimensions after cropping
    int effective_width = width;
    int effective_height = height;
    int start_x = 0;
    int start_y = 0;

    if (settings.enable_cropping)
    {
        // Validate crop boundaries
        if (settings.crop_start_x < 0 || settings.crop_start_y < 0 ||
            settings.crop_end_x > width || settings.crop_end_y > height ||
            settings.crop_start_x >= settings.crop_end_x ||
            settings.crop_start_y >= settings.crop_end_y)
        {
            spdlog::warn("Invalid crop boundaries");
            return QImage();
        }

        effective_width = settings.crop_end_x - settings.crop_start_x;
        effective_height = settings.crop_end_y - settings.crop_start_y;
        start_x = settings.crop_start_x;
        start_y = settings.crop_start_y;
    }

    // Raw values of the (cropped) data; rendered once all are read (the auto range needs all)
    std::vector<double> values_out(static_cast<size_t>(effective_width) * effective_height);

    int current_row = 0;
    int output_row = 0;

    // Process data line by line with streaming approach
    while (!stream.atEnd() && current_row < height)
    {
        QString line = stream.readLine().trimmed();
        if (line.isEmpty())
        {
            spdlog::warn("Empty line found at row: {}", current_row);
            return QImage();
        }

        QStringList values = SplitValues(line);
        if (values.size() != width)
        {
            spdlog::warn("Row {} has {} values, expected {}", current_row, values.size(), width);
            return QImage();
        }

        // Check if this row is within crop region
        bool row_in_crop = !settings.enable_cropping ||
                          (current_row >= start_y && current_row < settings.crop_end_y);

        if (row_in_crop)
        {
            int output_col = 0;
            for (int col = 0; col < width; ++col)
            {
                // Check if this column is within crop region
                bool col_in_crop = !settings.enable_cropping ||
                                  (col >= start_x && col < settings.crop_end_x);

                if (col_in_crop)
                {
                    bool ok;
                    double value = ParseValue(values[col], &ok);
                    if (!ok)
                    {
                        spdlog::warn("Invalid numeric value at row {} col {}: {}", current_row, col,
                                     values[col].toStdString());
                        return QImage();
                    }

                    values_out[static_cast<size_t>(output_row) * effective_width + output_col] =
                        value;
                    output_col++;
                }
            }
            output_row++;
        }

        current_row++;

        // Progress indicator for large files
        if (current_row % 1000 == 0)
        {
            QApplication::processEvents();
        }
    }

    if (current_row != height)
    {
        spdlog::warn("Expected {} data rows, found {}", height, current_row);
        return QImage();
    }

    return RenderValues(values_out, effective_width, effective_height, settings);
}

double MetadataImporter::ProcessRangeValue(double input, const ImportSettings& settings)
{
    if (input < settings.range_min)
    {
        switch (settings.out_of_range_handling)
        {
            case ImportSettings::CLAMP_TO_BOUNDS:
                return settings.range_min;
            case ImportSettings::SET_TO_ZERO:
                return settings.range_min;
            case ImportSettings::SET_TO_MAX:
                return settings.range_max;
        }
    }
    else if (input > settings.range_max)
    {
        switch (settings.out_of_range_handling)
        {
            case ImportSettings::CLAMP_TO_BOUNDS:
                return settings.range_max;
            case ImportSettings::SET_TO_ZERO:
                return settings.range_min;
            case ImportSettings::SET_TO_MAX:
                return settings.range_max;
        }
    }

    return input;
}

uint8_t MetadataImporter::ConvertToGrayscale(double value, const ImportSettings& settings)
{
    double range = settings.range_max - settings.range_min;
    if (range <= 0.0)
    {
        return GRAYSCALE_MIN;
    }

    double normalized = (value - settings.range_min) / range;
    normalized = std::max(0.0, std::min(1.0, normalized));

    return static_cast<uint8_t>(normalized * GRAYSCALE_MAX);
}

QImage MetadataImporter::RenderValues(const std::vector<double>& values, int width, int height,
                                      const ImportSettings& settings)
{
  ImportSettings effective = settings;
  if (settings.auto_range)
  {
    const auto range = thermalpalette::PercentileRange(values, thermalpalette::kAutoLowPercentile,
                                                       thermalpalette::kAutoHighPercentile);
    if (range.has_value())
    {
      effective.range_min = range->min;
      effective.range_max = range->max;
    }
  }
  if (!settings.palette.has_value())
  {
    const auto level = [&effective](double value)
    { return ConvertToGrayscale(ProcessRangeValue(value, effective), effective); };
    std::vector<uint8_t> grey(values.size());
    std::transform(values.begin(), values.end(), grey.begin(), level);
    return CreateImageFromData(grey.data(), width, height);
  }
  const thermalpalette::Palette& palette = *settings.palette;
  QImage image(width, height, QImage::Format_RGB32);
  for (int y = 0; y < height; ++y)
  {
    QRgb* line = reinterpret_cast<QRgb*>(image.scanLine(y));
    const double* row = values.data() + static_cast<size_t>(y) * width;
    for (int x = 0; x < width; ++x)
    {
      line[x] = palette.Map(row[x], effective.range_min, effective.range_max);
    }
  }
  return image;
}

bool MetadataImporter::IsInCropRegion(int x, int y, const ImportSettings& settings)
{
    if (!settings.enable_cropping)
    {
        return true;
    }

    return x >= settings.crop_start_x && x < settings.crop_end_x &&
           y >= settings.crop_start_y && y < settings.crop_end_y;
}

QImage MetadataImporter::CreateImageFromData(const uint8_t* data, int width, int height)
{
    QImage image(width, height, QImage::Format_Grayscale8);

    for (int y = 0; y < height; ++y)
    {
        uint8_t* scan_line = image.scanLine(y);
        const uint8_t* source_line = &data[y * width];

        // Copy entire row at once for efficiency
        std::memcpy(scan_line, source_line, width);
    }

    return image;
}

QImage MetadataImporter::ImportMetadataFileWithError(const QString& filepath,
                                                     const ImportSettings& settings,
                                                     ImportError& error)
{
  // Initialize error
  error.type = ImportError::NO_ERROR;
  error.message.clear();
  error.row_number = -1;
  error.expected_count = -1;
  error.actual_count = -1;
  error.invalid_value.clear();

  QString first_line;
  if (!ReadFirstLine(filepath, &first_line, error))
  {
    return QImage();
  }
  edgefit::TemperatureMatrix matrix;
  int width = 0;
  int height = 0;
  if (HasTextHeader(first_line))
  {
    matrix = ReadTextHeaderFile(filepath, error);
    if (!matrix.IsValid())
    {
      return QImage();
    }
    width = matrix.width;
    height = matrix.height;
  }
  else if (!ParseHeaderWithError(filepath, width, height, error))
  {
    return QImage();
  }
  else if (HasColumnLines(filepath))
  {
    // A file that is not what it seems is left to the line reader below, which names the line
    ImportError ignored;
    edgefit::TemperatureMatrix columns = ReadTextHeaderFile(filepath, ignored);
    if (columns.width == width && columns.height == height)
    {
      matrix = std::move(columns);
    }
  }

  // Validate crop settings if enabled
  if (settings.enable_cropping)
  {
    if (settings.crop_start_x < 0 || settings.crop_start_y < 0 || settings.crop_end_x > width ||
        settings.crop_end_y > height || settings.crop_start_x >= settings.crop_end_x ||
        settings.crop_start_y >= settings.crop_end_y)
    {
      error.type = ImportError::CROP_BOUNDARY_ERROR;
      error.message = QString(
                          "Crop region extends outside data boundaries.\n\n"
                          "Data size: %1 x %2\n"
                          "Crop region: (%3,%4) to (%5,%6)")
                          .arg(width)
                          .arg(height)
                          .arg(settings.crop_start_x)
                          .arg(settings.crop_start_y)
                          .arg(settings.crop_end_x)
                          .arg(settings.crop_end_y);
      return QImage();
    }
  }

  if (!matrix.IsValid())
  {
    return ProcessDataStreamWithError(filepath, settings, width, height, error);
  }

  // Text header: the matrix is already parsed (NODATA cells filled as edge assist does).
  const int start_x = settings.enable_cropping ? settings.crop_start_x : 0;
  const int start_y = settings.enable_cropping ? settings.crop_start_y : 0;
  const int out_width = settings.enable_cropping ? settings.crop_end_x - start_x : width;
  const int out_height = settings.enable_cropping ? settings.crop_end_y - start_y : height;
  std::vector<double> values(static_cast<size_t>(out_width) * out_height);
  for (int y = 0; y < out_height; ++y)
  {
    const float* row = matrix.values.data() + static_cast<size_t>(start_y + y) * width + start_x;
    std::copy(row, row + out_width, values.begin() + static_cast<std::ptrdiff_t>(y) * out_width);
  }
  return RenderValues(values, out_width, out_height, settings);
}

bool MetadataImporter::ParseHeaderWithError(const QString& filepath, int& width, int& height,
                                            ImportError& error)
{
  // Initialize error
  error.type = ImportError::NO_ERROR;
  error.message.clear();

  QString firstLine;
  if (!ReadFirstLine(filepath, &firstLine, error))
  {
    return false;
  }
  if (HasTextHeader(firstLine))
  {
    const edgefit::TemperatureMatrix matrix = ReadTextHeaderFile(filepath, error);
    if (!matrix.IsValid())
    {
      return false;
    }
    width = matrix.width;
    height = matrix.height;
    return true;
  }
  QStringList parts = SplitValues(firstLine);

  if (parts.size() != 2)
  {
    error.type = ImportError::INVALID_HEADER_FORMAT;
    error.message = QString(
                        "Header must contain two integers: 'width height'\n\n"
                        "Found: '%1'")
                        .arg(firstLine);
    return false;
  }

  bool ok1, ok2;
  width = parts[0].toInt(&ok1);
  height = parts[1].toInt(&ok2);

  if (!ok1 || !ok2)
  {
    error.type = ImportError::INVALID_HEADER_FORMAT;
    error.message = QString(
                        "Header values must be integers.\n\n"
                        "Found: '%1'")
                        .arg(firstLine);
    return false;
  }

  if (width < MIN_DIMENSION || height < MIN_DIMENSION)
  {
    error.type = ImportError::INVALID_DIMENSIONS;
    error.message = QString(
                        "Width and height must be >= %1\n\n"
                        "Found: width=%2, height=%3")
                        .arg(MIN_DIMENSION)
                        .arg(width)
                        .arg(height);
    return false;
  }

  return true;
}

QImage MetadataImporter::ProcessDataStreamWithError(const QString& filepath,
                                                  const ImportSettings& settings,
                                                  int width, int height,
                                                  ImportError& error)
{
    QFile file(filepath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        error.type = ImportError::FILE_NOT_FOUND;
        error.message = QString("Cannot open file for data processing: %1").arg(filepath);
        return QImage();
    }

    QTextStream stream(&file);

    // Skip header line
    if (!stream.atEnd())
    {
        stream.readLine();
    }

    // Calculate effective dimensions after cropping
    int effective_width = width;
    int effective_height = height;
    int start_x = 0;
    int start_y = 0;

    if (settings.enable_cropping)
    {
        effective_width = settings.crop_end_x - settings.crop_start_x;
        effective_height = settings.crop_end_y - settings.crop_start_y;
        start_x = settings.crop_start_x;
        start_y = settings.crop_start_y;
    }

    // Raw values of the (cropped) data; rendered once all are read (the auto range needs all)
    std::vector<double> values_out(static_cast<size_t>(effective_width) * effective_height);

    int current_row = 0;
    int output_row = 0;

    // Process data line by line with streaming approach
    while (!stream.atEnd() && current_row < height)
    {
        QString line = stream.readLine().trimmed();
        if (line.isEmpty())
        {
            error.type = ImportError::DATA_MISMATCH;
            error.message = QString("Empty line found at row %1.\n\n"
                                  "All data rows must contain numeric values.")
                                  .arg(current_row + 1);
            error.row_number = current_row + 1;
            return QImage();
        }

        QStringList values = SplitValues(line);
        if (values.size() != width)
        {
            error.type = ImportError::DATA_MISMATCH;
            error.message = QString("Expected %1 data rows, found %2 rows\n"
                                  "Expected %3 columns per row, found %4 columns in row %5")
                                  .arg(height).arg(current_row)
                                  .arg(width).arg(values.size()).arg(current_row + 1);
            error.row_number = current_row + 1;
            error.expected_count = width;
            error.actual_count = values.size();
            return QImage();
        }

        // Check if this row is within crop region
        bool row_in_crop = !settings.enable_cropping ||
                          (current_row >= start_y && current_row < settings.crop_end_y);

        if (row_in_crop)
        {
            int output_col = 0;
            for (int col = 0; col < width; ++col)
            {
                // Check if this column is within crop region
                bool col_in_crop = !settings.enable_cropping ||
                                  (col >= start_x && col < settings.crop_end_x);

                if (col_in_crop)
                {
                    bool ok;
                    double value = ParseValue(values[col], &ok);
                    if (!ok)
                    {
                        error.type = ImportError::INVALID_NUMERIC_DATA;
                        error.message = QString("Non-numeric data found in row %1: '%2'\n\n"
                                              "All data must be integers or floating point numbers")
                                              .arg(current_row + 1).arg(values[col]);
                        error.row_number = current_row + 1;
                        error.invalid_value = values[col];
                        return QImage();
                    }

                    values_out[static_cast<size_t>(output_row) * effective_width + output_col] =
                        value;
                    output_col++;
                }
            }
            output_row++;
        }

        current_row++;

        // Progress indicator for large files
        if (current_row % 1000 == 0)
        {
            QApplication::processEvents();
        }
    }

    if (current_row != height)
    {
        error.type = ImportError::DATA_MISMATCH;
        error.message = QString("Expected %1 data rows, found %2 rows")
                              .arg(height).arg(current_row);
        error.expected_count = height;
        error.actual_count = current_row;
        return QImage();
    }

    return RenderValues(values_out, effective_width, effective_height, settings);
}