// MainWindow project state around New Project and Open Recent. Runs
// offscreen; the modal dialogs are driven by a timer.

#include "mainwindow.h"

#include <gtest/gtest.h>

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHelpEvent>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTextEdit>
#include <QTimer>
#include <QToolTip>

#include <cstdio>
#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <tuple>

#include "aipluginmanager.h"
#include "classguidelinewindow.h"
#include "edgeassist.h"
#include "fakeservesession.h"
#include "plugintrust.h"
#include "polygoncanvas.h"
#include "projectcreator.h"
#include "projectsettingstab.h"
#include "settingsdialog.h"
#include "shortcutssettingstab.h"
#include "skiponwindows.h"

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

  // Confirms message boxes (recording their titles and texts; the button named
  // `press_button_` when the box has one), picks `pick_item_` in an item
  // dialog (cancels it when empty) and fills in or cancels
  // the New Project dialog while `run` executes. After 5 s any modal widget is
  // closed and the test fails, so a wrong dialog never hangs the run.
  void DriveDialogs(const std::function<void()>& run, const QString& name = {},
                    const QString& location = {}, DialogAction action = DialogAction::kCreate)
  {
    QElapsedTimer elapsed;
    elapsed.start();
    bool submitted = false;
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
                         message_texts_ << box->text();
                         for (QAbstractButton* button : box->buttons())
                         {
                           if (!press_button_.isEmpty() && button->text() == press_button_)
                           {
                             button->click();
                             return;
                           }
                         }
                         box->done(QMessageBox::Ok);
                         return;
                       }
                       if (auto* input = qobject_cast<QInputDialog*>(modal))
                       {
                         item_dialogs_ << input->labelText();
                         item_choices_ = input->comboBoxItems();
                         if (pick_item_.isEmpty())
                         {
                           input->reject();
                           return;
                         }
                         input->setTextValue(pick_item_);
                         input->accept();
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
                       if (submitted)
                       {
                         // Still open after Create: record the inline error and give up.
                         for (auto* error : dialog->findChildren<QLabel*>())
                         {
                           if (error->objectName().endsWith("Error") && !error->isHidden())
                             dialog_errors_ << error->text();
                         }
                         dialog->reject();
                         return;
                       }
                       name_edit->setText(name);
                       location_edit->setText(location);
                       submitted = true;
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
  QStringList message_texts_;
  QString press_button_;
  QString pick_item_;
  QStringList item_dialogs_;
  QStringList item_choices_;
  QStringList dialog_errors_;  // inline errors of a New Project dialog that stayed open
};

TEST_F(MainWindowProjectStateTest, LastProjectIsLoadedAtStartup)
{
  const State state = StateOf(*window_);
  EXPECT_EQ(state.project_file, file_a_.toStdString());
  EXPECT_EQ(state.project_name, "ProjectA");
  EXPECT_EQ(state.images, "frame.png");
  EXPECT_EQ(state.plugin_directory, dir_a_.toStdString());
}

// statistics.total_polygons used to be written as 0; the scan counts the polygons of
// all label files, and the project file stores the count.
TEST_F(MainWindowProjectStateTest, ScanCountsPolygonsForProjectFile)
{
  EXPECT_EQ(window_->Config().GetTotalPolygons(), 1);

  QImage image(16, 12, QImage::Format_RGB32);
  image.fill(Qt::gray);
  ASSERT_TRUE(image.save(dir_a_ + "/images/second.png"));
  ASSERT_TRUE(WriteAll(dir_a_ + "/labels/second.txt",
                       "0 0.1 0.1 0.4 0.1 0.4 0.4\n0 0.5 0.5 0.9 0.5 0.9 0.9\n"));
  window_.reset();
  window_ = std::make_unique<MainWindow>();
  EXPECT_EQ(window_->Config().GetTotalPolygons(), 3);
  EXPECT_EQ(window_->Config().GetLabeledImages(), 2);

  ASSERT_TRUE(window_->ApplyProjectConfigEdits(window_->Config()));
  const QJsonObject stats =
      QJsonDocument::fromJson(ReadAll(file_a_)).object()["statistics"].toObject();
  EXPECT_EQ(stats["total_polygons"].toInt(-1), 3);
  EXPECT_EQ(stats["labeled_images"].toInt(-1), 2);
}

// Regression: New Project left the old window pointing at the new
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

  // The dialog stays open with the error next to the name.
  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_EQ(dialog_errors_, QStringList{"Project already exists!"});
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

// Open Project accepts a folder whose project file has another name
// (renamed or copied project folder) and the project file itself.
TEST_F(MainWindowProjectStateTest, OpenProjectFolderWithRenamedProjectFile)
{
  const projectcreator::NewProject b =
      projectcreator::CreateProject(root_.path(), "ProjectB", ProjectConfig());
  ASSERT_EQ(b.status, projectcreator::Status::kOk) << b.error.toStdString();
  const QString renamed = root_.path() + "/ProjectB_v2";
  ASSERT_TRUE(QDir().rename(b.directory, renamed));
  const State before = StateOf(*window_);

  DriveDialogs([&]() { window_->OpenProjectPath(renamed); });

  EXPECT_EQ(message_boxes_, QStringList{"Project Opened"});
  EXPECT_EQ(StateOf(*window_), before);
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  const State state = StateOf(*others.first());
  EXPECT_EQ(state.project_file, (renamed + "/ProjectB.polyseg").toStdString());
  EXPECT_EQ(state.project_directory, renamed.toStdString());
  EXPECT_EQ(state.project_name, "ProjectB");

  // The project file chosen directly raises the same window.
  message_boxes_.clear();
  DriveDialogs([&]() { window_->OpenProjectPath(renamed + "/ProjectB.polyseg"); });
  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_EQ(OtherWindows(window_.get()).size(), 1);
}

TEST_F(MainWindowProjectStateTest, OpenProjectFolderWithSeveralFilesLetsUserPick)
{
  const QString dir = root_.path() + "/Several";
  ASSERT_TRUE(QDir().mkpath(dir + "/images"));
  ProjectConfig first;
  first.SetProjectName("First");
  ASSERT_TRUE(first.SaveToFile(dir + "/first.polyseg"));
  ProjectConfig second;
  second.SetProjectName("Second");
  ASSERT_TRUE(second.SaveToFile(dir + "/second.polyseg"));

  // Cancel: nothing opens.
  DriveDialogs([&]() { window_->OpenProjectPath(dir); });
  EXPECT_EQ(item_dialogs_.size(), 1);
  EXPECT_EQ(item_choices_, (QStringList{"first.polyseg", "second.polyseg"}));
  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());

  pick_item_ = "second.polyseg";
  DriveDialogs([&]() { window_->OpenProjectPath(dir); });
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  EXPECT_EQ(others.first()->ProjectFilePath(), dir + "/second.polyseg");
  EXPECT_EQ(others.first()->Config().GetProjectName(), "Second");
}

TEST_F(MainWindowProjectStateTest, OpenProjectShowsWhyItFailed)
{
  const QString empty_dir = root_.path() + "/NoProject";
  ASSERT_TRUE(QDir().mkpath(empty_dir));
  DriveDialogs([&]() { window_->OpenProjectPath(empty_dir); });
  ASSERT_EQ(message_texts_.size(), 1);
  EXPECT_TRUE(message_texts_.first().contains("No project file (*.polyseg) found"))
      << message_texts_.first().toStdString();

  const QString broken_dir = root_.path() + "/Broken";
  ASSERT_TRUE(QDir().mkpath(broken_dir));
  ASSERT_TRUE(WriteAll(broken_dir + "/Broken.polyseg", "{\n  \"name\": \"Broken\",\n"));
  message_boxes_.clear();
  message_texts_.clear();
  DriveDialogs([&]() { window_->OpenProjectPath(broken_dir); });
  EXPECT_EQ(message_boxes_, QStringList{"Error"});
  ASSERT_EQ(message_texts_.size(), 1);
  EXPECT_TRUE(message_texts_.first().contains(
      "Invalid JSON in " + QDir::toNativeSeparators(broken_dir + "/Broken.polyseg") + " at line 3"))
      << message_texts_.first().toStdString();
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
}

