// PythonEnvironmentManager's asynchronous venv creation, pip install and import check against
// tests/plugins/fake_python.cpp (no Python, no network).

#include "pythonenvironmentmanager.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

namespace
{

constexpr int kTimeoutMs = 10000;

struct VenvResult
{
  bool success = false;
  QString venv_path;
  QString error;
};

class PythonEnvironmentManagerTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(project_.isValid());
    QObject::connect(&manager_, &PythonEnvironmentManager::venvCreationFinished,
                     [this](bool success, const QString& path, const QString& error)
                     { venv_ = VenvResult{success, path, error}; });
    QObject::connect(&manager_, &PythonEnvironmentManager::installationFinished,
                     [this](const InstallationResult& result) { install_ = result; });
    QObject::connect(&manager_, &PythonEnvironmentManager::installationProgress,
                     [this](const QString& message, int) { progress_.append(message); });
    QObject::connect(&manager_, &PythonEnvironmentManager::verificationFinished,
                     [this](bool success, const QString& error)
                     { verify_ = std::make_pair(success, error); });
  }

  QString Venv() const { return PythonEnvironmentManager::GetVenvPath(project_.path()); }

  QString WriteRequirements(const QByteArray& content)
  {
    const QString path = project_.filePath("requirements.txt");
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
    return path;
  }

  void CreateVenv()
  {
    manager_.CreateProjectVenv(project_.path(), FAKE_PYTHON);
    ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
    ASSERT_TRUE(venv_->success) << venv_->error.toStdString();
    venv_.reset();
  }

  QTemporaryDir project_;
  PythonEnvironmentManager manager_;
  std::optional<VenvResult> venv_;
  std::optional<InstallationResult> install_;
  std::optional<std::pair<bool, QString>> verify_;
  QStringList progress_;
};

}  // namespace

TEST_F(PythonEnvironmentManagerTest, CreatesTheProjectVenvAsynchronously)
{
  manager_.CreateProjectVenv(project_.path(), FAKE_PYTHON);
  EXPECT_TRUE(manager_.IsBusy());
  EXPECT_FALSE(venv_.has_value());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
  EXPECT_TRUE(venv_->success) << venv_->error.toStdString();
  EXPECT_EQ(venv_->venv_path, Venv());
  EXPECT_TRUE(PythonEnvironmentManager::HasProjectVenv(project_.path()));
  EXPECT_FALSE(manager_.IsBusy());

  // An existing environment is kept and reported at once.
  venv_.reset();
  manager_.CreateProjectVenv(project_.path(), FAKE_PYTHON);
  ASSERT_TRUE(venv_.has_value());
  EXPECT_TRUE(venv_->success);
}

TEST_F(PythonEnvironmentManagerTest, VenvFailureReportsStderr)
{
  QTemporaryDir project(QDir::tempPath() + "/fail-XXXXXX");
  manager_.CreateProjectVenv(project.path(), FAKE_PYTHON);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
  EXPECT_FALSE(venv_->success);
  EXPECT_TRUE(venv_->error.contains("ensurepip")) << venv_->error.toStdString();
}

TEST_F(PythonEnvironmentManagerTest, FailedVenvIsRemovedAndRetryRecreatesIt)
{
  // ensurepip fails after bin/python3 exists (Ubuntu without python3-venv).
  QFile marker(project_.filePath("venv-fails"));
  ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
  marker.close();
  manager_.CreateProjectVenv(project_.path(), FAKE_PYTHON);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
  EXPECT_FALSE(venv_->success);
  EXPECT_FALSE(QFileInfo::exists(Venv()));
  EXPECT_FALSE(PythonEnvironmentManager::HasProjectVenv(project_.path()));

  // The next setup creates it instead of reporting "already exists".
  ASSERT_TRUE(marker.remove());
  venv_.reset();
  manager_.CreateProjectVenv(project_.path(), FAKE_PYTHON);
  EXPECT_TRUE(manager_.IsBusy());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
  EXPECT_TRUE(venv_->success) << venv_->error.toStdString();
  EXPECT_TRUE(PythonEnvironmentManager::HasProjectVenv(project_.path()));
}

TEST_F(PythonEnvironmentManagerTest, FailedVenvKeepsAnExistingDirectory)
{
  ASSERT_TRUE(QDir().mkpath(Venv()));
  QFile own(QDir(Venv()).filePath("kept.txt"));
  ASSERT_TRUE(own.open(QIODevice::WriteOnly));
  own.close();
  QFile marker(project_.filePath("venv-fails"));
  ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
  marker.close();

  manager_.CreateProjectVenv(project_.path(), FAKE_PYTHON);
  ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
  EXPECT_FALSE(venv_->success);
  EXPECT_TRUE(QFile::exists(QDir(Venv()).filePath("kept.txt")));
}

