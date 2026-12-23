// Class guideline widgets (PS-021): ProjectSettingsTab editing and the
// guideline window. Needs a QApplication; runs with the offscreen platform.

#include <gtest/gtest.h>

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>

#include "classguidelines.h"
#include "classguidelinewindow.h"
#include "projectconfig.h"
#include "projectsettingstab.h"

namespace
{

class ProjectSettingsTabGuidelineTest : public ::testing::Test
{
 protected:
  void SetUp() override
  {
    ASSERT_TRUE(project_.isValid());
    ASSERT_TRUE(sources_.isValid());
    config_.AddClass("leg", QColor(Qt::red));
    config_.AddClass("arm", QColor(Qt::blue));
  }

  // Writes a small PNG outside the project and returns its path. The color
  // depends on the name, so that different names give different files.
  QString MakeImage(const QString& name) const
  {
    QImage image(8, 4, QImage::Format_RGB32);
    image.fill(QColor::fromRgb(qHash(name) & 0xffffff));
    const QString path = sources_.filePath(name);
    EXPECT_TRUE(image.save(path));
    return path;
  }

  QString NameTooltip(ProjectSettingsTab& tab, int row) const
  {
    auto* table = tab.findChild<QTableWidget*>("classes_table_");
    return table && table->item(row, 1) ? table->item(row, 1)->toolTip() : QString();
  }

  QTemporaryDir project_;
  QTemporaryDir sources_;
  ProjectConfig config_;
};

}  // namespace

TEST_F(ProjectSettingsTabGuidelineTest, AddImagesCopiesIntoProjectUpToLimit)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);

  QStringList paths;
  for (int i = 0; i < classguidelines::kMaxExampleImages + 1; ++i)
  {
    paths.append(MakeImage(QString("img%1.png").arg(i)));
  }
  const QStringList errors = tab.AddExampleImages(paths);

  const ProjectClass& leg = config_.GetClasses()[0];
  ASSERT_EQ(leg.example_images.size(), classguidelines::kMaxExampleImages);
  EXPECT_EQ(errors.size(), 1);
  const QString folder = classguidelines::ClassFolder(leg.id);
  EXPECT_EQ(leg.example_images.first(), folder + "/img0.png");
  for (const QString& relative : leg.example_images)
  {
    EXPECT_TRUE(QFileInfo(project_.filePath(relative)).isFile()) << relative.toStdString();
  }
  EXPECT_TRUE(config_.GetClasses()[1].example_images.isEmpty());

  auto* list = tab.findChild<QListWidget*>("guideline_example_list_");
  ASSERT_NE(list, nullptr);
  EXPECT_EQ(list->count(), classguidelines::kMaxExampleImages);
  EXPECT_TRUE(NameTooltip(tab, 0).contains("<img"));
}

TEST_F(ProjectSettingsTabGuidelineTest, AddReportsInvalidFilesAndSkipsDuplicates)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(1);

  // A project image is referenced in place, so adding it twice yields one entry.
  const QString in_project = project_.filePath("frame.png");
  ASSERT_TRUE(QImage(2, 2, QImage::Format_RGB32).save(in_project));
  QFile text(sources_.filePath("notes.txt"));
  ASSERT_TRUE(text.open(QIODevice::WriteOnly));
  text.close();

  const QStringList errors =
      tab.AddExampleImages({in_project, in_project, sources_.filePath("notes.txt")});
  EXPECT_EQ(errors.size(), 1);
  EXPECT_EQ(config_.GetClasses()[1].example_images, QStringList{"frame.png"});
}

TEST_F(ProjectSettingsTabGuidelineTest, RemoveKeepsFileAndDescriptionIsStored)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  ASSERT_TRUE(tab.AddExampleImages({MakeImage("a.png"), MakeImage("b.png")}).isEmpty());

  const QString removed = config_.GetClasses()[0].example_images[0];
  tab.RemoveExampleImage(0);
  tab.RemoveExampleImage(7);  // out of range: ignored
  EXPECT_EQ(config_.GetClasses()[0].example_images.size(), 1);
  EXPECT_TRUE(QFileInfo::exists(project_.filePath(removed)));

  auto* edit = tab.findChild<QPlainTextEdit*>("guideline_description_edit_");
  ASSERT_NE(edit, nullptr);
  edit->setPlainText("Whole limb & foot");
  EXPECT_EQ(config_.GetClasses()[0].description, "Whole limb & foot");
  EXPECT_TRUE(NameTooltip(tab, 0).contains("Whole limb &amp; foot"));

  // Switching classes shows the other class's (empty) guideline.
  tab.SelectClassRow(1);
  EXPECT_TRUE(edit->toPlainText().isEmpty());
  tab.SelectClassRow(0);
  EXPECT_EQ(edit->toPlainText(), "Whole limb & foot");
}

