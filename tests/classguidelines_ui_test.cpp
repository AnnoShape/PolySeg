// Class guideline widgets: ProjectSettingsTab editing and the
// guideline window. Needs a QApplication; runs with the offscreen platform.

#include <gtest/gtest.h>

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QHelpEvent>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTextDocument>
#include <QToolTip>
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

  static QString NameTooltip(const ProjectSettingsTab& tab, int row)
  {
    return tab.ClassTooltip(row);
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
  // As wide as the window allows, without a horizontal scroll bar
  EXPECT_GE(shown.width(), 240);
  EXPECT_LT(shown.width(), window.width());
  EXPECT_EQ(shown.height(), shown.width() / 2);

  // Same content: the document is not rebuilt (the registered image stays).
  QImage marker(1, 1, QImage::Format_RGB32);
  browser->document()->addResource(QTextDocument::ImageResource, url, marker);
  window.ShowClass(config_, project_.path(), leg->id);
  EXPECT_EQ(browser->document()->resource(QTextDocument::ImageResource, url).value<QImage>().size(),
            QSize(1, 1));
}

TEST_F(ProjectSettingsTabGuidelineTest, GuidelineWindowImagesFollowItsWidth)
{
  QImage big(1200, 600, QImage::Format_RGB32);
  big.fill(Qt::green);
  ASSERT_TRUE(big.save(project_.filePath("big.png")));
  ProjectClass* leg = config_.GetClass(config_.GetClasses()[0].id);
  leg->example_images = {"big.png"};
  ClassGuidelineWindow window;
  window.ShowClass(config_, project_.path(), leg->id);
  auto* browser = window.findChild<QTextBrowser*>();
  ASSERT_NE(browser, nullptr);
  const QUrl url = QUrl::fromLocalFile(QFileInfo(project_.filePath("big.png")).canonicalFilePath());
  const auto width = [&]()
  {
    return browser->document()->resource(QTextDocument::ImageResource, url).value<QImage>().width();
  };
  const int before = width();

  window.resize(window.width() + 200, window.height());
  EXPECT_TRUE(QTest::qWaitFor([&]() { return width() == before + 200; }, 2000)) << width();
  EXPECT_TRUE(window.Html().contains(QString("width=\"%1\"").arg(before + 200)));
  EXPECT_EQ(browser->horizontalScrollBar()->maximum(), 0);
}

TEST_F(ProjectSettingsTabGuidelineTest, AddButtonTellsWhyItIsDisabled)
{
  const auto button = [](const ProjectSettingsTab& tab)
  { return tab.findChild<QPushButton*>("guideline_add_button_"); };

  ProjectSettingsTab unsaved(config_, QString());
  unsaved.LoadFromConfig(config_);
  unsaved.SelectClassRow(0);
  EXPECT_FALSE(button(unsaved)->isEnabled());
  EXPECT_TRUE(button(unsaved)->toolTip().contains("Save the project"));

  ProjectConfig empty;
  ProjectSettingsTab no_class(empty, project_.path());
  no_class.LoadFromConfig(empty);
  EXPECT_FALSE(button(no_class)->isEnabled());
  EXPECT_TRUE(button(no_class)->toolTip().contains("Select a class"));

  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  EXPECT_TRUE(button(tab)->isEnabled());
  EXPECT_TRUE(button(tab)->toolTip().isEmpty());
  QStringList paths;
  for (int i = 0; i < classguidelines::kMaxExampleImages; ++i)
    paths.append(MakeImage(QString("img%1.png").arg(i)));
  ASSERT_TRUE(tab.AddExampleImages(paths).isEmpty());
  EXPECT_FALSE(button(tab)->isEnabled());
  EXPECT_TRUE(button(tab)->toolTip().contains("at most"));
  tab.RemoveExampleImage(0);
  EXPECT_TRUE(button(tab)->isEnabled());
  EXPECT_TRUE(button(tab)->toolTip().isEmpty());
}

TEST_F(ProjectSettingsTabGuidelineTest, SamePickTwiceUsesOneSlot)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  const QString image = MakeImage("a.png");
  EXPECT_TRUE(tab.AddExampleImages({image}).isEmpty());
  EXPECT_TRUE(tab.AddExampleImages({image}).isEmpty());
  EXPECT_EQ(config_.GetClasses()[0].example_images.size(), 1);
}

TEST_F(ProjectSettingsTabGuidelineTest, AddKeepsUnsavedEditsOfOtherFields)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  auto* name_edit = tab.findChild<QLineEdit*>("project_name_edit_");
  ASSERT_NE(name_edit, nullptr);
  name_edit->setText("Edited, not saved yet");

  ASSERT_TRUE(tab.AddExampleImages({MakeImage("a.png")}).isEmpty());
  tab.RemoveExampleImage(0);
  EXPECT_EQ(name_edit->text(), "Edited, not saved yet");
}

TEST_F(ProjectSettingsTabGuidelineTest, EntriesAreEscapedInTooltips)
{
  ProjectClass* leg = config_.GetClass(config_.GetClasses()[0].id);
  leg->name = "<img src=x>";
  leg->example_images = {"<img src=\"/etc/x.png\">.png"};
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);

  auto* list = tab.findChild<QListWidget*>("guideline_example_list_");
  ASSERT_NE(list, nullptr);
  ASSERT_EQ(list->count(), 1);
  const QString tip = list->item(0)->toolTip();
  EXPECT_TRUE(tip.contains("&lt;img src=&quot;/etc/x.png&quot;&gt;.png")) << tip.toStdString();
  EXPECT_FALSE(tip.contains("<img"));
  EXPECT_FALSE(NameTooltip(tab, 0).contains("<img"));
  EXPECT_TRUE(NameTooltip(tab, 0).contains("&lt;img src=x&gt;"));
}