// A project folder copied to another path opens with its paths inside
// the copy; files missing from the copy give one warning, and the project opens.
TEST_F(MainWindowProjectStateTest, CopiedProjectOpensAndWarnsOnceAboutMissingFiles)
{
  const QString original = root_.path() + "/Original";
  ASSERT_TRUE(QDir().mkpath(original + "/images"));
  ASSERT_TRUE(QDir().mkpath(original + "/models"));
  ASSERT_TRUE(WriteAll(original + "/models/best.pt", "model"));
  ProjectConfig config;
  config.SetProjectName("Original");
  config.SetProjectDirectory(original);
  ModelVersion model;
  model.name = "v1";
  model.path = original + "/models/best.pt";  // as chosen in a file dialog
  config.AddModelVersion(model);
  ASSERT_TRUE(config.SaveToFile(original + "/Original.polyseg"));

  const QString copy = root_.path() + "/Copy";
  ASSERT_TRUE(QDir().mkpath(copy + "/images"));
  ASSERT_TRUE(QDir().mkpath(copy + "/models"));
  ASSERT_TRUE(QFile::copy(original + "/Original.polyseg", copy + "/Original.polyseg"));
  ASSERT_TRUE(QFile::copy(original + "/models/best.pt", copy + "/models/best.pt"));
  const QString without_model = root_.path() + "/CopyWithoutModel";
  ASSERT_TRUE(QDir().mkpath(without_model + "/images"));
  ASSERT_TRUE(QFile::copy(original + "/Original.polyseg", without_model + "/Original.polyseg"));
  ASSERT_TRUE(QDir(original).removeRecursively());

  DriveDialogs([&]() { window_->OpenProjectPath(copy); });
  EXPECT_EQ(message_boxes_, QStringList{"Project Opened"});
  ASSERT_EQ(OtherWindows(window_.get()).size(), 1);
  const ProjectConfig& opened = OtherWindows(window_.get()).first()->Config();
  ASSERT_EQ(opened.GetModelVersions().size(), 1);
  EXPECT_EQ(opened.ModelFilePath(opened.GetModelVersions().first()), copy + "/models/best.pt");

  // The copy without the model file: one warning naming it, and the project opens.
  message_boxes_.clear();
  message_texts_.clear();
  DriveDialogs([&]() { window_->OpenProjectPath(without_model); });
  EXPECT_EQ(message_boxes_, (QStringList{"Missing Project Files", "Project Opened"}));
  ASSERT_FALSE(message_texts_.isEmpty());
  const QString warning = message_texts_.first();
  EXPECT_TRUE(warning.contains("Model 'v1': " + QDir::toNativeSeparators("models/best.pt")))
      << warning.toStdString();
  EXPECT_EQ(OtherWindows(window_.get()).size(), 2);
}

// A project of a newer major version opens only after the warning, and keeps
// its version and unknown keys when saved.
TEST_F(MainWindowProjectStateTest, NewerProjectVersionNeedsConfirmation)
{
  const QString dir = root_.path() + "/Future";
  ASSERT_TRUE(QDir().mkpath(dir + "/images"));
  const QString file = dir + "/Future.polyseg";
  ASSERT_TRUE(WriteAll(file, R"({"version": "2.0", "name": "Future", "layers": [1]})"));

  DriveDialogs([&]() { window_->OpenProjectPath(dir); });
  EXPECT_EQ(message_boxes_, QStringList{"Newer Project Version"});
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());

  message_boxes_.clear();
  press_button_ = "Open Anyway";
  DriveDialogs([&]() { window_->OpenProjectPath(dir); });
  EXPECT_EQ(message_boxes_, (QStringList{"Newer Project Version", "Project Opened"}));
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  EXPECT_EQ(others.first()->Config().GetVersion(), "2.0");
  DriveDialogs([&]() { others.first()->SaveProject(); });
  const QJsonObject saved = QJsonDocument::fromJson(ReadAll(file)).object();
  EXPECT_EQ(saved["version"].toString(), "2.0");
  EXPECT_EQ(saved["layers"].toArray(), QJsonArray{1});
}

// At startup no dialog asks: a newer last project is not opened.
TEST_F(MainWindowProjectStateTest, NewerLastProjectIsNotLoadedAtStartup)
{
  const QString dir = root_.path() + "/Future";
  ASSERT_TRUE(QDir().mkpath(dir));
  const QString file = dir + "/Future.polyseg";
  ASSERT_TRUE(WriteAll(file, R"({"version": "3.1", "name": "Future"})"));
  QSettings settings("PolySeg", "PolySeg");
  settings.setValue("lastProject", file);
  settings.sync();

  MainWindow window;
  EXPECT_TRUE(window.ProjectFilePath().isEmpty());
  EXPECT_TRUE(window.statusBar()->currentMessage().contains("newer PolySeg (project version 3.1)"))
      << window.statusBar()->currentMessage().toStdString();
  EXPECT_EQ(ReadAll(file), QByteArray(R"({"version": "3.1", "name": "Future"})"));
}

// ---------------------------------------------------------------------------
// Class guidelines in the main window (F2 window, status bar tooltip,
// guideline edits from the shortcuts dialog, New Project based on this one).
// ---------------------------------------------------------------------------

class MainWindowGuidelineTest : public MainWindowProjectStateTest
{
 protected:
  void SetUp() override
  {
    MainWindowProjectStateTest::SetUp();
    if (HasFatalFailure())
      return;

    // Class ids that differ from the list positions: leg (id 5) first, arm (id 2).
    QJsonObject project = QJsonDocument::fromJson(ReadAll(file_a_)).object();
    QJsonArray classes;
    classes.append(QJsonObject{{"id", 5},
                               {"index", 0},
                               {"name", "leg"},
                               {"color", "#ff0000"},
                               {"description", "Lower limb"},
                               {"example_images", QJsonArray{"guidelines/class_5/a.png"}}});
    classes.append(QJsonObject{{"id", 2}, {"index", 1}, {"name", "arm"}, {"color", "#00ff00"}});
    project["classes"] = classes;
    ASSERT_TRUE(WriteAll(file_a_, QJsonDocument(project).toJson()));
    ASSERT_TRUE(QDir().mkpath(dir_a_ + "/guidelines/class_5"));
    QImage example(32, 16, QImage::Format_RGB32);
    example.fill(Qt::green);
    ASSERT_TRUE(example.save(dir_a_ + "/guidelines/class_5/a.png"));

    window_.reset();
    window_ = std::make_unique<MainWindow>();
    ASSERT_EQ(window_->Config().GetClasses().size(), 2);
    ASSERT_EQ(window_->CurrentClassId(), 5);
  }

  QAction* GuidelineAction() const
  {
    return window_->findChild<QAction*>("actionShowClassGuideline");
  }

  // Replaces the label file of the open image and opens the project again.
  void ReloadWithLabel(const QByteArray& label)
  {
    window_.reset();
    ASSERT_TRUE(WriteAll(label_a_, label));
    window_ = std::make_unique<MainWindow>();
    ASSERT_NE(Canvas(), nullptr);
    ASSERT_EQ(Canvas()->GetAnnotationCount(), label.count('\n'));
  }

  PolygonCanvas* Canvas() const { return window_->findChild<PolygonCanvas*>(); }

  enum class Channel
  {
    kRed,
    kGreen,
    kBlue
  };

  // Pixels of the rendered canvas in which `channel` clearly dominates the other two.
  int DominantPixels(Channel channel) const
  {
    const QImage frame = Canvas()->grab().toImage().convertToFormat(QImage::Format_RGB32);
    int count = 0;
    for (int y = 0; y < frame.height(); ++y)
    {
      for (int x = 0; x < frame.width(); ++x)
      {
        const QColor c = frame.pixelColor(x, y);
        const int r = c.red();
        const int g = c.green();
        const int b = c.blue();
        const bool dominant = channel == Channel::kRed     ? r > g + 100 && r > b + 100
                              : channel == Channel::kGreen ? g > r + 100 && g > b + 100
                                                           : b > r + 100 && b > g + 100;
        if (dominant)
          ++count;
      }
    }
    return count;
  }

  // Text of the Project Statistics dialog.
  QString ProjectStatisticsText()
  {
    QString text;
    QTimer driver;
    driver.setInterval(10);
    QObject::connect(&driver, &QTimer::timeout,
                     [&text]()
                     {
                       auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                       if (dialog == nullptr)
                         return;
                       if (auto* edit = dialog->findChild<QTextEdit*>())
                         text = edit->toPlainText();
                       dialog->accept();
                     });
    driver.start();
    window_->ShowProjectStatistics();
    return text;
  }

  QLabel* ClassStatusLabel() const
  {
    for (QLabel* label : window_->statusBar()->findChildren<QLabel*>())
    {
      if (label->text().startsWith("Class:") || label->text().startsWith("Select 1-9"))
        return label;
    }
    return nullptr;
  }
};

TEST_F(MainWindowGuidelineTest, StatusBarLooksUpClassById)
{
  QLabel* label = ClassStatusLabel();
  ASSERT_NE(label, nullptr);
  EXPECT_EQ(label->text(), "Class: leg [1/2]");
  window_->SelectClassByNumber(2);
  EXPECT_EQ(label->text(), "Class: arm [2/2]");
}

