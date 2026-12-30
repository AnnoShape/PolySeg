// File > Import Labels (PS-019): class mapping dialog, new classes in the project file, label
// files, and the open image showing the imported polygons.
// main() lives in mainwindow_test.cpp (QSettings redirection).

#include <gtest/gtest.h>

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMessageBox>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>

#include <functional>
#include <memory>

#include "datasetimporter.h"
#include "labelimportdialog.h"
#include "mainwindow.h"
#include "polygoncanvas.h"
#include "projectconfig.h"

namespace
{

class MainWindowLabelImportTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(root_.isValid());
    dir_ = root_.path() + "/Imp";
    ASSERT_TRUE(QDir().mkpath(dir_ + "/images"));
    ASSERT_TRUE(QDir().mkpath(dir_ + "/labels"));
    QImage image(20, 10, QImage::Format_RGB32);
    image.fill(Qt::gray);
    ASSERT_TRUE(image.save(dir_ + "/images/a.png"));
    ProjectConfig config;
    config.SetProjectName("Imp");
    config.AddClass("Leg", QColor(10, 20, 30));
    ASSERT_TRUE(config.SaveToFile(ProjectFile()));

    QSettings settings("PolySeg", "PolySeg");
    settings.clear();
    settings.setValue("lastProject", ProjectFile());
    settings.sync();
    window_ = std::make_unique<MainWindow>();
    ASSERT_EQ(window_->ImageList(), QStringList{"a.png"});
    QObject::connect(&timer_, &QTimer::timeout, [this]() { AnswerModal(); });
    timer_.start(1);

    dataset_.classes = {{1, "leg", 1}, {2, "foot", 1}, {3, "unused", 0}};
    dataset_.images = {
        {"a.png",
         {{1, {{0.1, 0.2}, {0.5, 0.2}, {0.5, 0.6}}}, {2, {{0.2, 0.2}, {0.4, 0.2}, {0.4, 0.4}}}},
         2}};
  }

  QString ProjectFile() const { return dir_ + "/Imp.polyseg"; }

  void AnswerModal()
  {
    QWidget* modal = QApplication::activeModalWidget();
    if (auto* dialog = qobject_cast<LabelImportDialog*>(modal))
    {
      ++dialogs_;
      if (on_dialog_)
        on_dialog_(dialog);
      dialog->done(accept_ ? QDialog::Accepted : QDialog::Rejected);
    }
    else if (auto* box = qobject_cast<QMessageBox*>(modal))
    {
      boxes_ << box->text();
      box->done(QMessageBox::Ok);
    }
  }

  QByteArray Label() const
  {
    QFile file(dir_ + "/labels/a.txt");
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("(missing)");
  }

  QStringList SavedClasses() const
  {
    ProjectConfig config;
    EXPECT_TRUE(config.LoadFromFile(ProjectFile()));
    QStringList names;
    for (const ProjectClass& cls : config.GetClasses())
      names << cls.name;
    return names;
  }

  QTemporaryDir root_;
  QString dir_;
  ImportedDataset dataset_;
  std::unique_ptr<MainWindow> window_;
  QTimer timer_;
  std::function<void(LabelImportDialog*)> on_dialog_;
  bool accept_ = true;
  int dialogs_ = 0;
  QStringList boxes_;
};

}  // namespace

TEST_F(MainWindowLabelImportTest, MapsByNameCreatesClassesAndShowsPolygons)
{
  window_->ImportLabelDataset(dataset_);

  EXPECT_EQ(dialogs_, 1);
  EXPECT_EQ(SavedClasses(), QStringList({"Leg", "foot"}));  // "unused" is not added
  EXPECT_EQ(Label(), QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"
                                "1 0.200000 0.200000 0.400000 0.200000 0.400000 0.400000\n"));
  ASSERT_EQ(boxes_.size(), 1);
  EXPECT_TRUE(boxes_.first().contains("Imported 2 polygons into 1 images."));
  auto* canvas = window_->findChild<PolygonCanvas*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_TRUE(canvas->HasAnnotations());
}

TEST_F(MainWindowLabelImportTest, SkippedClassAndCancel)
{
  accept_ = false;
  window_->ImportLabelDataset(dataset_);
  EXPECT_EQ(Label(), "(missing)");
  EXPECT_EQ(SavedClasses(), QStringList{"Leg"});
  EXPECT_TRUE(boxes_.isEmpty());

  accept_ = true;
  on_dialog_ = [](LabelImportDialog* dialog)
  {
    auto* table = dialog->findChild<QTableWidget*>("class_table");
    ASSERT_NE(table, nullptr);
    auto* target = qobject_cast<QComboBox*>(table->cellWidget(1, 2));
    ASSERT_NE(target, nullptr);
    target->setCurrentIndex(target->findData(LabelImportDialog::kSkipClass));
  };
  window_->ImportLabelDataset(dataset_);
  EXPECT_EQ(SavedClasses(), QStringList{"Leg"});
  EXPECT_EQ(Label(), QByteArray("0 0.100000 0.200000 0.500000 0.200000 0.500000 0.600000\n"));
}

// Without a saved class list the label files would refer to classes nobody knows.
TEST_F(MainWindowLabelImportTest, NothingIsImportedWhenClassesCannotBeSaved)
{
  ASSERT_TRUE(QFile::remove(ProjectFile()));
  ASSERT_TRUE(QDir().mkpath(ProjectFile()));  // a directory cannot be replaced by the file
  window_->ImportLabelDataset(dataset_);

  EXPECT_EQ(Label(), "(missing)");
  ASSERT_FALSE(boxes_.isEmpty());
  EXPECT_TRUE(boxes_.last().contains("no labels were imported")) << boxes_.last().toStdString();
}

TEST_F(MainWindowLabelImportTest, DatasetErrorIsShown)
{
  dataset_.error = "The file is not valid JSON";
  window_->ImportLabelDataset(dataset_);
  EXPECT_EQ(dialogs_, 0);
  EXPECT_EQ(boxes_, QStringList{"The file is not valid JSON"});
}
