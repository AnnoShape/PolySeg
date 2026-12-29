#ifndef PYTHONENVIRONMENTMANAGER_H
#define PYTHONENVIRONMENTMANAGER_H

#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

/**
 * @brief Information about the detected Python environment
 */
struct PythonInfo
{
  QString path;           // Full path to python executable (e.g., /usr/bin/python3)
  QString version;        // Python version string (e.g., "3.11.2")
  int version_major;      // Major version number (e.g., 3)
  int version_minor;      // Minor version number (e.g., 11)
  bool has_venv;          // Whether venv module is available
  bool has_pip;           // Whether pip is available
  bool has_cuda;          // Whether CUDA is available via PyTorch
  QString cuda_version;   // CUDA version if available
  QString torch_version;  // PyTorch version if installed
  bool is_valid;          // Whether Python was successfully detected

  PythonInfo();
  QString GetDisplayString() const;
  bool MeetsMinimumRequirements() const;
};

/**
 * @brief Result of a pip installation operation
 */
struct InstallationResult
{
  bool success;
  QString output;
  QString error_message;
  QStringList installed_packages;
  QStringList failed_packages;
};

/**
 * @brief Manages Python environment detection, venv creation, and package installation
 *
 * Handles:
 * - Detecting installed Python interpreters
 * - Checking for CUDA/GPU support
 * - Creating virtual environments for projects
 * - Installing pip packages and requirements files
 * - Verifying plugin installations
 */
class PythonEnvironmentManager : public QObject
{
  Q_OBJECT

 public:
  explicit PythonEnvironmentManager(QObject* parent = nullptr);
  ~PythonEnvironmentManager() override;

  /**
   * @brief Detect the system Python installation
   * @return PythonInfo struct with detected information
   *
   * Checks for python3 first, then python. Detects version, venv support,
   * pip availability, and CUDA support.
   */
  PythonInfo DetectPython();

  /**
   * @brief Get the last detected Python info
   * @return Previously detected PythonInfo
   */
  const PythonInfo& GetPythonInfo() const { return python_info_; }

  /**
   * @brief Check if Python detection has been performed
   * @return true if DetectPython() has been called
   */
  bool IsDetected() const { return detection_performed_; }

  /**
   * @brief Get the path to a project's virtual environment
   * @param project_dir Project directory path
   * @return Path to .venv directory within the project
   */
  static QString GetVenvPath(const QString& project_dir);

  /**
   * @brief Get the Python executable path within a venv
   * @param venv_path Path to the virtual environment
   * @return Path to python executable in venv
   */
  static QString GetVenvPythonPath(const QString& venv_path);

  /**
   * @brief Get the pip executable path within a venv
   * @param venv_path Path to the virtual environment
   * @return Path to pip executable in venv
   */
  static QString GetVenvPipPath(const QString& venv_path);

  /**
   * @brief Get the activation command for a venv
   * @param venv_path Path to the virtual environment
   * @return Shell command to activate the venv
   */
  static QString GetVenvActivateCommand(const QString& venv_path);

  /**
   * @brief Check if a project has a virtual environment
   * @param project_dir Project directory path
   * @return true if .venv has an interpreter and pip
   */
  static bool HasProjectVenv(const QString& project_dir);

  // Creating the environment, installing packages and verifying imports run asynchronously,
  // one operation at a time: each emits its progress and finished signal. Starting one while
  // another runs fails at once (finished with an error). Output lines of the processes come as
  // progress messages; a failure reports the process's stderr.

  /**
   * @brief Create the virtual environment of a project (GetVenvPath) with `python -m venv`
   * @param python Interpreter that creates it; empty: the detected one, else python3
   *
   * Emits venvCreationProgress and venvCreationFinished. An existing environment is kept;
   * one this call created is removed again when the creation fails.
   */
  void CreateProjectVenv(const QString& project_dir, const QString& python = QString());