// Label files and segments store ProjectClass::id; the color table used to be filled by
// ProjectClass::index, so class id 2 (arm) was drawn with the fallback color.
TEST_F(MainWindowGuidelineTest, ColorsAndStatusBarFollowClassIdAfterReorder)
{
  QLabel* label = ClassStatusLabel();
  ASSERT_NE(label, nullptr);
  QVector<QColor> colors = window_->BuildClassColorTable();
  EXPECT_EQ(colors.value(5), QColor("#ff0000"));
  EXPECT_EQ(colors.value(2), QColor("#00ff00"));

  // Move arm (id 2) to the top: positions and indices change, ids and colors do not.
  ProjectConfig edited = window_->Config();
  edited.MoveClass(2, -1);
  ASSERT_EQ(edited.GetClasses()[0].id, 2);
  window_->ApplyProjectConfigEdits(edited);
  EXPECT_EQ(window_->CurrentClassId(), 5);
  EXPECT_EQ(label->text(), "Class: leg [2/2]");
  colors = window_->BuildClassColorTable();
  EXPECT_EQ(colors.value(5), QColor("#ff0000"));
  EXPECT_EQ(colors.value(2), QColor("#00ff00"));
  window_->SelectClassByNumber(1);
  EXPECT_EQ(window_->CurrentClassId(), 2);
  EXPECT_EQ(label->text(), "Class: arm [1/2]");

  // Removing leg leaves arm with its id and color.
  edited = window_->Config();
  edited.RemoveClass(5);
  window_->ApplyProjectConfigEdits(edited);
  EXPECT_EQ(label->text(), "Class: arm [1/1]");
  EXPECT_EQ(window_->BuildClassColorTable().value(2), QColor("#00ff00"));
}

// ApplyProjectConfigEdits pushes the new color table to the canvas: a polygon of class id 5
// is drawn in the edited color at once, not only after the next image load.
TEST_F(MainWindowGuidelineTest, EditedClassColorIsDrawnAtOnce)
{
  ReloadWithLabel("5 0.1 0.1 0.9 0.1 0.9 0.9 0.1 0.9\n");
  EXPECT_GT(DominantPixels(Channel::kRed), 0);

  ProjectConfig edited = window_->Config();
  ProjectClass* leg = edited.GetClass(5);
  ASSERT_NE(leg, nullptr);
  leg->color = QColor("#0000ff");
  ASSERT_TRUE(window_->ApplyProjectConfigEdits(edited));
  ASSERT_EQ(window_->BuildClassColorTable().value(5), QColor("#0000ff"));
  EXPECT_GT(DominantPixels(Channel::kBlue), 0);
  EXPECT_EQ(DominantPixels(Channel::kRed), 0);
}

// Ctrl+1-9 moves the selected polygon to a class (plain 1-9 only picks the class for
// drawing); the change is drawn at once, auto-saved, undoable and read back from the label file.
TEST_F(MainWindowGuidelineTest, CtrlNumberMovesSelectedPolygonToClass)
{
  ReloadWithLabel("5 0.1 0.1 0.9 0.1 0.9 0.9 0.1 0.9\n");
  const segcore::IAnnotationSet* set = Canvas()->GetAnnotationSet();
  ASSERT_NE(set, nullptr);
  ASSERT_EQ(set->GetSegments().size(), 1u);
  auto class_in_file = [this]() { return ReadAll(label_a_).left(2); };

  // Without a selection Ctrl+2 only selects the class, like 2
  QTest::keyClick(window_.get(), Qt::Key_2, Qt::ControlModifier);
  EXPECT_EQ(window_->CurrentClassId(), 2);
  EXPECT_EQ(set->GetSegments()[0].class_id, 5);
  EXPECT_FALSE(Canvas()->CanUndo());

  Canvas()->SelectPolygon(QPointF(8, 6));
  ASSERT_NE(set->GetSelectedSegmentId(), segcore::kInvalidSegmentId);
  QTest::keyClick(window_.get(), Qt::Key_1);  // leg: the selection keeps its class
  EXPECT_EQ(window_->CurrentClassId(), 5);
  EXPECT_EQ(set->GetSegments()[0].class_id, 5);
  EXPECT_EQ(class_in_file(), "5 ");

  QTest::keyClick(window_.get(), Qt::Key_2, Qt::ControlModifier);
  EXPECT_EQ(window_->CurrentClassId(), 2);
  EXPECT_EQ(set->GetSegments()[0].class_id, 2);
  EXPECT_EQ(set->GetSelectedSegmentId(), set->GetSegments()[0].id);
  EXPECT_EQ(class_in_file(), "2 ");
  EXPECT_TRUE(window_->statusBar()->currentMessage().contains("arm"));
  EXPECT_GT(DominantPixels(Channel::kGreen), 0);
  EXPECT_EQ(DominantPixels(Channel::kRed), 0);

  window_->Undo();
  EXPECT_EQ(set->GetSegments()[0].class_id, 5);
  EXPECT_EQ(class_in_file(), "5 ");
  window_->Redo();
  EXPECT_EQ(class_in_file(), "2 ");

  // Reopening the project reads the new class back
  window_.reset();
  window_ = std::make_unique<MainWindow>();
  ASSERT_NE(Canvas(), nullptr);
  ASSERT_EQ(Canvas()->GetAnnotationSet()->GetSegments().size(), 1u);
  EXPECT_EQ(Canvas()->GetAnnotationSet()->GetSegments()[0].class_id, 2);
}

// "Change Class of Selected" (Shift+C by default) moves the selection to the current class.
TEST_F(MainWindowGuidelineTest, ChangeClassActionUsesCurrentClass)
{
  ReloadWithLabel("5 0.1 0.1 0.9 0.1 0.9 0.9 0.1 0.9\n");
  auto* action = window_->findChild<QAction*>("actionChangeSelectedClass");
  ASSERT_NE(action, nullptr);
  EXPECT_EQ(action->shortcut(), QKeySequence("Shift+C"));
  EXPECT_EQ(ShortcutsSettingsTab::DefaultShortcuts().value("Change Class of Selected"), "Shift+C");

  window_->SelectClassByNumber(2);
  action->trigger();  // nothing selected: nothing changes
  const segcore::IAnnotationSet* set = Canvas()->GetAnnotationSet();
  EXPECT_EQ(set->GetSegments()[0].class_id, 5);
  EXPECT_FALSE(Canvas()->CanUndo());

  Canvas()->SelectPolygon(QPointF(8, 6));
  action->trigger();
  EXPECT_EQ(set->GetSegments()[0].class_id, 2);
  EXPECT_TRUE(ReadAll(label_a_).startsWith("2 "));
}

// A class created by a plugin (AddClass + ClassesUpdated, as in AIPluginManager) is drawn in
// its own color; the canvas used to keep the fallback red until the next image load.
TEST_F(MainWindowGuidelineTest, ClassCreatedByPluginIsDrawnInItsColor)
{
  ReloadWithLabel("6 0.1 0.1 0.9 0.1 0.9 0.9 0.1 0.9\n");
  EXPECT_GT(DominantPixels(Channel::kRed), 0);  // id 6 has no class yet: fallback red

  // The plugin manager adds classes through its pointer to the window's project config.
  auto& config = const_cast<ProjectConfig&>(window_->Config());
  config.AddClass("hand", QColor("#0000ff"));
  ASSERT_EQ(config.GetClasses().last().id, 6);
  auto* manager = window_->findChild<AIPluginManager*>();
  ASSERT_NE(manager, nullptr);
  emit manager->ClassesUpdated();

  EXPECT_EQ(window_->BuildClassColorTable().value(6), QColor("#0000ff"));
  EXPECT_GT(DominantPixels(Channel::kBlue), 0);
  EXPECT_EQ(DominantPixels(Channel::kRed), 0);
}

