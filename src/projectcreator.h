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
  kInvalidInput,   // empty name or location, or a name that is not one path element
  kAlreadyExists,  // <location>/<name> exists
  kCreateFailed    // a directory could not be created or the project file not written
};

struct NewProject
{
  Status status = Status::kInvalidInput;
  QString error;         // human readable reason when status != kOk
  QString directory;     // <location>/<name>
  QString project_file;  // <directory>/<name>.polyseg
  ProjectConfig config;  // config as written to project_file
};

// Creates <location>/<name> with images/, labels/ and models/ and writes
// <name>.polyseg. `base` provides the settings the new project starts with
// (classes, plugin, crop, ...); its name, directory and statistics are
// replaced. `base` itself is not modified.
//
// On failure the folders created by this call are removed again (only while
// empty), so the same name can be used for a second attempt.
NewProject CreateProject(const QString& location, const QString& name, const ProjectConfig& base);

}  // namespace projectcreator

#endif  // PROJECTCREATOR_H
