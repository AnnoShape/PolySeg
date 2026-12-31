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

// Result of CheckInput. Name and location are checked independently, so both
// errors can be shown at once; `status` and `error` describe the first one
// (name before location), as CreateProject reports it.
struct InputCheck
{
  Status status = Status::kOk;
  QString error;           // first error: name_error, else location_error
  QString name_error;      // empty when the name is valid
  QString location_error;  // empty when the location is valid
  bool Ok() const { return status == Status::kOk; }
};

// The checks CreateProject runs before it touches the disk, so the New
// Project dialog can show them while the user still sees the typed values:
// a non-empty name that is one path element without leading/trailing
// whitespace or control characters and an existing location directory
// (kInvalidInput); when both are valid, no existing <location>/<name>
// (kAlreadyExists, reported as name_error).
InputCheck CheckInput(const QString& location, const QString& name);

// True when Windows accepts `name` as a file or directory name: none of
// < > : " / \ | ? *, no trailing dot or space, not a device name (CON, NUL,
// COM1, also with an extension). CheckInput applies it on Windows only.
bool IsValidWindowsFileName(const QString& name);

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

// Settings a new project takes over from the project `current` (opened from
// `old_project_dir`), the `base` for CreateProject.
//
// Kept: classes with their guideline descriptions, the plugin (command,
// interpreter, argument templates, settings), crop, import paths, export
// options, split ratios and the edge assist parameters.
// Reset, because they describe the old project's data: the example image
// references of the classes (the files are not copied), the image split
// assignments, the model versions (their files live in the old project) and
// the split hash salt (a fresh one, so the new project gets its own split).
// Plugin settings whose value is an absolute path inside `old_project_dir`
// (for example a model of the old project) are dropped; other values are kept.
ProjectConfig TemplateFrom(const ProjectConfig& current, const QString& old_project_dir);

}  // namespace projectcreator

#endif  // PROJECTCREATOR_H