// The first column is the list position (ProjectClass::index is not renumbered by RemoveClass);
// names and counts follow the class ids of the label file.
TEST_F(MainWindowGuidelineTest, ProjectStatisticsFollowClassIdAfterReorder)
{
  ReloadWithLabel(
      "5 0.1 0.1 0.4 0.1 0.4 0.4\n"
      "2 0.5 0.5 0.9 0.5 0.9 0.9\n"
      "2 0.1 0.5 0.4 0.5 0.4 0.9\n");

  ProjectConfig edited = window_->Config();
  edited.AddClass("hand", Qt::blue);  // id 6
  ASSERT_EQ(edited.GetClasses().last().id, 6);
  edited.MoveClass(6, -1);  // leg, hand, arm
  edited.RemoveClass(5);    // hand, arm with indices 1 and 2
  ASSERT_EQ(edited.GetClasses()[0].id, 6);
  ASSERT_EQ(edited.GetClasses()[1].id, 2);
  ASSERT_EQ(edited.GetClasses()[1].index, 2);
  ASSERT_TRUE(window_->ApplyProjectConfigEdits(edited));

  const QString text = ProjectStatisticsText();
  // Rows: position, name, color, polygons, images
  EXPECT_TRUE(text.contains(QRegularExpression("\\b1\\s+hand\\s+0\\s+0\\b")))
      << text.toStdString();
  EXPECT_TRUE(text.contains(QRegularExpression("\\b2\\s+arm\\s+2\\s+1\\b")))
      << text.toStdString();
}

// Removing a class rewrites the label files and reloads the open image, so the canvas
// and later auto-saves use the new class ids.
TEST_F(MainWindowGuidelineTest, ClassRemapRewritesLabelFilesAndOpenImage)
{
  ReloadWithLabel(
      "5 0.1 0.1 0.4 0.1 0.4 0.4\n"
      "2 0.5 0.5 0.9 0.5 0.9 0.9\n");
  const QString other = dir_a_ + "/labels/other.txt";
  ASSERT_TRUE(WriteAll(other, "5 0.1 0.1 0.4 0.1 0.4 0.4\n"));

  const classids::RewriteResult result = window_->ApplyClassRemap({{5, 2}});
  EXPECT_TRUE(result.errors.isEmpty());
  EXPECT_EQ(result.files_changed, 2);
  EXPECT_EQ(result.polygons_reassigned, 2);
  EXPECT_EQ(ReadAll(other), "2 0.1 0.1 0.4 0.1 0.4 0.4\n");
  EXPECT_FALSE(ReadAll(label_a_).startsWith("5 ")) << ReadAll(label_a_).toStdString();

  ASSERT_NE(Canvas()->GetAnnotationSet(), nullptr);
  const auto& segments = Canvas()->GetAnnotationSet()->GetSegments();
  ASSERT_EQ(segments.size(), 2u);
  for (const auto& seg : segments)
    EXPECT_EQ(seg.class_id, 2);
}

TEST_F(MainWindowGuidelineTest, ClassRemapDeletesPolygonsOfOpenImage)
{
  ReloadWithLabel(
      "5 0.1 0.1 0.4 0.1 0.4 0.4\n"
      "2 0.5 0.5 0.9 0.5 0.9 0.9\n");
  const classids::RewriteResult result = window_->ApplyClassRemap({{5, classids::kDeletePolygons}});
  EXPECT_TRUE(result.errors.isEmpty());
  EXPECT_EQ(result.polygons_deleted, 1);
  EXPECT_EQ(Canvas()->GetAnnotationCount(), 1);
  EXPECT_TRUE(ReadAll(label_a_).startsWith("2 ")) << ReadAll(label_a_).toStdString();
}

// Cancelling the removal (or the settings dialog) gives an empty mapping: nothing is written.
TEST_F(MainWindowGuidelineTest, EmptyClassRemapChangesNothing)
{
  ReloadWithLabel("5 0.1 0.1 0.4 0.1 0.4 0.4\n");
  const QByteArray before = ReadAll(label_a_);
  const classids::RewriteResult result = window_->ApplyClassRemap({});
  EXPECT_EQ(result.files_changed, 0);
  EXPECT_EQ(ReadAll(label_a_), before);
  EXPECT_EQ(Canvas()->GetAnnotationCount(), 1);
}

// An accepted settings dialog saves the project file first; the label files of removed
// classes are rewritten only after that save succeeded.
TEST_F(MainWindowGuidelineTest, SettingsEditsRemapLabelsAfterProjectSave)
{
  ReloadWithLabel("5 0.1 0.1 0.4 0.1 0.4 0.4\n");
  ProjectConfig edited = window_->Config();
  edited.RemoveClass(5);
  bool saved = false;
  DriveDialogs([&]() { saved = window_->ApplySettingsDialogEdits(edited, {{5, 2}}); });
  EXPECT_TRUE(saved);
  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_TRUE(ReadAll(label_a_).startsWith("2 ")) << ReadAll(label_a_).toStdString();
  EXPECT_FALSE(ReadAll(file_a_).contains("\"leg\""));
}

