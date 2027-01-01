#include "projectcreator.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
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
#ifdef Q_OS_WIN
  if (!IsValidWindowsFileName(name))
  {
    return "Windows does not allow this name: it must not contain < > : \" | ? *, end with a "
           "dot or be a device name such as CON or NUL.";
  }
#endif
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

bool IsValidWindowsFileName(const QString& name)
{
  static const QRegularExpression kForbidden(QStringLiteral("[<>:\"/\\\\|?*]|[. ]$"));
  static const QRegularExpression kDevice(
      QStringLiteral("^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\\..*)?$"),
      QRegularExpression::CaseInsensitiveOption);
  return !name.isEmpty() && !name.contains(kForbidden) && !name.contains(kDevice);
}

ProjectConfig TemplateFrom(const ProjectConfig& current, const QString& old_project_dir)
{
  ProjectConfig config = classguidelines::WithoutExampleImages(current);
  config.ClearImageSplits();
  while (!config.GetModelVersions().isEmpty())
  {
    config.RemoveModelVersion(0);
  }
  if (old_project_dir.isEmpty())
  {
    // Not defaults of RawDataConfig, because projects without these settings must stay as they
    // are
    RawDataConfig raw = config.GetRawDataConfig();
    raw.flir_jpeg = true;
    raw.png16 = true;
    if (!raw.extensions.contains("npy"))
      raw.extensions.append("npy");
    config.SetRawDataConfig(raw);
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
  InputCheck check;
  check.name_error = name.isEmpty() ? QString("Please provide a project name.") : NameError(name);
  if (location.isEmpty())
  {
    check.location_error = "Please provide a project location.";
  }
  else if (!QFileInfo(location).isDir())
  {
    // No parent chain is created (and left behind): the location must exist.
    check.location_error = "The project location does not exist:\n" + location;
  }

  if (!check.name_error.isEmpty() || !check.location_error.isEmpty())
  {
    check.status = Status::kInvalidInput;
    check.error = check.name_error.isEmpty() ? check.location_error : check.name_error;
  }
  else if (QFileInfo::exists(QDir(location).absoluteFilePath(name)))
  {
    check.status = Status::kAlreadyExists;
    check.name_error = check.error = "Project already exists!";
  }
  return check;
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
