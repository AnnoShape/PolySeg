// MainWindow project state around New Project and Open Recent (PS-521). Runs
// offscreen; the modal dialogs are driven by a timer.

#include "mainwindow.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <tuple>

#include "aipluginmanager.h"
#include "projectcreator.h"

namespace
{

QByteArray ReadAll(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return file.readAll();
}

bool WriteAll(const QString& path, const QByteArray& data)
{
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

// Comparable snapshot of a window's project state.
struct State
{
  std::string project_directory;
  std::string project_file;
  std::string project_name;
  std::string config_directory;
  std::string images;
  std::string current_image;
  std::string plugin_directory;

  auto Tie() const
  {
    return std::tie(project_directory, project_file, project_name, config_directory, images,
                    current_image, plugin_directory);
  }
  bool operator==(const State& other) const { return Tie() == other.Tie(); }
};

void PrintTo(const State& s, std::ostream* os)
{
  *os << "{dir=" << s.project_directory << " file=" << s.project_file << " name=" << s.project_name
      << " config_dir=" << s.config_directory << " images=" << s.images
      << " current=" << s.current_image << " plugin_dir=" << s.plugin_directory << "}";
}

State StateOf(const MainWindow& window)
{
  return {window.ProjectDirectory().toStdString(),
          window.ProjectFilePath().toStdString(),
          window.Config().GetProjectName().toStdString(),
          window.Config().GetProjectDirectory().toStdString(),
          window.ImageList().join(",").toStdString(),
          window.CurrentImagePath().toStdString(),
          window.PluginManager()->ProjectDirectory().toStdString()};
}

QList<MainWindow*> OtherWindows(const MainWindow* window)
{
  QList<MainWindow*> result;
  for (QWidget* widget : QApplication::topLevelWidgets())
  {
    auto* other = qobject_cast<MainWindow*>(widget);
    if (other != nullptr && other != window)
      result << other;
  }
  return result;
}

}  // namespace

class MainWindowProjectStateTest : public ::testing::Test
{
 protected:
  enum class DialogAction
  {
    kCreate,
    kCancel
  };

  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_a_ = root_.path() + "/ProjectA";
    file_a_ = dir_a_ + "/ProjectA.polyseg";
    label_a_ = dir_a_ + "/labels/frame.txt";
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/labels"));
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/models"));
    QImage image(16, 12, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_a_ + "/images/frame.png"));
    ASSERT_TRUE(WriteAll(label_a_, "0 0.25 0.25 0.75 0.25 0.75 0.75\n"));

    ProjectConfig config;
    config.SetProjectName("ProjectA");
    config.AddClass("leg", QColor(10, 20, 30));
    ASSERT_TRUE(config.SaveToFile(file_a_));

    // QSettings were redirected to a temporary directory in main().
    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", file_a_);
    settings.sync();

    window_ = std::make_unique<MainWindow>();
    ASSERT_EQ(window_->ProjectDirectory(), dir_a_);
    ASSERT_FALSE(window_->CurrentImagePath().isEmpty());