TEST_F(MainWindowGuidelineTest, SettingsEditsKeepLabelsWhenProjectSaveFails)
{
  ReloadWithLabel("5 0.1 0.1 0.4 0.1 0.4 0.4\n");
  const QByteArray project_before = ReadAll(file_a_);
  ProjectConfig edited = window_->Config();
  edited.RemoveClass(5);

  // A read-only project folder and file: the project file cannot be written, the labels
  // folder below stays writable.
  const QFileDevice::Permissions dir_permissions = QFile::permissions(dir_a_);
  const QFileDevice::Permissions file_permissions = QFile::permissions(file_a_);
  QFile::setPermissions(file_a_, QFileDevice::ReadOwner);
  QFile::setPermissions(dir_a_, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
  const bool permissions_enforced = !QDir().mkdir(dir_a_ + "/probe");
  bool saved = true;
  if (permissions_enforced)
    DriveDialogs([&]() { saved = window_->ApplySettingsDialogEdits(edited, {{5, 2}}); });
  QFile::setPermissions(dir_a_, dir_permissions);
  QFile::setPermissions(file_a_, file_permissions);
  if (!permissions_enforced)
    GTEST_SKIP() << "directory permissions not enforced";

  EXPECT_FALSE(saved);
  EXPECT_EQ(message_boxes_, QStringList{"Label Files Not Changed"});
  // The open image may be saved again (same polygons), but keeps the removed class id
  EXPECT_TRUE(ReadAll(label_a_).startsWith("5 ")) << ReadAll(label_a_).toStdString();
  EXPECT_EQ(Canvas()->GetAnnotationSet()->GetSegments().front().class_id, 5);
  EXPECT_EQ(ReadAll(file_a_), project_before);
}

// Class ids left by a class removed in an older version are named in the status bar and in
// the statistics instead of being drawn in red without explanation.
TEST_F(MainWindowGuidelineTest, UnknownClassIdsAreShown)
{
  ReloadWithLabel(
      "7 0.1 0.1 0.4 0.1 0.4 0.4\n"
      "5 0.5 0.5 0.9 0.5 0.9 0.9\n");
  bool found = false;
  for (QLabel* label : window_->statusBar()->findChildren<QLabel*>())
  {
    if (label->text().contains("2 polygons (1 x unknown class 7)"))
      found = true;
  }
  EXPECT_TRUE(found);

  const QString text = ProjectStatisticsText();
  EXPECT_TRUE(text.contains(QRegularExpression("unknown class 7\\s+-\\s+1\\s+1\\b")))
      << text.toStdString();
  EXPECT_TRUE(text.contains("Polygons with a class id that no class has: 1 x unknown class 7"))
      << text.toStdString();
}

// NextClass and PreviousClass select a valid class when the current id has no class any more
// (its position is -1): Next the first class, Previous the last one.
TEST_F(MainWindowGuidelineTest, NextAndPreviousClassRecoverFromMissingCurrentClass)
{
  auto& config = const_cast<ProjectConfig&>(window_->Config());
  config.AddClass("hand", Qt::blue);  // leg (5), arm (2), hand (6)
  config.RemoveClass(5);              // arm, hand; the current class id 5 is gone
  ASSERT_EQ(window_->CurrentClassId(), 5);
  window_->NextClass();
  EXPECT_EQ(window_->CurrentClassId(), 2);  // position (-1 + 1) % 2: the first class
  EXPECT_EQ(ClassStatusLabel()->text(), "Class: arm [1/2]");

  config.AddClass("head", Qt::yellow);  // arm, hand, head
  config.RemoveClass(2);                // hand, head; the current class id 2 is gone
  window_->PreviousClass();
  EXPECT_EQ(window_->CurrentClassId(), 7);  // the last class, not position (-1 - 1 + 2) % 2
  EXPECT_EQ(ClassStatusLabel()->text(), "Class: head [2/2]");
}

// Shows the window, activates it and focuses the canvas: the class cycling actions are canvas
// shortcuts, live only in the active window with the canvas focused.
namespace
{
void FocusCanvas(MainWindow* window, PolygonCanvas* canvas)
{
  window->show();
  window->activateWindow();
  ASSERT_TRUE(QTest::qWaitForWindowActive(window));
  canvas->setFocus();
  ASSERT_EQ(QApplication::focusWidget(), canvas);
}
}  // namespace

TEST_F(MainWindowGuidelineTest, DefaultTabCyclesClassesOnCanvas)
{
  FocusCanvas(window_.get(), Canvas());
  QTest::keyClick(Canvas(), Qt::Key_Tab);
  EXPECT_EQ(window_->CurrentClassId(), 2);
  EXPECT_EQ(QApplication::focusWidget(), Canvas());
  QTest::keyClick(Canvas(), Qt::Key_Backtab, Qt::ShiftModifier);
  EXPECT_EQ(window_->CurrentClassId(), 5);
}

// Outside the canvas Tab keeps moving the focus (fields, the image list dock).
TEST_F(MainWindowGuidelineTest, TabOutsideCanvasMovesFocus)
{
  auto* first = new QLineEdit(window_.get());
  auto* second = new QLineEdit(window_.get());
  window_->statusBar()->addWidget(first);
  window_->statusBar()->addWidget(second);
  QWidget::setTabOrder(first, second);
  FocusCanvas(window_.get(), Canvas());
  first->setFocus();
  ASSERT_EQ(QApplication::focusWidget(), first);

  QTest::keyClick(first, Qt::Key_Tab);
  EXPECT_EQ(window_->CurrentClassId(), 5);
  EXPECT_EQ(QApplication::focusWidget(), second);
}

// A key changed in Customize Shortcuts cycles the classes, and Tab no longer does.
TEST_F(MainWindowGuidelineTest, CustomizedClassKeyCyclesClasses)
{
  QTimer driver;
  driver.setInterval(10);
  bool changed = false;
  QObject::connect(&driver, &QTimer::timeout,
                   [&]()
                   {
                     auto* dialog =
                         qobject_cast<SettingsDialog*>(QApplication::activeModalWidget());
                     if (dialog == nullptr)
                       return;
                     QMap<QString, QString> shortcuts = ShortcutsSettingsTab::DefaultShortcuts();
                     shortcuts["Next Class"] = "Ctrl+Alt+K";
                     emit dialog->ShortcutsChanged(shortcuts);
                     changed = true;
                     dialog->reject();
                   });
  driver.start();
  window_->EditShortcuts();
  driver.stop();
  ASSERT_TRUE(changed);

  FocusCanvas(window_.get(), Canvas());
  QTest::keyClick(Canvas(), Qt::Key_Tab);
  EXPECT_EQ(window_->CurrentClassId(), 5);
  // Unbound Tab moves the focus on (to the image list filter); back to the canvas.
  FocusCanvas(window_.get(), Canvas());
  QTest::keyClick(Canvas(), Qt::Key_K, Qt::ControlModifier | Qt::AltModifier);
  EXPECT_EQ(window_->CurrentClassId(), 2);
}

// A key stored by an older version under "Shortcuts/Next Class" applies on startup.
TEST_F(MainWindowGuidelineTest, StoredClassKeyCyclesClasses)
{
  window_.reset();
  QSettings("PolySeg", "PolySeg").setValue("Shortcuts/Previous Class", "Ctrl+Alt+J");
  window_ = std::make_unique<MainWindow>();
  ASSERT_EQ(window_->CurrentClassId(), 5);

  FocusCanvas(window_.get(), Canvas());
  QTest::keyClick(Canvas(), Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
  EXPECT_EQ(window_->CurrentClassId(), 2);
  QTest::keyClick(Canvas(), Qt::Key_Tab);  // Next Class keeps its default
  EXPECT_EQ(window_->CurrentClassId(), 5);
}

TEST_F(MainWindowGuidelineTest, StatusBarTooltipShowsGuideline)
{
  EXPECT_TRUE(window_->ClassGuidelineTooltip().contains("Lower limb"));
  EXPECT_TRUE(window_->ClassGuidelineTooltip().contains("<img"));

  window_->resize(900, 700);
  window_->show();
  QLabel* label = ClassStatusLabel();
  ASSERT_NE(label, nullptr);
  const QPoint pos = label->rect().center();
  QHelpEvent event(QEvent::ToolTip, pos, label->mapToGlobal(pos));
  QApplication::sendEvent(label, &event);
  EXPECT_TRUE(QToolTip::text().contains("Lower limb")) << QToolTip::text().toStdString();
  QToolTip::hideText();
}

TEST_F(MainWindowGuidelineTest, ActionTogglesWindowWithoutTakingFocus)
{
  QAction* action = GuidelineAction();
  ASSERT_NE(action, nullptr);
  EXPECT_EQ(action->shortcut(), QKeySequence("F2"));
  EXPECT_EQ(window_->GuidelineWindow(), nullptr);

  window_->show();
  window_->activateWindow();
  auto* canvas = window_->findChild<PolygonCanvas*>();
  ASSERT_NE(canvas, nullptr);
  canvas->setFocus();
  QApplication::processEvents();

  action->trigger();
  QApplication::processEvents();
  const ClassGuidelineWindow* guideline = window_->GuidelineWindow();
  ASSERT_NE(guideline, nullptr);
  EXPECT_TRUE(guideline->isVisible());
  // The window is shown without activation and takes no focus, so the canvas
  // keeps the keyboard focus of the main window. (The offscreen platform
  // activates every shown window, so QApplication::focusWidget() is not
  // checked here.)
  EXPECT_TRUE(guideline->testAttribute(Qt::WA_ShowWithoutActivating));
  EXPECT_EQ(guideline->focusPolicy(), Qt::NoFocus);
  EXPECT_EQ(window_->focusWidget(), canvas);
  EXPECT_TRUE(guideline->Html().contains("Lower limb"));

  // A click into it does not take the activation from the main window, even when the
  // window manager activates it: F2, Enter and 1-9 keep working.
  EXPECT_TRUE(guideline->windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus));
  window_->activateWindow();
  auto* tool = const_cast<ClassGuidelineWindow*>(guideline);
  QTest::mouseClick(tool->findChild<QTextBrowser*>()->viewport(), Qt::LeftButton);
  EXPECT_TRUE(QTest::qWaitFor([&]() { return window_->isActiveWindow(); }, 2000));
  QEvent activate(QEvent::WindowActivate);
  QApplication::sendEvent(tool, &activate);
  EXPECT_TRUE(QTest::qWaitFor([&]() { return window_->isActiveWindow(); }, 2000));
  EXPECT_EQ(QApplication::focusWidget(), canvas);

  // The open window follows the current class.
  window_->SelectClassByNumber(2);
  EXPECT_TRUE(guideline->Html().contains("<b>arm</b>"));

  action->trigger();
  EXPECT_FALSE(guideline->isVisible());
}

TEST_F(MainWindowGuidelineTest, ActionTooltipNamesTheKeyInUse)
{
  EXPECT_TRUE(GuidelineAction()->toolTip().startsWith("Class Guideline (F2) - Show"))
      << GuidelineAction()->toolTip().toStdString();

  QSettings settings("PolySeg", "PolySeg");
  for (const auto& [key, tip] : {std::pair<QString, QString>{"F9", "Class Guideline (F9) - Show"},
                                 {"", "Class Guideline - Show"},
                                 {"Ctrl+(", "Class Guideline (Ctrl+() - Show"}})
  {
    settings.setValue("Shortcuts/Class Guideline", key);
    settings.sync();
    const MainWindow window;
    const auto* action = window.findChild<QAction*>("actionShowClassGuideline");
    ASSERT_NE(action, nullptr);
    EXPECT_TRUE(action->toolTip().startsWith(tip)) << action->toolTip().toStdString();
  }
  settings.remove("Shortcuts");
}

TEST_F(MainWindowGuidelineTest, DefaultShortcutsContainClassGuideline)
{
  ShortcutsSettingsTab tab;
  tab.LoadShortcuts();
  EXPECT_EQ(tab.GetShortcuts().value("Class Guideline"), "F2");
}

// Edit Shortcuts opens the full settings dialog; its project edits used to be
// dropped (and guideline images copied in it orphaned).
TEST_F(MainWindowGuidelineTest, EditShortcutsDialogAppliesProjectEdits)
{
  bool edited = false;
  QTimer driver;
  driver.setInterval(10);
  QObject::connect(&driver, &QTimer::timeout,
                   [&]()
                   {
                     auto* dialog =
                         qobject_cast<SettingsDialog*>(QApplication::activeModalWidget());
                     if (dialog == nullptr)
                       return;
                     auto* tab = dialog->findChild<ProjectSettingsTab*>();
                     auto* save = dialog->findChild<QPushButton*>("save_button_");
                     if (tab == nullptr || save == nullptr)
                     {
                       dialog->reject();
                       return;
                     }
                     tab->SelectClassRow(1);
                     tab->SetGuidelineDescription("Whole arm");
                     edited = true;
                     save->click();
                   });
  driver.start();
  window_->EditShortcuts();
  driver.stop();

  ASSERT_TRUE(edited);
  ASSERT_EQ(window_->Config().GetClasses().size(), 2);
  EXPECT_EQ(window_->Config().GetClasses()[1].description, "Whole arm");
  EXPECT_TRUE(ReadAll(file_a_).contains("Whole arm"));
}

// Edits from Project Settings and from Edit Shortcuts go through the same
// path: a deleted current class must not stay selected on the canvas.
TEST_F(MainWindowGuidelineTest, DeletingCurrentClassInSettingsSelectsFirstClass)
{
  ASSERT_EQ(window_->CurrentClassId(), 5);
  ProjectConfig edited = window_->Config();
  edited.RemoveClass(5);

  EXPECT_TRUE(window_->ApplyProjectConfigEdits(edited));

  ASSERT_EQ(window_->Config().GetClasses().size(), 1);
  EXPECT_EQ(window_->CurrentClassId(), 2);
  EXPECT_FALSE(ReadAll(file_a_).contains("\"leg\""));
}

TEST_F(MainWindowGuidelineTest, KeptCurrentClassStaysSelectedAfterSettingsEdit)
{
  ProjectConfig edited = window_->Config();
  edited.GetClass(5)->description = "Changed";

  EXPECT_TRUE(window_->ApplyProjectConfigEdits(edited));

  EXPECT_EQ(window_->CurrentClassId(), 5);
  EXPECT_TRUE(ReadAll(file_a_).contains("Changed"));
}

TEST_F(MainWindowGuidelineTest, NewProjectKeepsDescriptionsButNotExampleImages)
{
  RunNewProject("ProjectB", root_.path(), DialogAction::kCreate);
  EXPECT_EQ(message_boxes_, QStringList{"Success"});

  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  const auto& classes = others.first()->Config().GetClasses();
  ASSERT_EQ(classes.size(), 2);
  EXPECT_EQ(classes[0].description, "Lower limb");
  EXPECT_TRUE(classes[0].example_images.isEmpty());
  EXPECT_FALSE(ReadAll(root_.path() + "/ProjectB/ProjectB.polyseg").contains("example_images"));
  // This window's project keeps its images.
  EXPECT_EQ(window_->Config().GetClasses()[0].example_images.size(), 1);
}
namespace
{

// Accepts every modal dialog (message boxes too, recording their
// titles) while `run` executes. Used for dialogs DriveDialogs does not know,
// such as Project Settings.
QStringList AcceptAllDialogs(const std::function<void()>& run)
{
  QStringList titles;
  QTimer driver;
  driver.setInterval(10);
  QObject::connect(&driver, &QTimer::timeout,
                   [&titles]()
                   {
                     auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                     if (dialog == nullptr)
                       return;
                     titles << dialog->windowTitle();
                     dialog->accept();
                   });
  driver.start();
  run();
  driver.stop();
  return titles;
}

}  // namespace

// Regression: an unreadable last project used to leave the window
// with its paths and a default config, so Save Project or accepting the
// settings replaced the user's project file with defaults.
// Every way of opening a project goes through LoadProjectFile(), which applies
// the project's edge assist parameters before the first image is shown.
TEST_F(MainWindowProjectStateTest, LoadedProjectAppliesItsEdgeAssistParameters)
{
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(file_a_));
  EdgeAssistSettings project_settings;
  project_settings.snap_radius = 6.5;
  project_settings.smoothing_sigma = 1.5;
  config.SetEdgeAssistSettings(project_settings.ProjectJson());
  ASSERT_TRUE(config.SaveToFile(file_a_));

  // Startup loads the last project (file_a_) through LoadProjectFile().
  window_.reset();
  window_ = std::make_unique<MainWindow>();
  ASSERT_EQ(window_->ProjectDirectory(), dir_a_);
  auto* canvas = window_->findChild<PolygonCanvas*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_DOUBLE_EQ(canvas->GetEdgeAssist().Settings().snap_radius, 6.5);
  EXPECT_DOUBLE_EQ(canvas->GetEdgeAssist().Settings().smoothing_sigma, 1.5);
}