TEST_F(ProjectSettingsTabGuidelineTest, NoProjectDirectoryRefusesImages)
{
  ProjectSettingsTab tab(config_, QString());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  EXPECT_EQ(tab.AddExampleImages({MakeImage("a.png")}).size(), 1);
  EXPECT_TRUE(config_.GetClasses()[0].example_images.isEmpty());
}

TEST_F(ProjectSettingsTabGuidelineTest, GuidelineWindowShowsCurrentClassWithoutFocus)
{
  const int leg_id = config_.GetClasses()[0].id;
  ProjectClass* leg = config_.GetClass(leg_id);
  leg->description = "Lower limb <b>only</b>";
  leg->example_images = {"missing.png", "../outside.png"};

  ClassGuidelineWindow window;
  window.ShowClass(config_, project_.path(), leg_id);
  EXPECT_TRUE(window.isVisible());
  EXPECT_TRUE(window.testAttribute(Qt::WA_ShowWithoutActivating));
  EXPECT_TRUE(window.windowFlags().testFlag(Qt::Tool));
  EXPECT_TRUE(window.Html().contains("Lower limb &lt;b&gt;only&lt;/b&gt;"));
  // Missing and escaping example paths are not rendered.
  EXPECT_FALSE(window.Html().contains("<img"));

  window.ShowClass(config_, project_.path(), config_.GetClasses()[1].id);
  EXPECT_TRUE(window.Html().contains("<b>arm</b>"));
  EXPECT_TRUE(window.Html().contains("No guideline"));

  // No current class (after a finished polygon): the last class stays.
  window.ShowClass(config_, project_.path(), -1);
  EXPECT_TRUE(window.Html().contains("<b>arm</b>"));
  EXPECT_TRUE(window.Html().contains("(last selected class)"));

  ClassGuidelineWindow fresh;
  fresh.ShowClass(config_, project_.path(), 999);
  EXPECT_TRUE(fresh.Html().contains("No class selected"));
  EXPECT_TRUE(ClassGuidelineWindow::GuidelineHtml(config_, project_.path(), 999, 100).isEmpty());
}

TEST_F(ProjectSettingsTabGuidelineTest, GuidelineHtmlIncludesProjectImages)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  ASSERT_TRUE(tab.AddExampleImages({MakeImage("a.png")}).isEmpty());

  const QString html =
      ClassGuidelineWindow::GuidelineHtml(config_, project_.path(), config_.GetClasses()[0].id, 50);
  EXPECT_TRUE(html.contains("<img"));
  EXPECT_TRUE(html.contains("a.png"));
  EXPECT_TRUE(html.contains("width=\"50\""));
}

TEST_F(ProjectSettingsTabGuidelineTest, WithoutExampleImagesKeepsDescriptions)
{
  ProjectClass* leg = config_.GetClass(config_.GetClasses()[0].id);
  leg->description = "limb";
  leg->example_images = {"guidelines/class_0/a.png"};
  config_.GetClass(config_.GetClasses()[1].id)->example_images = {"b.png"};

  const ProjectConfig stripped = classguidelines::WithoutExampleImages(config_);
  ASSERT_EQ(stripped.GetClasses().size(), 2);
  EXPECT_EQ(stripped.GetClasses()[0].description, "limb");
  EXPECT_EQ(stripped.GetClasses()[0].id, config_.GetClasses()[0].id);
  EXPECT_EQ(stripped.GetClasses()[0].index, config_.GetClasses()[0].index);
  EXPECT_TRUE(stripped.GetClasses()[0].example_images.isEmpty());
  EXPECT_TRUE(stripped.GetClasses()[1].example_images.isEmpty());
  // The source is not modified.
  EXPECT_EQ(config_.GetClasses()[0].example_images.size(), 1);
}

TEST_F(ProjectSettingsTabGuidelineTest, GuidelineWindowDecodesImagesAtDisplaySize)
{
  QImage big(1200, 600, QImage::Format_RGB32);
  big.fill(Qt::green);
  const QString path = project_.filePath("big.png");
  ASSERT_TRUE(big.save(path));
  ProjectClass* leg = config_.GetClass(config_.GetClasses()[0].id);
  leg->example_images = {"big.png"};

  ClassGuidelineWindow window;
  window.ShowClass(config_, project_.path(), leg->id);
  auto* browser = window.findChild<QTextBrowser*>();
  ASSERT_NE(browser, nullptr);
  const QUrl url = QUrl::fromLocalFile(QFileInfo(path).canonicalFilePath());
  const QImage shown =
      browser->document()->resource(QTextDocument::ImageResource, url).value<QImage>();
  EXPECT_EQ(shown.size(), QSize(240, 120));

  // Same content: the document is not rebuilt (the registered image stays).
  QImage marker(1, 1, QImage::Format_RGB32);
  browser->document()->addResource(QTextDocument::ImageResource, url, marker);
  window.ShowClass(config_, project_.path(), leg->id);
  EXPECT_EQ(browser->document()->resource(QTextDocument::ImageResource, url).value<QImage>().size(),
            QSize(1, 1));
}

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