  /**
   * @brief `pip install -r requirements_file` with the interpreter of `venv_path`
   * @param extra_args More pip arguments, e.g. --no-build-isolation
   *
   * Emits installationProgress and installationFinished.
   */
  void InstallRequirements(const QString& requirements_file, const QString& venv_path,
                           const QStringList& extra_args = {});

  /**
   * @brief `pip install <packages>` with the interpreter of `venv_path`
   *
   * Emits installationProgress and installationFinished.
   */
  void InstallPackages(const QStringList& packages, const QString& venv_path);

  /**
   * @brief Imports `modules` with the interpreter of `venv_path`
   *
   * Emits verificationFinished; the error is the import error of Python.
   */
  void VerifyImports(const QStringList& modules, const QString& venv_path);

  /**
   * @brief Stops the running operation without emitting its finished signal
   *
   * A virtual environment that was being created is removed again.
   */
  void Cancel();

  /**
   * @brief Check if an operation is in progress
   * @return true if installing or creating venv
   */
  bool IsBusy() const;

 signals:
  /**
   * @brief Emitted during Python detection
   * @param step Description of current detection step
   */
  void detectionProgress(const QString& step);

  /**
   * @brief Emitted when Python detection is complete
   * @param info Detected Python information
   */
  void detectionFinished(const PythonInfo& info);

  /**
   * @brief Emitted during venv creation
   * @param message Progress message
   */
  void venvCreationProgress(const QString& message);

  /**
   * @brief Emitted when venv creation is complete
   * @param success true if venv was created successfully
   * @param venv_path Path to created venv (empty on failure)
   * @param error_message Error description if failed
   */
  void venvCreationFinished(bool success, const QString& venv_path, const QString& error_message);

  /**
   * @brief Emitted during pip installation
   * @param message Progress message (package being installed, etc.)
   * @param progress Progress percentage (0-100), -1 if indeterminate
   */
  void installationProgress(const QString& message, int progress);

  /**
   * @brief Emitted when installation is complete
   * @param result Detailed installation result
   */
  void installationFinished(const InstallationResult& result);

  /**
   * @brief Emitted when VerifyImports is complete
   * @param success true if all modules were imported
   * @param error_message Python's error output if not
   */
  void verificationFinished(bool success, const QString& error_message);

  /**
   * @brief Emitted when an error occurs
   * @param error_message Description of the error
   */
  void errorOccurred(const QString& error_message);

 private:
  enum class OperationType
  {
    None,
    VenvCreation,
    Installation,
    Verification
  };

  QString RunPythonCommand(const QString& python_path, const QStringList& args, int timeout_ms = 30000);
  // Emits the finished signal of `operation` with an error if another one runs.
  bool RejectIfBusy(OperationType operation);
  void StartOperation(OperationType operation, const QString& program, const QStringList& args);
  void RunPip(const QStringList& pip_args, const QString& venv_path);
  void OnProcessOutput();
  // Emits the complete lines of `text` as progress of the running operation; an unfinished
  // last line is kept in `partial_line`, or emitted too once the process has ended.
  void EmitProgressLines(const QString& text, QString* partial_line, bool process_ended);
  // VenvCreation: removes the environment unless it was there before the operation.
  void RemoveIncompleteVenv();
  void OnProcessFinished(int exit_code, QProcess::ExitStatus exit_status);
  void OnProcessFailedToStart();
  // Ends the running operation: emits its finished signal.
  void FinishOperation(bool success, const QString& error_message);
  void ParsePythonVersion(const QString& version_string);
  bool CheckModuleAvailable(const QString& python_path, const QString& module_name);
  void DetectCudaSupport(const QString& python_path);

  PythonInfo python_info_;
  bool detection_performed_;
  QProcess* current_process_;
  OperationType current_operation_;
  QString current_venv_path_;
  bool venv_existed_ = false;  // VenvCreation: the directory was there before
  QString stdout_text_;        // Output of the running operation
  QString stderr_text_;
  QString stdout_partial_line_;  // Output after the last newline, not yet emitted
  QString stderr_partial_line_;
};

#endif  // PYTHONENVIRONMENTMANAGER_H