    // Auto-save really writes A's polygon; keep its bytes for later checks.
    ASSERT_TRUE(window_->AutoSaveCurrentImage());
    label_a_bytes_ = ReadAll(label_a_);
    ASSERT_TRUE(label_a_bytes_.startsWith("0 ")) << label_a_bytes_.toStdString();
  }

  void TearDown() override
  {
    // Collect first: deleting a window also deletes its child top-level widgets.
    qDeleteAll(OtherWindows(window_.get()));
    window_.reset();
  }

  // Confirms message boxes (recording their titles) and fills in or cancels
  // the New Project dialog while `run` executes. After 5 s any modal widget is
  // closed and the test fails, so a wrong dialog never hangs the run.
  void DriveDialogs(const std::function<void()>& run, const QString& name = {},
                    const QString& location = {}, DialogAction action = DialogAction::kCreate)
  {
    QElapsedTimer elapsed;
    elapsed.start();
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       QWidget* modal = QApplication::activeModalWidget();
                       if (modal == nullptr)
                         return;
                       if (elapsed.elapsed() > 5000)
                       {
                         ADD_FAILURE()
                             << "unexpected modal widget: " << modal->windowTitle().toStdString();
                         if (auto* dialog = qobject_cast<QDialog*>(modal))
                         {
                           dialog->reject();
                         }
                         else
                         {
                           modal->close();
                         }
                         return;
                       }
                       if (auto* box = qobject_cast<QMessageBox*>(modal))
                       {
                         message_boxes_ << box->windowTitle();
                         box->done(QMessageBox::Ok);
                         return;
                       }
                       auto* dialog = qobject_cast<QDialog*>(modal);
                       if (dialog == nullptr || dialog->windowTitle() != "New Project")
                         return;
                       if (action == DialogAction::kCancel)
                       {
                         dialog->reject();
                         return;
                       }
                       auto* name_edit = dialog->findChild<QLineEdit*>("projectNameEdit");
                       auto* location_edit = dialog->findChild<QLineEdit*>("projectLocationEdit");
                       if (name_edit == nullptr || location_edit == nullptr)
                         return;  // watchdog fails
                       name_edit->setText(name);
                       location_edit->setText(location);
                       dialog->accept();
                     });
    driver.start();
    run();
    driver.stop();
  }

  void RunNewProject(const QString& name, const QString& location, DialogAction action)
  {
    DriveDialogs([this]() { window_->CreateNewProject(); }, name, location, action);
  }

  QTemporaryDir root_;
  QString dir_a_;
  QString file_a_;
  QString label_a_;
  QByteArray label_a_bytes_;
  std::unique_ptr<MainWindow> window_;
  QStringList message_boxes_;
};

TEST_F(MainWindowProjectStateTest, LastProjectIsLoadedAtStartup)
{
  const State state = StateOf(*window_);
  EXPECT_EQ(state.project_file, file_a_.toStdString());
  EXPECT_EQ(state.project_name, "ProjectA");
  EXPECT_EQ(state.images, "frame.png");
  EXPECT_EQ(state.plugin_directory, dir_a_.toStdString());
}

// Regression for PS-521: New Project left the old window pointing at the new
// project, so its saves went into the new project; the new window kept the
// last project's image with the new project's paths.
TEST_F(MainWindowProjectStateTest, NewProjectKeepsCurrentWindowState)
{
  const State before = StateOf(*window_);
  const QString dir_b = root_.path() + "/ProjectB";
  const QString file_b = dir_b + "/ProjectB.polyseg";

  RunNewProject("ProjectB", root_.path(), DialogAction::kCreate);

  EXPECT_EQ(message_boxes_, QStringList{"Success"});
  EXPECT_EQ(StateOf(*window_), before);

  // Saving in the old window writes project A only.
  const QByteArray file_b_before = ReadAll(file_b);
  ASSERT_FALSE(file_b_before.isEmpty());
  ASSERT_TRUE(QFile::remove(file_a_));
  message_boxes_.clear();
  DriveDialogs([this]() { window_->SaveProject(); });
  EXPECT_EQ(message_boxes_, QStringList{"Success"});
  EXPECT_TRUE(QFile::exists(file_a_));
  EXPECT_EQ(ReadAll(file_b), file_b_before);
  EXPECT_TRUE(window_->AutoSaveCurrentImage());
  EXPECT_EQ(ReadAll(label_a_), label_a_bytes_);
  EXPECT_TRUE(QDir(dir_b + "/labels").isEmpty());

  // The new window holds project B only, nothing of the last project (A).
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  MainWindow* created = others.first();
  const State state = StateOf(*created);
  EXPECT_EQ(state.project_directory, dir_b.toStdString());
  EXPECT_EQ(state.project_file, file_b.toStdString());
  EXPECT_EQ(state.project_name, "ProjectB");
  EXPECT_EQ(state.config_directory, dir_b.toStdString());
  EXPECT_EQ(state.images, "");
  EXPECT_EQ(state.current_image, "");
  EXPECT_EQ(state.plugin_directory, dir_b.toStdString());
  EXPECT_TRUE(created->AutoSaveCurrentImage());
  EXPECT_TRUE(QDir(dir_b + "/labels").isEmpty());
  EXPECT_EQ(ReadAll(label_a_), label_a_bytes_);
}

