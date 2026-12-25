#ifndef DATASETEXPORTREQUEST_H
#define DATASETEXPORTREQUEST_H

#include <QString>
#include <QStringList>

#include "datasetexporter.h"

class ProjectConfig;

// Builds the export request of an open project: classes, export options,
// description and, when splits are enabled, the split of every image. Images
// without a stored assignment get ProjectConfig::DeterministicSplitForImage(),
// the split UpdateImageSplits() would store for them; the config is not
// modified. replace_previous is left false.
DatasetExportRequest BuildDatasetExportRequest(const ProjectConfig& config,
                                               const QString& project_directory,
                                               const QStringList& images,
                                               const QString& output_directory);

#endif  // DATASETEXPORTREQUEST_H