TEST_F(ProjectSettingsTabGuidelineTest, MoreThanMaxImagesFromProjectFileDisableAdd)
{
  // A hand-edited project may list more images than the limit: all are kept
  // and shown, adding more is disabled.
  ProjectClass* leg = config_.GetClass(config_.GetClasses()[0].id);
  for (int i = 0; i < classguidelines::kMaxExampleImages + 2; ++i)
    leg->example_images.append(QString("%1.png").arg(i));
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);

  auto* add = tab.findChild<QPushButton*>("guideline_add_button_");
  ASSERT_NE(add, nullptr);
  EXPECT_FALSE(add->isEnabled());
  EXPECT_EQ(tab.findChild<QListWidget*>("guideline_example_list_")->count(),
            classguidelines::kMaxExampleImages + 2);
  EXPECT_EQ(tab.AddExampleImages({MakeImage("x.png")}).size(), 1);
  EXPECT_EQ(leg->example_images.size(), classguidelines::kMaxExampleImages + 2);
}

TEST_F(ProjectSettingsTabGuidelineTest, ClassNameTooltipIsBuiltOnHover)
{
  config_.GetClass(config_.GetClasses()[1].id)->description = "Upper limb";
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.resize(800, 900);
  tab.show();
  auto* table = tab.findChild<QTableWidget*>("classes_table_");
  ASSERT_NE(table, nullptr);
  EXPECT_TRUE(table->item(1, 1)->toolTip().isEmpty());

  const QPoint pos = table->visualItemRect(table->item(1, 1)).center();
  QHelpEvent event(QEvent::ToolTip, pos, table->viewport()->mapToGlobal(pos));
  QApplication::sendEvent(table->viewport(), &event);
  EXPECT_TRUE(QToolTip::text().contains("Upper limb")) << QToolTip::text().toStdString();
  QToolTip::hideText();
}

TEST_F(ProjectSettingsTabGuidelineTest, ReadScaledImageFitsTheBoxWithoutUpscaling)
{
  QImage wide(400, 100, QImage::Format_RGB32);
  wide.fill(Qt::red);
  const QString path = sources_.filePath("wide.png");
  ASSERT_TRUE(wide.save(path));

  EXPECT_EQ(ClassGuidelineWindow::ReadScaledImage(path, 96, 96).size(), QSize(96, 24));
  EXPECT_EQ(ClassGuidelineWindow::ReadScaledImage(path, 200, 0).size(), QSize(200, 50));
  EXPECT_EQ(ClassGuidelineWindow::ReadScaledImage(path, 800, 800).size(), QSize(400, 100));
  EXPECT_TRUE(ClassGuidelineWindow::ReadScaledImage(sources_.filePath("none.png"), 96, 96).isNull());

  // HiDPI: same size on the screen, more pixels, but not more than the file has
  const QImage sharp = ClassGuidelineWindow::ReadScaledImage(path, 96, 96, 2.0);
  EXPECT_EQ(sharp.size(), QSize(192, 48));
  EXPECT_EQ(sharp.deviceIndependentSize(), QSizeF(96, 24));
  const QImage limited = ClassGuidelineWindow::ReadScaledImage(path, 320, 0, 2.0);
  EXPECT_EQ(limited.size(), QSize(400, 100));
  EXPECT_EQ(limited.deviceIndependentSize(), QSizeF(320, 80));
  EXPECT_EQ(ClassGuidelineWindow::ReadScaledImage(path, 800, 800, 2.0).devicePixelRatio(), 1.0);
}

// Tooltips embed thumbnails, so showing one never decodes the full-size file.
TEST_F(ProjectSettingsTabGuidelineTest, TooltipHtmlEmbedsScaledImages)
{
  ProjectSettingsTab tab(config_, project_.path());
  tab.LoadFromConfig(config_);
  tab.SelectClassRow(0);
  QImage big(1000, 500, QImage::Format_RGB32);
  big.fill(Qt::blue);
  const QString source = sources_.filePath("big.png");
  ASSERT_TRUE(big.save(source));
  ASSERT_TRUE(tab.AddExampleImages({source}).isEmpty());

  const QString html =
      ClassGuidelineWindow::TooltipHtml(config_, project_.path(), config_.GetClasses()[0].id);
  EXPECT_FALSE(html.contains("file:"));
  const qsizetype start = html.indexOf("data:image/png;base64,");
  ASSERT_GE(start, 0);
  const qsizetype end = html.indexOf('"', start);
  QTextDocument document;
  const QVariant resource =
      document.resource(QTextDocument::ImageResource, QUrl(html.mid(start, end - start)));
  const QImage image = resource.value<QPixmap>().toImage();
  EXPECT_EQ(image.width(), classguidelines::kTooltipImageWidth);
  EXPECT_TRUE(ClassGuidelineWindow::TooltipHtml(config_, project_.path(), 999).isEmpty());
}

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
