#include "projectcreator.h"

#include <QDir>
#include <QFileInfo>
#include <QUuid>

#include "classguidelines.h"

namespace projectcreator
{

namespace
{

NewProject Failure(NewProject project, Status status, const QString& error)
{
  project.status = status;
  project.error = error;
  return project;
}

// Empty string when `name` can be used as one directory and file name
// (<name>/<name>.polyseg), otherwise the reason.
QString NameError(const QString& name)
{
  if (name.trimmed() != name)
  {
    return "The project name must not start or end with whitespace.";
  }
  if (name.contains('/') || name.contains('\\') || name == "." || name == "..")
  {
    return "The project name must not contain path separators.";
  }
  for (const QChar c : name)
  {
    if (c.category() == QChar::Other_Control)
    {
      return "The project name must not contain control characters.";
    }
  }
  return {};
}

// Removes the project folder this call created; on failure the reason is
// appended to `error`.
QString RemoveCreatedDirectory(const QString& directory, QString error)
{
  if (!QDir(directory).removeRecursively())
  {
    error += "\n\nThe partially created folder could not be removed:\n" + directory;
  }
  return error;
}

// True when `value` is an absolute path to `directory` or below it.
bool IsPathInside(const QString& value, const QString& directory)
{
  if (directory.isEmpty() || !QDir::isAbsolutePath(value))
  {
    return false;
  }
  const QString root = QDir::cleanPath(QDir(directory).absolutePath());
  const QString path = QDir::cleanPath(value);
  return path == root || path.startsWith(root.endsWith('/') ? root : root + '/');
}

}  // namespace

ProjectConfig TemplateFrom(const ProjectConfig& current, const QString& old_project_dir)
{
  ProjectConfig config = classguidelines::WithoutExampleImages(current);
  config.ClearImageSplits();
  while (!config.GetModelVersions().isEmpty())
  {
    config.RemoveModelVersion(0);
  }
  config.GetSplitConfig().hash_salt = QUuid::createUuid().toString(QUuid::WithoutBraces);

  QMap<QString, QString>& settings = config.GetPluginConfig().settings;
  for (auto it = settings.begin(); it != settings.end();)
  {
    it = IsPathInside(it.value(), old_project_dir) ? settings.erase(it) : std::next(it);
  }
  return config;
}

InputCheck CheckInput(const QString& location, const QString& name)
{
  const auto failure = [](Status status, InputField field, const QString& error) {
    return InputCheck{status, field, error};
  };
  if (name.isEmpty())
  {
    return failure(Status::kInvalidInput, InputField::kName, "Please provide a project name.");
  }
  if (const QString error = NameError(name); !error.isEmpty())
  {
    return failure(Status::kInvalidInput, InputField::kName, error);
  }
  if (location.isEmpty())
  {
    return failure(Status::kInvalidInput, InputField::kLocation,
                   "Please provide a project location.");
  }
  // No parent chain is created (and left behind): the location must exist.
  if (!QFileInfo(location).isDir())
  {
    return failure(Status::kInvalidInput, InputField::kLocation,
                   "The project location does not exist:\n" + location);
  }
  if (QFileInfo::exists(QDir(location).absoluteFilePath(name)))
  {
    return failure(Status::kAlreadyExists, InputField::kName, "Project already exists!");
  }
  return {};
}

NewProject CreateProject(const QString& location, const QString& name, const ProjectConfig& base)
{
  NewProject project;
  if (const InputCheck check = CheckInput(location, name); !check.Ok())
  {
    return Failure(project, check.status, check.error);
  }

  // Absolute and clean, so that "loc/", "loc" and a relative location give the
  // same paths (recent projects, stored directory).
  const QDir parent(QDir::cleanPath(QDir(location).absolutePath()));
  project.directory = QDir::cleanPath(parent.absoluteFilePath(name));
  project.project_file = project.directory + "/" + name + ".polyseg";

  // Exclusive creation of the project folder: mkdir fails if it exists, so a
  // folder created by someone else in the meantime is never used or removed.
  if (!parent.mkdir(name))
  {
    if (QFileInfo::exists(project.directory))
    {
      return Failure(project, Status::kAlreadyExists, "Project already exists!");
    }
    return Failure(project, Status::kCreateFailed,
                   "Could not create directory:\n" + project.directory);
  }

  // Subfolders and the project file are written by ProjectConfig::CreateProject
  // (atomic save). The project folder is ours, so it is removed on failure.
  project.config = base;
  QString error;
  if (!project.config.CreateProject(project.directory, name, &project.project_file, &error))
  {
    return Failure(project, Status::kCreateFailed,
                   RemoveCreatedDirectory(project.directory, error));
  }

  project.status = Status::kOk;
  return project;
}

}  // namespace projectcreator
