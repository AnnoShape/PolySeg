// MainWindow project state around New Project (PS-521). Runs offscreen; the
// modal dialogs of CreateNewProject are driven by a timer.

#include "mainwindow.h"

#include <gtest/gtest.h>

#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <memory>

namespace
{

QByteArray ReadAll(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  return file.readAll();
}

}  // namespace

// Friend of MainWindow: exposes the project state of a window to the tests.
class MainWindowProjectStateTest : public ::testing::Test
{
 protected:
  struct State
  {
    QString project_directory;
    QString project_file;
    QString project_name;
    QString config_directory;
    QStringList images;
    QString current_image;
  };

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
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/labels"));
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/models"));
    QImage image(16, 12, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_a_ + "/images/frame.png"));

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
  }

  void TearDown() override
  {
    // Collect first: deleting a window also deletes its child top-level widgets.
    qDeleteAll(OtherWindows(window_.get()));
    window_.reset();
  }

  static State StateOf(const MainWindow& window)
  {
    return {window.project_directory_,
            window.project_file_path_,
            window.project_config_.GetProjectName(),
            window.project_config_.GetProjectDirectory(),
            window.image_list_,
            window.current_image_path_};
  }

  static bool SaveProjectConfigOf(MainWindow& window) { return window.SaveProjectConfig(); }

  static QList<MainWindow*> OtherWindows(const MainWindow* window)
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

  // Runs CreateNewProject; the New Project dialog gets `name` and `location`
  // and is accepted or cancelled; message boxes are confirmed and recorded.
  void RunNewProject(const QString& name, const QString& location, DialogAction action)
  {
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&]()
                     {
                       QWidget* modal = QApplication::activeModalWidget();
                       if (modal == nullptr)
                         return;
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
                       for (QLineEdit* edit : dialog->findChildren<QLineEdit*>())
                       {
                         edit->setText(edit->placeholderText().isEmpty() ? name : location);
                       }
                       dialog->accept();
                     });
    driver.start();
    window_->CreateNewProject();
    driver.stop();
  }

  static void ExpectSameState(const State& actual, const State& expected)
  {
    EXPECT_EQ(actual.project_directory.toStdString(), expected.project_directory.toStdString());
    EXPECT_EQ(actual.project_file.toStdString(), expected.project_file.toStdString());
    EXPECT_EQ(actual.project_name.toStdString(), expected.project_name.toStdString());
    EXPECT_EQ(actual.config_directory.toStdString(), expected.config_directory.toStdString());
    EXPECT_EQ(actual.images.join(",").toStdString(), expected.images.join(",").toStdString());
    EXPECT_EQ(actual.current_image.toStdString(), expected.current_image.toStdString());
  }

  QTemporaryDir root_;
  QString dir_a_;
  QString file_a_;
  std::unique_ptr<MainWindow> window_;
  QStringList message_boxes_;
};

TEST_F(MainWindowProjectStateTest, LastProjectIsLoadedAtStartup)
{
  const State state = StateOf(*window_);
  EXPECT_EQ(state.project_directory, dir_a_);
  EXPECT_EQ(state.project_file, file_a_);
  EXPECT_EQ(state.project_name, "ProjectA");
  EXPECT_EQ(state.images, QStringList{"frame.png"});
  EXPECT_FALSE(state.current_image.isEmpty());
}

// Regression for PS-521: New Project left the old window pointing at the new
// project, so its saves went into the new project.
TEST_F(MainWindowProjectStateTest, NewProjectKeepsCurrentWindowState)
{
  const State before = StateOf(*window_);
  const QString dir_b = root_.path() + "/ProjectB";
  const QString file_b = dir_b + "/ProjectB.polyseg";

  RunNewProject("ProjectB", root_.path(), DialogAction::kCreate);

  EXPECT_EQ(message_boxes_, QStringList{"Success"});
  ExpectSameState(StateOf(*window_), before);

  // Saving in the old window writes project A, not project B.
  const QByteArray file_b_before = ReadAll(file_b);
  ASSERT_FALSE(file_b_before.isEmpty());
  ASSERT_TRUE(QFile::remove(file_a_));
  EXPECT_TRUE(SaveProjectConfigOf(*window_));
  EXPECT_TRUE(QFile::exists(file_a_));
  EXPECT_EQ(ReadAll(file_b), file_b_before);
  EXPECT_TRUE(window_->AutoSaveCurrentImage());
  EXPECT_TRUE(QDir(dir_b + "/labels").isEmpty());

  // The new window has project B only, nothing of the last project (A).
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  const State created = StateOf(*others.first());
  EXPECT_EQ(created.project_directory, dir_b);
  EXPECT_EQ(created.project_file, file_b);
  EXPECT_EQ(created.project_name, "ProjectB");
  EXPECT_EQ(created.config_directory, dir_b);
  EXPECT_TRUE(created.images.isEmpty());
  EXPECT_TRUE(created.current_image.isEmpty());
}

TEST_F(MainWindowProjectStateTest, FailedNewProjectKeepsCurrentWindowState)
{
  const State before = StateOf(*window_);
  ASSERT_TRUE(QDir().mkpath(root_.path() + "/Existing"));

  RunNewProject("Existing", root_.path(), DialogAction::kCreate);

  EXPECT_EQ(message_boxes_, QStringList{"Error"});
  ExpectSameState(StateOf(*window_), before);
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
  EXPECT_TRUE(QDir(root_.path() + "/Existing").isEmpty());
}

TEST_F(MainWindowProjectStateTest, CancelledNewProjectKeepsCurrentWindowState)
{
  const State before = StateOf(*window_);
  const QStringList entries_before = QDir(root_.path()).entryList(QDir::AllEntries);

  RunNewProject("ProjectB", root_.path(), DialogAction::kCancel);

  EXPECT_TRUE(message_boxes_.isEmpty());
  ExpectSameState(StateOf(*window_), before);
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
  EXPECT_EQ(QDir(root_.path()).entryList(QDir::AllEntries), entries_before);
}

int main(int argc, char** argv)
{
  // Keep the user's PolySeg settings (last project, recent projects) out of the test.
  QTemporaryDir settings_dir;
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, settings_dir.path());
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir.path());
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