TEST_F(MainWindowProjectStateTest, FailedNewProjectKeepsCurrentWindowState)
{
  const State before = StateOf(*window_);
  ASSERT_TRUE(QDir().mkpath(root_.path() + "/Existing"));

  RunNewProject("Existing", root_.path(), DialogAction::kCreate);

  EXPECT_EQ(message_boxes_, QStringList{"Error"});
  EXPECT_EQ(StateOf(*window_), before);
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
  EXPECT_TRUE(QDir(root_.path() + "/Existing").isEmpty());
}

TEST_F(MainWindowProjectStateTest, CancelledNewProjectKeepsCurrentWindowState)
{
  const State before = StateOf(*window_);
  const QStringList entries_before = QDir(root_.path()).entryList(QDir::AllEntries);

  RunNewProject("ProjectB", root_.path(), DialogAction::kCancel);

  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_EQ(StateOf(*window_), before);
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
  EXPECT_EQ(QDir(root_.path()).entryList(QDir::AllEntries), entries_before);
}

TEST_F(MainWindowProjectStateTest, UnwritableLocationKeepsCurrentWindowState)
{
  // The location is read-only, so the project folder cannot be created.
  const QString location = root_.path() + "/readonly";
  ASSERT_TRUE(QDir().mkdir(location));
  QFile::setPermissions(location, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  const bool permissions_enforced = !QDir().mkdir(location + "/probe");
  const State before = StateOf(*window_);

  RunNewProject("ProjectB", location, DialogAction::kCreate);
  QFile::setPermissions(location,
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  if (!permissions_enforced) GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_EQ(message_boxes_, QStringList{"Project Not Created"});
  EXPECT_EQ(StateOf(*window_), before);
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
  EXPECT_TRUE(QDir(location).isEmpty());
}

// Open Recent of a project without images: the new window must not keep the
// last project's image (it used to run LoadLastProject first).
TEST_F(MainWindowProjectStateTest, OpenRecentWindowHoldsOnlyThatProject)
{
  const projectcreator::NewProject b =
      projectcreator::CreateProject(root_.path(), "ProjectB", ProjectConfig());
  ASSERT_EQ(b.status, projectcreator::Status::kOk) << b.error.toStdString();
  const State before = StateOf(*window_);

  QAction action;
  action.setData(b.project_file);
  QObject::connect(&action, &QAction::triggered, window_.get(), &MainWindow::OpenRecentProject);
  DriveDialogs([&action]() { action.trigger(); });

  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_EQ(StateOf(*window_), before);
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  const State state = StateOf(*others.first());
  EXPECT_EQ(state.project_directory, b.directory.toStdString());
  EXPECT_EQ(state.project_name, "ProjectB");
  EXPECT_EQ(state.images, "");
  EXPECT_EQ(state.current_image, "");
  EXPECT_EQ(state.plugin_directory, b.directory.toStdString());
  EXPECT_TRUE(others.first()->AutoSaveCurrentImage());
  EXPECT_TRUE(QDir(b.directory + "/labels").isEmpty());
}

// ctest reports this exit code as skipped (SKIP_RETURN_CODE in CMakeLists.txt).
constexpr int kSkipped = 77;

int main(int argc, char** argv)
{
  // Keep the user's PolySeg settings (last project, recent projects) out of the
  // test. If the redirection does not take effect (e.g. registry or plist
  // backends), do not run at all instead of overwriting real settings.
  QTemporaryDir settings_dir;
  if (!settings_dir.isValid())
  {
    std::puts("mainwindow_tests: no temporary settings directory, tests not run");
    return kSkipped;
  }
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings_dir.path());
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir.path());
  QApplication app(argc, argv);
  if (!QSettings("PolySeg", "PolySeg").fileName().startsWith(settings_dir.path()))
  {
    std::puts("mainwindow_tests: QSettings cannot be redirected here, tests not run");
    return kSkipped;
  }
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