// New Project starts with the edge assist parameters of this window's
// project and without its per-project data.
TEST_F(MainWindowProjectStateTest, NewProjectTakesSettingsButNotProjectData)
{
  ProjectConfig config;
  ASSERT_TRUE(config.LoadFromFile(file_a_));
  EdgeAssistSettings project_settings;
  project_settings.snap_radius = 6.5;
  config.SetEdgeAssistSettings(project_settings.ProjectJson());
  config.SetImageSplit("frame.png", "train");
  ModelVersion model;
  model.name = "v1";
  model.path = dir_a_ + "/models/v1.pth";
  config.AddModelVersion(model);
  PluginConfig plugin = config.GetPluginConfig();
  plugin.settings["model_path"] = dir_a_ + "/models/best.pth";
  plugin.settings["confidence"] = "0.5";
  config.SetPluginConfig(plugin);
  ASSERT_TRUE(config.SaveToFile(file_a_));
  window_.reset();
  window_ = std::make_unique<MainWindow>();
  ASSERT_EQ(window_->ProjectDirectory(), dir_a_);

  RunNewProject("ProjectB", root_.path(), DialogAction::kCreate);

  EXPECT_EQ(message_boxes_, QStringList{"Success"});
  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(root_.path() + "/ProjectB/ProjectB.polyseg"));
  EXPECT_DOUBLE_EQ(
      EdgeAssistSettings::ForProject(loaded.GetEdgeAssistSettings(), EdgeAssistSettings())
          .snap_radius,
      6.5);
  EXPECT_TRUE(loaded.GetImageSplits().isEmpty());
  EXPECT_TRUE(loaded.GetModelVersions().isEmpty());
  EXPECT_NE(loaded.GetSplitConfig().hash_salt, window_->Config().GetSplitConfig().hash_salt);
  // The window passes its project directory: a model of project A is not taken over.
  EXPECT_FALSE(loaded.GetPluginConfig().settings.contains("model_path"));
  EXPECT_EQ(loaded.GetPluginConfig().settings.value("confidence"), "0.5");
}

// A current project without an edge assist block (older project file)
// gives the new project the user's edge assist parameters.
TEST_F(MainWindowProjectStateTest, NewProjectFromLegacyProjectTakesUserEdgeAssistParameters)
{
  ASSERT_FALSE(window_->Config().HasEdgeAssistSettings());
  EdgeAssistSettings user_settings = EdgeAssistSettings::Load();
  user_settings.snap_radius = 7.5;
  ASSERT_NE(EdgeAssistSettings().snap_radius, 7.5);
  user_settings.Save();

  RunNewProject("ProjectB", root_.path(), DialogAction::kCreate);

  EXPECT_EQ(message_boxes_, QStringList{"Success"});
  ProjectConfig loaded;
  ASSERT_TRUE(loaded.LoadFromFile(root_.path() + "/ProjectB/ProjectB.polyseg"));
  ASSERT_TRUE(loaded.HasEdgeAssistSettings());
  EXPECT_DOUBLE_EQ(
      EdgeAssistSettings::ForProject(loaded.GetEdgeAssistSettings(), EdgeAssistSettings())
          .snap_radius,
      7.5);
}

TEST_F(MainWindowProjectStateTest, CorruptLastProjectIsNeverOverwritten)
{
  const QString dir_c = root_.path() + "/ProjectC";
  const QString file_c = dir_c + "/ProjectC.polyseg";
  ASSERT_TRUE(QDir().mkpath(dir_c + "/images"));
  ASSERT_TRUE(QDir().mkpath(dir_c + "/labels"));
  QImage image(16, 12, QImage::Format_RGB32);
  image.fill(Qt::gray);
  ASSERT_TRUE(image.save(dir_c + "/images/frame.png"));
  // Truncated JSON, as left behind by an interrupted non-atomic write.
  const QByteArray corrupt =
      "{\n  \"project_name\": \"ProjectC\",\n  \"classes\": [\n    {\"id\": 0, ";
  ASSERT_TRUE(WriteAll(file_c, corrupt));
  {
    QSettings settings("PolySeg", "PolySeg");
    settings.setValue("lastProject", file_c);
    settings.sync();
  }

  std::unique_ptr<MainWindow> window;
  QStringList boxes = AcceptAllDialogs([&window]() { window = std::make_unique<MainWindow>(); });
  EXPECT_TRUE(boxes.isEmpty()) << boxes.join(", ").toStdString();
  EXPECT_TRUE(window->ProjectDirectory().isEmpty());
  EXPECT_TRUE(window->ProjectFilePath().isEmpty());
  EXPECT_TRUE(window->ImageList().isEmpty());
  EXPECT_TRUE(window->CurrentImagePath().isEmpty());
  EXPECT_EQ(ReadAll(file_c), corrupt);

  boxes = AcceptAllDialogs([&window]() { window->SaveProject(); });
  EXPECT_EQ(boxes, QStringList{"No Project"});
  EXPECT_EQ(ReadAll(file_c), corrupt);

  AcceptAllDialogs([&window]() { window->ShowProjectSettings(); });
  EXPECT_EQ(ReadAll(file_c), corrupt);

  EXPECT_TRUE(window->AutoSaveCurrentImage());
  EXPECT_EQ(ReadAll(file_c), corrupt);
  EXPECT_TRUE(QDir(dir_c + "/labels").isEmpty());
  EXPECT_EQ(QDir(dir_c).entryList(QDir::Files), QStringList{"ProjectC.polyseg"});

  // The project in the other window is untouched as well.
  EXPECT_EQ(ReadAll(label_a_), label_a_bytes_);
}

