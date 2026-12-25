#ifndef PROJECTCREATOR_H
#define PROJECTCREATOR_H

#include <QString>

#include "projectconfig.h"

// Creation of a new project on disk, without any widget.
//
// MainWindow opens a new project in a new window. Everything that describes the
// new project (directory, project file, config) is built here and returned, so
// that the window that started "New Project" never has its own project state
// changed (it keeps saving into its own project).
namespace projectcreator
{

enum class Status
{
  kOk,
  kInvalidInput,   // empty or invalid name, missing location
  kAlreadyExists,  // <location>/<name> exists
  kCreateFailed    // a directory could not be created or the project file not written
};

struct NewProject
{
  Status status = Status::kInvalidInput;
  QString error;         // human readable reason when status != kOk
  QString directory;     // <location>/<name>, absolute and clean
  QString project_file;  // <directory>/<name>.polyseg
  ProjectConfig config;  // config as written to project_file
};

// Creates <location>/<name> with images/, labels/ and models/ and writes
// <name>.polyseg. `base` provides the settings the new project starts with
// (classes, plugin, crop, ...); its name, directory and statistics are
// replaced. `base` itself is not modified.
//
// `location` must be an existing directory (it may be relative); only the
// project folder is created, exclusively, so an existing folder is never used.
// `name` must be one path element without leading/trailing whitespace or
// control characters.
//
// On any failure after the project folder was created, that folder is removed
// again (this call created it), so the same name can be used for a second
// attempt; a failed removal is reported in `error`.
NewProject CreateProject(const QString& location, const QString& name, const ProjectConfig& base);

}  // namespace projectcreator

#endif  // PROJECTCREATOR_H
