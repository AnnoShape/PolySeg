#include "classguidelinewindow.h"

#include <QImage>
#include <QImageReader>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

#include "classguidelines.h"
#include "projectconfig.h"

namespace
{

constexpr int kWindowImageWidth = 240;

const ProjectClass* FindClass(const ProjectConfig& config, int class_id)
{
  for (const ProjectClass& pc : config.GetClasses())
  {
    if (pc.id == class_id)
      return &pc;
  }
  return nullptr;
}

}  // namespace

ClassGuidelineWindow::ClassGuidelineWindow(QWidget* parent)
    : QWidget(parent, Qt::Tool), text_(new QTextBrowser(this))
{
  setWindowTitle("Class Guideline");
  setAttribute(Qt::WA_ShowWithoutActivating);
  setFocusPolicy(Qt::NoFocus);
  text_->setFocusPolicy(Qt::NoFocus);
  text_->setOpenLinks(false);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(4, 4, 4, 4);
  layout->addWidget(text_);
  resize(300, 420);
}

QString ClassGuidelineWindow::GuidelineHtml(const ProjectConfig& config, const QString& project_dir,
                                            int class_id, int image_width)
{
  const ProjectClass* pc = FindClass(config, class_id);
  if (pc == nullptr)
    return {};
  return classguidelines::BuildGuidelineHtml(
      pc->name, pc->description,
      classguidelines::ResolveExampleImages(project_dir, pc->example_images), image_width);
}

void ClassGuidelineWindow::ShowClass(const ProjectConfig& config, const QString& project_dir,
                                     int class_id)
{
  // After a finished polygon the canvas has no current class: keep showing
  // the guideline of the last selected class.
  const ProjectClass* pc = FindClass(config, class_id);
  QString note;
  if (pc != nullptr)
  {
    last_class_id_ = class_id;
  }
  else if ((pc = FindClass(config, last_class_id_)) != nullptr)
  {
    note = "<p><i>(last selected class)</i></p>";
  }

  QString html;
  QStringList images;
  if (pc == nullptr)
  {
    html = "<p><i>No class selected. Select a class (1-9, Tab) to see its guideline.</i></p>";
  }
  else
  {
    images = classguidelines::ResolveExampleImages(project_dir, pc->example_images);
    html =
        classguidelines::BuildGuidelineHtml(pc->name, pc->description, images, kWindowImageWidth) +
        note;
  }

  // Rebuilding the document (and decoding the images) only when the content
  // changed keeps class switching cheap while the window is open.
  if (html != html_)
  {
    html_ = html;
    QTextDocument* document = text_->document();
    document->clear();
    for (const QString& path : images)
    {
      // Decode at display size and register under the URL used in the HTML,
      // so the document never loads the full-size file.
      QImageReader reader(path);
      const QSize size = reader.size();
      if (size.isValid() && size.width() > kWindowImageWidth)
      {
        reader.setScaledSize(
            QSize(kWindowImageWidth, qMax(1, size.height() * kWindowImageWidth / size.width())));
      }
      const QImage image = reader.read();
      if (!image.isNull())
        document->addResource(QTextDocument::ImageResource, QUrl::fromLocalFile(path), image);
    }
    document->setHtml(html_);
  }
  if (!isVisible())
    show();
}
