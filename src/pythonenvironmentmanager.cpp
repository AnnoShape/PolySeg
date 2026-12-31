#include "pythonenvironmentmanager.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include "plugincommand.h"

// PythonInfo implementation

PythonInfo::PythonInfo()
    : version_major(0),
      version_minor(0),
      has_venv(false),
      has_pip(false),
      has_cuda(false),
      is_valid(false)
{
}

QString PythonInfo::GetDisplayString() const
{
  if (!is_valid)
  {
    return "Python not found";
  }

  QString display = QString("Python %1 (%2)").arg(version, path);

  if (has_cuda)
  {
    display += QString("\nCUDA: Available (%1)").arg(cuda_version);
    if (!torch_version.isEmpty())
    {
      display += QString(" - PyTorch %1").arg(torch_version);
    }
  }
  else
  {
    display += "\nCUDA: Not available (CPU mode)";
  }

  if (!has_venv)
  {
    display += "\nWarning: venv module not available";
  }

  if (!has_pip)
  {
    display += "\nWarning: pip not available";
  }

  return display;
}

bool PythonInfo::MeetsMinimumRequirements() const
{
  return is_valid && version_major >= 3 && version_minor >= 8 && has_pip;
}

// PythonEnvironmentManager implementation

PythonEnvironmentManager::PythonEnvironmentManager(QObject* parent)
    : QObject(parent),
      detection_performed_(false),
      current_process_(nullptr),
      current_operation_(OperationType::None)
{
}

PythonEnvironmentManager::~PythonEnvironmentManager()
{
  Cancel();
}

PythonInfo PythonEnvironmentManager::DetectPython()
{
  python_info_ = PythonInfo();
  detection_performed_ = true;

  emit detectionProgress("Searching for Python...");

  QStringList python_candidates = {"python3", "python"};

#ifdef Q_OS_WIN
  python_candidates << "py"
                    << "C:/Python311/python.exe"
                    << "C:/Python310/python.exe"
                    << "C:/Python39/python.exe";
#else
  python_candidates << "/usr/bin/python3"
                    << "/usr/local/bin/python3"
                    << "/opt/homebrew/bin/python3";
#endif

  for (const QString& python : python_candidates)
  {
    QString version_output = RunPythonCommand(python, {"--version"}, 5000);
    if (!version_output.isEmpty())
    {
      python_info_.path = python;
      ParsePythonVersion(version_output);

      if (python_info_.version_major >= 3)
      {
        python_info_.is_valid = true;

        QString which_output =
            RunPythonCommand(python, {"-c", "import sys; print(sys.executable)"}, 5000);
        if (!which_output.isEmpty())
        {
          python_info_.path = which_output.trimmed();
        }

        break;
      }
    }
  }

  if (!python_info_.is_valid)
  {
    emit detectionProgress("Python not found");
    emit detectionFinished(python_info_);
    return python_info_;
  }

  emit detectionProgress("Checking venv support...");
  python_info_.has_venv = CheckModuleAvailable(python_info_.path, "venv");

  emit detectionProgress("Checking pip...");
  python_info_.has_pip = CheckModuleAvailable(python_info_.path, "pip");

  emit detectionProgress("Checking CUDA support...");
  DetectCudaSupport(python_info_.path);

  emit detectionProgress("Detection complete");
  emit detectionFinished(python_info_);

  return python_info_;
}

QString PythonEnvironmentManager::GetVenvPath(const QString& project_dir)
{
  return QDir(project_dir).filePath(".venv");
}

QString PythonEnvironmentManager::GetVenvPythonPath(const QString& venv_path)
{
#ifdef Q_OS_WIN
  return QDir(venv_path).filePath("Scripts/python.exe");
#else
  return QDir(venv_path).filePath("bin/python3");
#endif
}

QString PythonEnvironmentManager::GetVenvPipPath(const QString& venv_path)
{
#ifdef Q_OS_WIN
  return QDir(venv_path).filePath("Scripts/pip.exe");
#else
  return QDir(venv_path).filePath("bin/pip");
#endif
}

