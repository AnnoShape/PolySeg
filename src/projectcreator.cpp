#include "projectcreator.h"

#include <QFileInfo>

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

}  // namespace

NewProject CreateProject(const QString& location, const QString& name, const ProjectConfig& base)
{
  NewProject project;
  if (location.isEmpty() || name.isEmpty())
  {
    return Failure(project, Status::kInvalidInput, "Please provide project name and location.");
  }
  // The name is used as one directory and file name (<name>/<name>.polyseg).
  if (name.contains('/') || name.contains('\\') || name == "." || name == "..")
  {
    return Failure(project, Status::kInvalidInput,
                   "The project name must not contain path separators.");
  }

  project.directory = location + "/" + name;
  project.project_file = project.directory + "/" + name + ".polyseg";

  if (QFileInfo::exists(project.directory))
  {
    return Failure(project, Status::kAlreadyExists, "Project already exists!");
  }

  // Folders and project file are written by ProjectConfig::CreateProject
  // (atomic save; on failure it removes only the folders it left empty).
  project.config = base;
  QString error;
  if (!project.config.CreateProject(project.directory, name, &project.project_file, &error))
  {
    return Failure(project, Status::kCreateFailed, error);
  }

  project.status = Status::kOk;
  return project;
}

}  // namespace projectcreator