// Regression: Open Recent of a project that
// is already open must raise that window, not create a second writer.
TEST_F(MainWindowProjectStateTest, OpenRecentOfOpenProjectActivatesItsWindow)
{
  const State before = StateOf(*window_);
  QAction action;
  QObject::connect(&action, &QAction::triggered, window_.get(), &MainWindow::OpenRecentProject);

  // Same project as window_, through a non-canonical path.
  action.setData(dir_a_ + "/../ProjectA/./ProjectA.polyseg");
  DriveDialogs([&action]() { action.trigger(); });
  EXPECT_TRUE(message_boxes_.isEmpty());
  EXPECT_TRUE(OtherWindows(window_.get()).isEmpty());
  EXPECT_EQ(StateOf(*window_), before);

  // Project B: the first Open Recent creates its window, the second reuses it.
  const projectcreator::NewProject b =
      projectcreator::CreateProject(root_.path(), "ProjectB", ProjectConfig());
  ASSERT_EQ(b.status, projectcreator::Status::kOk) << b.error.toStdString();
  action.setData(b.project_file);
  DriveDialogs([&action]() { action.trigger(); });
  ASSERT_EQ(OtherWindows(window_.get()).size(), 1);
  MainWindow* window_b = OtherWindows(window_.get()).first();
  DriveDialogs([&action]() { action.trigger(); });
  EXPECT_TRUE(message_boxes_.isEmpty());
  const QList<MainWindow*> others = OtherWindows(window_.get());
  ASSERT_EQ(others.size(), 1);
  EXPECT_EQ(others.first(), window_b);
  EXPECT_EQ(StateOf(*window_), before);

  // A closed window is not shown again: the project is read from disk in a new one.
  ASSERT_TRUE(window_b->close());
  DriveDialogs([&action]() { action.trigger(); });
  int visible = 0;
  for (MainWindow* window : OtherWindows(window_.get()))
  {
    if (window->isVisible())
    {
      ++visible;
      EXPECT_NE(window, window_b);
    }
  }
  EXPECT_EQ(visible, 1);
}

// The end of a background batch is reported in the progress window, without a modal box
// and without leaving the current image.
TEST_F(MainWindowProjectStateTest, BatchReportStaysInProgressWindow)
{
  auto* manager = window_->findChild<AIPluginManager*>();
  ASSERT_NE(manager, nullptr);
  const QString image = window_->CurrentImagePath();
  emit manager->BatchProgress(0, 2, image);
  auto* progress = window_->findChild<QProgressDialog*>();
  ASSERT_NE(progress, nullptr);
  EXPECT_TRUE(progress->isVisible());

  BatchDetectSummary summary;
  summary.total = 2;
  emit manager->BatchFinished(summary);
  EXPECT_TRUE(progress->isVisible());
  EXPECT_TRUE(progress->labelText().startsWith("Batch detection complete!"));
  EXPECT_EQ(QApplication::activeModalWidget(), nullptr);
  EXPECT_EQ(window_->CurrentImagePath(), image);

  // Nothing to report (cancelled): the window closes
  emit manager->BatchProgress(0, 2, image);
  summary.cancelled = true;
  emit manager->BatchFinished(summary);
  EXPECT_FALSE(progress->isVisible());
}

// The window is not deleted on close: no plugin may keep running behind it.
TEST_F(MainWindowProjectStateTest, ClosingWindowStopsPluginsAndHidesProgress)
{
  auto* manager = window_->findChild<AIPluginManager*>();
  ASSERT_NE(manager, nullptr);
  auto serve = std::make_unique<FakeServeSession>();
  FakeServeSession* serve_session = serve.get();
  manager->SetServeSession(std::move(serve));
  emit manager->BatchProgress(0, 1, window_->CurrentImagePath());
  auto* progress = window_->findChild<QProgressDialog*>();
  ASSERT_NE(progress, nullptr);

  QCloseEvent close;
  QApplication::sendEvent(window_.get(), &close);

  EXPECT_EQ(serve_session->stop_count, 1);
  EXPECT_FALSE(progress->isVisible());
}

// Plugin settings without serve mode stop a loaded serve plugin.
TEST_F(MainWindowProjectStateTest, LeavingServeModeInSettingsStopsServePlugin)
{
  auto* manager = window_->findChild<AIPluginManager*>();
  ASSERT_NE(manager, nullptr);
  auto serve = std::make_unique<FakeServeSession>();
  FakeServeSession* serve_session = serve.get();
  manager->SetServeSession(std::move(serve));
  ProjectConfig edited = window_->Config();
  PluginConfig plugin = edited.GetPluginConfig();
  plugin.enabled = true;
  plugin.serve_args.clear();
  edited.SetPluginConfig(plugin);

  ASSERT_TRUE(window_->ApplyProjectConfigEdits(edited));

  EXPECT_EQ(serve_session->stop_count, 1);
}

namespace
{

// Enables a trusted plugin (serve mode with `serve`) in the window's project, with fake sessions
// so that nothing is started; returns the manager.
AIPluginManager* UseFakePlugin(MainWindow* window, bool serve, FakeServeSession** serve_session,
                               FakeServeSession** one_shot_session)
{
  const QString dir = window->ProjectDirectory();
  QFile script(dir + "/plugin.py");
  EXPECT_TRUE(script.open(QIODevice::WriteOnly));
  script.close();
  ProjectConfig edited = window->Config();
  PluginConfig plugin = edited.GetPluginConfig();
  plugin.enabled = true;
  plugin.command = "python3";
  plugin.script_path = "plugin.py";
  plugin.detect_args = "{image}";
  plugin.serve_args = serve ? "serve" : "";
  edited.SetPluginConfig(plugin);
  EXPECT_TRUE(window->ApplyProjectConfigEdits(edited));
  QSettings settings("PolySeg", "PolySeg");
  plugintrust::SettingsTrustStore(&settings).Set(
      plugintrust::ProjectKey(dir),
      plugintrust::Fingerprint(window->Config().GetPluginConfig(), dir));

  auto* manager = window->findChild<AIPluginManager*>();
  auto serve_fake = std::make_unique<FakeServeSession>();
  *serve_session = serve_fake.get();
  manager->SetServeSession(std::move(serve_fake));
  auto one_shot_fake = std::make_unique<FakeServeSession>();
  *one_shot_session = one_shot_fake.get();
  manager->SetOneShotSession(std::move(one_shot_fake));
  return manager;
}

// Starts a batch, answering its confirmation with Yes.
void StartBatch(AIPluginManager* manager)
{
  QTimer yes;
  yes.setInterval(10);
  QObject::connect(&yes, &QTimer::timeout,
                   []()
                   {
                     if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                       box->button(QMessageBox::Yes)->click();
                   });
  yes.start();
  manager->RunBatchDetect();
}

}  // namespace

// Esc cancels a polygon on the canvas; it (and closing the progress window) must not
// abort the batch. Only the Cancel button does, and the window does not take the focus.
TEST_F(MainWindowProjectStateTest, OnlyCancelButtonCancelsBatch)
{
  FakeServeSession* serve = nullptr;
  FakeServeSession* one_shot = nullptr;
  AIPluginManager* manager = UseFakePlugin(window_.get(), false, &serve, &one_shot);
  ASSERT_TRUE(QFile::remove(label_a_));  // Approved images are skipped
  StartBatch(manager);
  ASSERT_TRUE(manager->IsBatchRunning());
  auto* progress = window_->findChild<QProgressDialog*>();
  ASSERT_NE(progress, nullptr);
  EXPECT_TRUE(progress->testAttribute(Qt::WA_ShowWithoutActivating));

  QTest::keyClick(progress, Qt::Key_Escape);
  emit progress->canceled();  // What Esc in the active window and closing it emit
  progress->close();
  EXPECT_TRUE(manager->IsBatchRunning());
  EXPECT_EQ(one_shot->stop_count, 0);

  auto* cancel = progress->findChild<QPushButton*>();
  ASSERT_NE(cancel, nullptr);
  cancel->click();
  EXPECT_FALSE(manager->IsBatchRunning());
  EXPECT_EQ(one_shot->stop_count, 1);
}