QString PythonEnvironmentManager::GetVenvActivateCommand(const QString& venv_path)
{
#ifdef Q_OS_WIN
  return QString("\"%1\\Scripts\\activate.bat\"").arg(venv_path);
#else
  return QString("source \"%1/bin/activate\"").arg(venv_path);
#endif
}

bool PythonEnvironmentManager::HasProjectVenv(const QString& project_dir)
{
  // pip too: `python -m venv` without ensurepip (Debian/Ubuntu without python3-venv)
  // leaves an interpreter that cannot install anything.
  const QString venv_path = GetVenvPath(project_dir);
  return QFile::exists(GetVenvPythonPath(venv_path)) && QFile::exists(GetVenvPipPath(venv_path));
}

void PythonEnvironmentManager::CreateProjectVenv(const QString& project_dir, const QString& python)
{
  const QString venv_path = GetVenvPath(project_dir);
  if (HasProjectVenv(project_dir) && !IsBusy())
  {
    emit venvCreationProgress("Virtual environment already exists");
    emit venvCreationFinished(true, venv_path, QString());
    return;
  }

  if (RejectIfBusy(OperationType::VenvCreation))
  {
    return;
  }
  QString interpreter = python;
  if (interpreter.isEmpty())
  {
    interpreter =
        python_info_.is_valid ? python_info_.path : plugincommand::PythonCommands().first();
  }
  current_venv_path_ = venv_path;
  venv_existed_ = QFileInfo::exists(venv_path);
  emit venvCreationProgress(QString("Creating virtual environment %1...").arg(venv_path));
  StartOperation(OperationType::VenvCreation, interpreter, {"-m", "venv", venv_path});
}

void PythonEnvironmentManager::InstallRequirements(const QString& requirements_file,
                                                   const QString& venv_path,
                                                   const QStringList& extra_args)
{
  if (!QFile::exists(requirements_file))
  {
    InstallationResult result;
    result.success = false;
    result.error_message = QString("Requirements file not found: %1").arg(requirements_file);
    emit installationFinished(result);
    return;
  }
  RunPip(QStringList{"-r", requirements_file} + extra_args, venv_path);
}

void PythonEnvironmentManager::InstallPackages(const QStringList& packages,
                                               const QString& venv_path)
{
  RunPip(packages, venv_path);
}

void PythonEnvironmentManager::RunPip(const QStringList& pip_args, const QString& venv_path)
{
  // pip as a module of the environment's interpreter: no dependency on the pip script.
  const QStringList args =
      QStringList{"-m", "pip", "install", "--disable-pip-version-check", "--progress-bar", "off"} +
      pip_args;
  if (RejectIfBusy(OperationType::Installation))
  {
    return;
  }
  emit installationProgress(QString("pip install %1").arg(pip_args.join(' ')), -1);
  StartOperation(OperationType::Installation, GetVenvPythonPath(venv_path), args);
}

void PythonEnvironmentManager::VerifyImports(const QStringList& modules, const QString& venv_path)
{
  if (RejectIfBusy(OperationType::Verification))
  {
    return;
  }
  StartOperation(OperationType::Verification, GetVenvPythonPath(venv_path),
                 {"-c", QString("import %1").arg(modules.join(", "))});
}

void PythonEnvironmentManager::Cancel()
{
  if (current_process_ != nullptr)
  {
    // No finished signal: the caller stopped the operation itself.
    current_process_->disconnect(this);
    current_process_->kill();
    // SIGKILL ends it at once; the short wait only reaps it, so that the environment below
    // is removed after the process that writes it is gone.
    current_process_->waitForFinished(1000);
    current_process_->deleteLater();
    current_process_ = nullptr;
  }
  if (current_operation_ == OperationType::VenvCreation)
  {
    RemoveIncompleteVenv();
  }
  current_operation_ = OperationType::None;
}

