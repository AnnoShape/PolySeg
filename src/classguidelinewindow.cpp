#include "classguidelinewindow.h"

#include <QBuffer>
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

QImage ClassGuidelineWindow::ReadScaledImage(const QString& path, int max_width, int max_height)
{
  QImageReader reader(path);
  const QSize size = reader.size();
  if (size.isValid())
  {
    // max_height <= 0: only the width is limited
    const QSize box(max_width, max_height > 0 ? max_height : size.height());
    if (size.width() > box.width() || size.height() > box.height())
    {
      reader.setScaledSize(size.scaled(box, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
  }
  return reader.read();
}

QString ClassGuidelineWindow::TooltipHtml(const ProjectConfig& config, const QString& project_dir,
                                          int class_id)
{
  const ProjectClass* pc = FindClass(config, class_id);
  if (pc == nullptr)
    return {};
  const QStringList images = classguidelines::ResolveExampleImages(project_dir, pc->example_images);
  QString html = classguidelines::BuildGuidelineHtml(pc->name, pc->description, images,
                                                     classguidelines::kTooltipImageWidth);
  for (const QString& path : images)
  {
    // Same src encoding as BuildGuidelineHtml
    const QString file_src =
        QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded).toHtmlEscaped();
    QString data_src;
    const QImage image = ReadScaledImage(path, classguidelines::kTooltipImageWidth, 0);
    if (!image.isNull())
    {
      QByteArray png;
      QBuffer buffer(&png);
      buffer.open(QIODevice::WriteOnly);
      image.save(&buffer, "PNG");
      data_src = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
    }
    html.replace("\"" + file_src + "\"", "\"" + data_src + "\"");
  }
  return html;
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
      const QImage image = ReadScaledImage(path, kWindowImageWidth, 0);
      if (!image.isNull())
        document->addResource(QTextDocument::ImageResource, QUrl::fromLocalFile(path), image);
    }
    document->setHtml(html_);
  }
  if (!isVisible())
    show();
}