// Closing the report of an earlier batch while a serve auto-detect runs leaves the auto-detect
// (and its loaded plugin) alone; the status bar indicator cancels it.
TEST_F(MainWindowProjectStateTest, ReportCloseLeavesAutoDetectRunning)
{
  FakeServeSession* serve = nullptr;
  FakeServeSession* one_shot = nullptr;
  AIPluginManager* manager = UseFakePlugin(window_.get(), true, &serve, &one_shot);
  emit manager->BatchProgress(0, 1, window_->CurrentImagePath());
  BatchDetectSummary summary;
  summary.total = 1;
  emit manager->BatchFinished(summary);
  auto* progress = window_->findChild<QProgressDialog*>();
  ASSERT_NE(progress, nullptr);
  auto* indicator_cancel = window_->findChild<QPushButton*>("autoDetectCancelButton");
  ASSERT_NE(indicator_cancel, nullptr);
  EXPECT_TRUE(indicator_cancel->parentWidget()->isHidden());

  manager->RunAutoDetect(window_->CurrentImagePath());
  ASSERT_TRUE(manager->IsAutoDetectRunning());
  EXPECT_FALSE(indicator_cancel->parentWidget()->isHidden());
  EXPECT_EQ(indicator_cancel->focusPolicy(), Qt::NoFocus);
  progress->findChild<QPushButton*>()->click();  // Close
  EXPECT_TRUE(manager->IsAutoDetectRunning());
  EXPECT_EQ(serve->stop_count, 0);

  indicator_cancel->click();
  EXPECT_FALSE(manager->IsBatchRunning());
  EXPECT_EQ(serve->stop_count, 1);
  EXPECT_TRUE(indicator_cancel->parentWidget()->isHidden());
}

namespace
{

// Enables a trusted plugin whose training sleeps; training questions are
// answered with `*answer` and recorded in `questions`. Returns the manager.
AIPluginManager* UseSleepingTrainer(MainWindow* window, const bool* answer, QStringList* questions)
{
  const QString dir = window->ProjectDirectory();
  QFile script(dir + "/train.sh");
  EXPECT_TRUE(script.open(QIODevice::WriteOnly));
  script.write("sleep 30\n");
  script.close();
  ProjectConfig edited = window->Config();
  PluginConfig plugin = edited.GetPluginConfig();
  plugin.enabled = true;
  plugin.command = "sh";
  plugin.script_path = "train.sh";
  plugin.train_args = "{project}";
  edited.SetPluginConfig(plugin);
  EXPECT_TRUE(window->ApplyProjectConfigEdits(edited));
  QSettings settings("PolySeg", "PolySeg");
  plugintrust::SettingsTrustStore(&settings).Set(
      plugintrust::ProjectKey(dir),
      plugintrust::Fingerprint(window->Config().GetPluginConfig(), dir));
  auto* manager = window->findChild<AIPluginManager*>();
  manager->SetQuestionHandler(
      [answer, questions](const AIPluginManager::Question& question)
      {
        *questions << question.title;
        return *answer;
      });
  return manager;
}

}  // namespace

// A running training is shown in the status bar and can be stopped from there or from
// AI Tools > Stop Training, after a question.
TEST_F(MainWindowProjectStateTest, TrainingIndicatorAndStopAction)
{
  SKIP_ON_WINDOWS("runs sleep as the trainer");
  bool answer = true;
  QStringList questions;
  AIPluginManager* manager = UseSleepingTrainer(window_.get(), &answer, &questions);
  auto* stop_action = window_->findChild<QAction*>("actionStopTraining");
  auto* stop_button = window_->findChild<QPushButton*>("trainingStopButton");
  ASSERT_NE(stop_action, nullptr);
  ASSERT_NE(stop_button, nullptr);
  EXPECT_FALSE(stop_action->isEnabled());
  EXPECT_TRUE(stop_button->parentWidget()->isHidden());

  window_->findChild<QAction*>("actionTrainModel")->trigger();
  ASSERT_TRUE(manager->IsTrainingRunning());
  EXPECT_TRUE(stop_action->isEnabled());
  EXPECT_FALSE(stop_button->parentWidget()->isHidden());
  EXPECT_EQ(stop_button->focusPolicy(), Qt::NoFocus);

  answer = false;
  stop_button->click();
  EXPECT_TRUE(manager->IsTrainingRunning());

  answer = true;
  stop_action->trigger();
  EXPECT_FALSE(manager->IsTrainingRunning());
  EXPECT_FALSE(stop_action->isEnabled());
  EXPECT_TRUE(stop_button->parentWidget()->isHidden());
  EXPECT_EQ(questions, (QStringList{"Start Training", "Stop Training", "Stop Training"}));
}

// Closing the window while a training runs asks; keeping the window open keeps the
// training and the plugins.
TEST_F(MainWindowProjectStateTest, ClosingWindowWithTrainingAsks)
{
  SKIP_ON_WINDOWS("runs sleep as the trainer");
  bool answer = true;
  QStringList questions;
  AIPluginManager* manager = UseSleepingTrainer(window_.get(), &answer, &questions);
  auto serve = std::make_unique<FakeServeSession>();
  FakeServeSession* serve_session = serve.get();
  manager->SetServeSession(std::move(serve));
  manager->RunTrainModel();
  ASSERT_TRUE(manager->IsTrainingRunning());

  answer = false;
  QCloseEvent keep;
  QApplication::sendEvent(window_.get(), &keep);
  EXPECT_FALSE(keep.isAccepted());
  EXPECT_TRUE(manager->IsTrainingRunning());
  EXPECT_EQ(serve_session->stop_count, 0);

  answer = true;
  QCloseEvent close;
  QApplication::sendEvent(window_.get(), &close);
  EXPECT_TRUE(close.isAccepted());
  EXPECT_FALSE(manager->IsTrainingRunning());
  EXPECT_EQ(serve_session->stop_count, 1);
  EXPECT_EQ(questions, (QStringList{"Start Training", "Training Running", "Training Running"}));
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
  // POLYSEG_TEST_WINE: a throw-away Wine prefix, whose registry holds no user settings.
  if (!QSettings("PolySeg", "PolySeg").fileName().startsWith(settings_dir.path()) &&
      !qEnvironmentVariableIsSet("POLYSEG_TEST_WINE"))
  {
    std::puts("mainwindow_tests: QSettings cannot be redirected here, tests not run");
    return kSkipped;
  }
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

TEST_F(MainWindowProjectStateTest, ClickToMaskAsksThePluginAndEndsWhenItCannotAnswer)
{
  FakeServeSession* serve = nullptr;
  FakeServeSession* one_shot = nullptr;
  auto* manager = UseFakePlugin(window_.get(), true, &serve, &one_shot);
  auto* action = window_->findChild<QAction*>("actionClickToMask");
  auto* canvas = window_->findChild<PolygonCanvas*>();
  ASSERT_TRUE(manager != nullptr && action != nullptr && canvas != nullptr);
  serve->supports_prompts = true;
  canvas->StartNewPolygon(0, Qt::red);
  const int before = canvas->GetAnnotationCount();

  action->trigger();
  ASSERT_TRUE(canvas->IsClickToMask());
  QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->rect().center());
  ASSERT_EQ(serve->requests.size(), 1);
  EXPECT_EQ(serve->requests[0].image_path, window_->CurrentImagePath());
  const QJsonArray points{0.1, 0.1, 0.8, 0.1, 0.8, 0.8};
  serve->EmitResult({QJsonObject{{"confidence", 0.9}, {"points", points}}});
  QTest::keyClick(canvas, Qt::Key_Return);
  EXPECT_EQ(canvas->GetAnnotationCount(), before + 1);

  QTest::keyClick(canvas, Qt::Key_Escape);
  EXPECT_FALSE(action->isChecked());
  serve->Stop();
  serve->supports_prompts = false;
  action->trigger();
  QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, canvas->rect().center());
  EXPECT_FALSE(action->isChecked());
  EXPECT_FALSE(canvas->IsClickToMask());
  manager->StopPlugins();
}