void PythonEnvironmentManager::RemoveIncompleteVenv()
{
  if (!venv_existed_)
  {
    // A half-created environment (python without pip) would be kept by the next setup.
    QDir(current_venv_path_).removeRecursively();
  }
}

bool PythonEnvironmentManager::IsBusy() const
{
  return current_operation_ != OperationType::None;
}

QString PythonEnvironmentManager::RunPythonCommand(const QString& python_path,
                                                   const QStringList& args, int timeout_ms)
{
  QProcess process;
  process.setProgram(python_path);
  process.setArguments(args);
  process.start();

  if (!process.waitForFinished(timeout_ms))
  {
    process.kill();
    return QString();
  }

  if (process.exitCode() != 0)
  {
    return QString();
  }

  return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

bool PythonEnvironmentManager::RejectIfBusy(OperationType operation)
{
  if (!IsBusy())
  {
    return false;
  }
  const QString error = QStringLiteral("Another Python environment operation is running");
  switch (operation)
  {
    case OperationType::VenvCreation:
      emit venvCreationFinished(false, QString(), error);
      break;
    case OperationType::Installation:
      emit installationFinished(InstallationResult{false, {}, error, {}, {}});
      break;
    default:
      emit verificationFinished(false, error);
  }
  return true;
}

void PythonEnvironmentManager::StartOperation(OperationType operation, const QString& program,
                                              const QStringList& args)
{
  current_operation_ = operation;
  stdout_text_.clear();
  stderr_text_.clear();
  stdout_partial_line_.clear();
  stderr_partial_line_.clear();
  current_process_ = new QProcess(this);
  connect(current_process_, &QProcess::readyReadStandardOutput, this,
          &PythonEnvironmentManager::OnProcessOutput);
  connect(current_process_, &QProcess::readyReadStandardError, this,
          &PythonEnvironmentManager::OnProcessOutput);
  connect(current_process_, &QProcess::finished, this,
          &PythonEnvironmentManager::OnProcessFinished);
  connect(current_process_, &QProcess::errorOccurred, this,
          [this](QProcess::ProcessError error)
          {
            if (error == QProcess::FailedToStart)
            {
              OnProcessFailedToStart();
            }
          });
  current_process_->start(program, args);
}

void PythonEnvironmentManager::OnProcessOutput()
{
  if (current_process_ == nullptr)
  {
    return;
  }
  const QString out = QString::fromUtf8(current_process_->readAllStandardOutput());
  const QString err = QString::fromUtf8(current_process_->readAllStandardError());
  // pip prints a lot; the error message needs only the end of stderr.
  constexpr qsizetype kMaxKept = 16 * 1024;
  stdout_text_ = (stdout_text_ + out).right(kMaxKept);
  stderr_text_ = (stderr_text_ + err).right(kMaxKept);

  EmitProgressLines(out, &stdout_partial_line_, false);
  EmitProgressLines(err, &stderr_partial_line_, false);
}

void PythonEnvironmentManager::EmitProgressLines(const QString& text, QString* partial_line,
                                                 bool process_ended)
{
  // A chunk can end inside a line: its start waits in `partial_line` for the rest.
  QStringList lines = (*partial_line + text).split('\n');
  *partial_line = process_ended ? QString() : lines.takeLast();
  for (const QString& line : lines)
  {
    const QString message = line.trimmed();
    if (message.isEmpty())
    {
      continue;
    }
    if (current_operation_ == OperationType::VenvCreation)
    {
      emit venvCreationProgress(message);
    }
    else if (current_operation_ == OperationType::Installation)
    {
      emit installationProgress(message, -1);
    }
  }
}

void PythonEnvironmentManager::OnProcessFinished(int exit_code, QProcess::ExitStatus exit_status)
{
  OnProcessOutput();
  EmitProgressLines(QString(), &stdout_partial_line_, true);
  EmitProgressLines(QString(), &stderr_partial_line_, true);
  const bool success = exit_status == QProcess::NormalExit && exit_code == 0;
  QString error;
  if (!success)
  {
    error = stderr_text_.trimmed();
    if (error.isEmpty())
    {
      error = exit_status == QProcess::NormalExit
                  ? QString("The process exited with code %1").arg(exit_code)
                  : QStringLiteral("The process crashed");
    }
  }
  FinishOperation(success, error);
}

void PythonEnvironmentManager::OnProcessFailedToStart()
{
  FinishOperation(false, QString("Could not start %1: %2")
                             .arg(current_process_->program(), current_process_->errorString()));
}

void PythonEnvironmentManager::FinishOperation(bool success, const QString& error_message)
{
  const OperationType operation = current_operation_;
  current_operation_ = OperationType::None;
  if (current_process_ != nullptr)
  {
    current_process_->disconnect(this);
    current_process_->deleteLater();
    current_process_ = nullptr;
  }

  switch (operation)
  {
    case OperationType::VenvCreation:
    {
      const QString python = GetVenvPythonPath(current_venv_path_);
      if (success && !QFile::exists(python))
      {
        RemoveIncompleteVenv();
        emit venvCreationFinished(false, QString(),
                                  QString("The environment has no interpreter %1").arg(python));
      }
      else
      {
        if (!success)
        {
          // E.g. ensurepip missing: bin/python3 exists, pip does not.
          RemoveIncompleteVenv();
        }
        emit venvCreationFinished(success, success ? current_venv_path_ : QString(), error_message);
      }
      break;
    }
    case OperationType::Installation:
    {
      InstallationResult result{success, stdout_text_, error_message, {}, {}};
      const QRegularExpressionMatch match =
          QRegularExpression("Successfully installed (.+)").match(stdout_text_);
      if (success && match.hasMatch())
      {
        result.installed_packages = match.captured(1).trimmed().split(' ', Qt::SkipEmptyParts);
      }
      emit installationFinished(result);
      break;
    }
    case OperationType::Verification:
      emit verificationFinished(success, error_message);
      break;
    case OperationType::None:
      break;
  }
}

void PythonEnvironmentManager::ParsePythonVersion(const QString& version_string)
{
  QRegularExpression version_regex(R"(Python\s+(\d+)\.(\d+)\.?(\d*))");
  QRegularExpressionMatch match = version_regex.match(version_string);

  if (match.hasMatch())
  {
    python_info_.version_major = match.captured(1).toInt();
    python_info_.version_minor = match.captured(2).toInt();
    int patch = match.captured(3).isEmpty() ? 0 : match.captured(3).toInt();
    python_info_.version =
        QString("%1.%2.%3").arg(python_info_.version_major).arg(python_info_.version_minor).arg(patch);
  }
}

bool PythonEnvironmentManager::CheckModuleAvailable(const QString& python_path,
                                                    const QString& module_name)
{
  QString output =
      RunPythonCommand(python_path, {"-c", QString("import %1; print('OK')").arg(module_name)}, 5000);
  return output.trimmed() == "OK";
}

void PythonEnvironmentManager::DetectCudaSupport(const QString& python_path)
{
  QString check_script =
      "import sys\n"
      "try:\n"
      "    import torch\n"
      "    print(f'TORCH:{torch.__version__}')\n"
      "    if torch.cuda.is_available():\n"
      "        print(f'CUDA:{torch.version.cuda}')\n"
      "        print(f'GPU:{torch.cuda.get_device_name(0)}')\n"
      "    else:\n"
      "        print('CUDA:NONE')\n"
      "except ImportError:\n"
      "    print('TORCH:NONE')\n"
      "    print('CUDA:NONE')\n";

  QString output = RunPythonCommand(python_path, {"-c", check_script}, 15000);

  for (const QString& line : output.split('\n'))
  {
    if (line.startsWith("TORCH:") && !line.contains("NONE"))
    {
      python_info_.torch_version = line.mid(6).trimmed();
    }
    else if (line.startsWith("CUDA:") && !line.contains("NONE"))
    {
      python_info_.has_cuda = true;
      python_info_.cuda_version = line.mid(5).trimmed();
    }
  }
}