TEST_F(PythonEnvironmentManagerTest, VenvWithoutPipIsNotAProjectVenv)
{
  QFile python(PythonEnvironmentManager::GetVenvPythonPath(Venv()));
  ASSERT_TRUE(QDir().mkpath(QFileInfo(python).path()));
  ASSERT_TRUE(python.open(QIODevice::WriteOnly));
  python.close();
  EXPECT_FALSE(PythonEnvironmentManager::HasProjectVenv(project_.path()));

  QFile pip(PythonEnvironmentManager::GetVenvPipPath(Venv()));
  ASSERT_TRUE(pip.open(QIODevice::WriteOnly));
  pip.close();
  EXPECT_TRUE(PythonEnvironmentManager::HasProjectVenv(project_.path()));
}

TEST_F(PythonEnvironmentManagerTest, MissingInterpreterFailsToStart)
{
  manager_.CreateProjectVenv(project_.path(), project_.filePath("no/python3"));
  ASSERT_TRUE(QTest::qWaitFor([this]() { return venv_.has_value(); }, kTimeoutMs));
  EXPECT_FALSE(venv_->success);
  EXPECT_TRUE(venv_->error.startsWith("Could not start")) << venv_->error.toStdString();
  EXPECT_FALSE(manager_.IsBusy());
}

TEST_F(PythonEnvironmentManagerTest, InstallsRequirementsWithTheVenvPip)
{
  CreateVenv();
  manager_.InstallRequirements(WriteRequirements("numpy\n"), Venv(), {"--no-build-isolation"});
  ASSERT_TRUE(QTest::qWaitFor([this]() { return install_.has_value(); }, kTimeoutMs));
  EXPECT_TRUE(install_->success) << install_->error_message.toStdString();
  EXPECT_EQ(install_->installed_packages, QStringList{"fake-package-1.0"});
  EXPECT_TRUE(progress_.join('\n').contains("Collecting from"));

  const QFileInfo python(PythonEnvironmentManager::GetVenvPythonPath(Venv()));
  QFile log(python.dir().filePath("calls.log"));
  ASSERT_TRUE(log.open(QIODevice::ReadOnly));
  const QString call = QString::fromUtf8(log.readAll());
  EXPECT_TRUE(call.startsWith("install ")) << call.toStdString();
  EXPECT_TRUE(
      call.contains("-r " + project_.filePath("requirements.txt") + " --no-build-isolation"))
      << call.toStdString();
}

TEST_F(PythonEnvironmentManagerTest, ProgressKeepsLinesSplitAcrossChunksWhole)
{
  CreateVenv();
  manager_.InstallRequirements(WriteRequirements("split\n"), Venv());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return install_.has_value(); }, kTimeoutMs));
  EXPECT_TRUE(install_->success) << install_->error_message.toStdString();
  EXPECT_TRUE(progress_.contains("Downloading partial-package.whl"))
      << progress_.join('|').toStdString();
  EXPECT_FALSE(progress_.contains("Downloading part"));
  EXPECT_TRUE(progress_.contains("Last line without newline")) << progress_.join('|').toStdString();
}

TEST_F(PythonEnvironmentManagerTest, PipFailureReportsStderr)
{
  CreateVenv();
  manager_.InstallRequirements(WriteRequirements("fail\n"), Venv());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return install_.has_value(); }, kTimeoutMs));
  EXPECT_FALSE(install_->success);
  EXPECT_TRUE(install_->error_message.contains("No matching distribution found"))
      << install_->error_message.toStdString();
}

TEST_F(PythonEnvironmentManagerTest, MissingRequirementsFileFailsAtOnce)
{
  manager_.InstallRequirements(project_.filePath("none.txt"), Venv());
  ASSERT_TRUE(install_.has_value());
  EXPECT_FALSE(install_->success);
  EXPECT_FALSE(manager_.IsBusy());
}

TEST_F(PythonEnvironmentManagerTest, CancelStopsPipWithoutFinishedSignal)
{
  CreateVenv();
  manager_.InstallRequirements(WriteRequirements("hang\n"), Venv());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return progress_.join('\n').contains("Collecting"); },
                              kTimeoutMs));

  // A second operation is refused while pip runs.
  manager_.VerifyImports({"torch"}, Venv());
  ASSERT_TRUE(verify_.has_value());
  EXPECT_FALSE(verify_->first);

  manager_.Cancel();
  EXPECT_FALSE(manager_.IsBusy());
  QTest::qWait(100);
  EXPECT_FALSE(install_.has_value());
}

TEST_F(PythonEnvironmentManagerTest, VerifyImportsReportsTheImportError)
{
  CreateVenv();
  manager_.VerifyImports({"torch", "cv2"}, Venv());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return verify_.has_value(); }, kTimeoutMs));
  EXPECT_TRUE(verify_->first) << verify_->second.toStdString();

  verify_.reset();
  manager_.VerifyImports({"torch", "missing_module"}, Venv());
  ASSERT_TRUE(QTest::qWaitFor([this]() { return verify_.has_value(); }, kTimeoutMs));
  EXPECT_FALSE(verify_->first);
  EXPECT_TRUE(verify_->second.contains("No module named 'missing_module'"))
      << verify_->second.toStdString();
}
