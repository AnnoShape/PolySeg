#include "datasetexportrequest.h"

#include "projectconfig.h"
#include "rawdata.h"

DatasetExportRequest BuildDatasetExportRequest(const ProjectConfig& config,
                                               const QString& project_directory,
                                               const QStringList& images,
                                               const QString& output_directory)
{
  DatasetExportRequest request;
  request.project_directory = project_directory;
  request.output_directory = output_directory;
  request.images = images;
  request.description = config.GetProjectName();
  request.options = config.GetExportOptions();
  request.image_size = [raw = config.GetRawDataConfig()](const QString& path)
  { return rawdata::ImageSize(path, raw); };
  for (const ProjectClass& pc : config.GetClasses())
  {
    request.classes.append({pc.id, pc.name});
  }
  if (config.IsSplitEnabled())
  {
    for (const QString& image : images)
    {
      QString split = config.GetImageSplit(image);
      if (split.isEmpty())
        split = config.DeterministicSplitForImage(image);
      request.splits.insert(image, split);
    }
  }
  return request;
}
