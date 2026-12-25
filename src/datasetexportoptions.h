#ifndef DATASETEXPORTOPTIONS_H
#define DATASETEXPORTOPTIONS_H

#include <segcore/normalized_format_serializer.h>

#include <QString>

#include <optional>

// Dataset export settings shared by ProjectConfig (persistence), the
// Import/Export Settings tab and the exporter. Header only, QtCore + segcore.

enum class DatasetExportFormat
{
  kSegmentation,  // native polygon format, `class_id x1 y1 ...`, normalized
  kBoundingBox,   // YOLO detection format, `class_id cx cy w h`, normalized
  kCocoJson       // COCO instance segmentation JSON, pixel coordinates
};

// Stable identifiers used in the project file.
inline QString DatasetExportFormatToString(DatasetExportFormat format)
{
  switch (format)
  {
    case DatasetExportFormat::kBoundingBox:
      return "bbox";
    case DatasetExportFormat::kCocoJson:
      return "coco";
    case DatasetExportFormat::kSegmentation:
      break;
  }
  return "segmentation";
}

// std::nullopt for an unknown identifier.
inline std::optional<DatasetExportFormat> DatasetExportFormatFromString(const QString& text)
{
  if (text == "segmentation")
    return DatasetExportFormat::kSegmentation;
  if (text == "bbox")
    return DatasetExportFormat::kBoundingBox;
  if (text == "coco")
    return DatasetExportFormat::kCocoJson;
  return std::nullopt;
}

struct DatasetExportOptions
{
  DatasetExportFormat format = DatasetExportFormat::kSegmentation;
  // Decimal places of the normalized .txt formats, kept in range by
  // segcore::ClampNormalizedPrecision(). Not used by COCO, whose coordinates
  // are integer pixels.
  int precision = segcore::kDefaultNormalizedPrecision;
};

#endif  // DATASETEXPORTOPTIONS_H
