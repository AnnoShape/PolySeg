#include "classguidelinewindow.h"

#include <QBuffer>
#include <QEvent>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include "classguidelines.h"
#include "projectconfig.h"

namespace
{

constexpr int kLayoutMargin = 4;
constexpr int kMinImageWidth = 120;
constexpr int kMaxImageWidth = 800;
constexpr int kResizeDelayMs = 100;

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
    : QWidget(parent, Qt::Tool | Qt::WindowDoesNotAcceptFocus),
      text_(new QTextBrowser(this)),
      resize_timer_(new QTimer(this))
{
  setWindowTitle("Class Guideline");
  setAttribute(Qt::WA_ShowWithoutActivating);
  setFocusPolicy(Qt::NoFocus);
  text_->setFocusPolicy(Qt::NoFocus);
  text_->setOpenLinks(false);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(kLayoutMargin, kLayoutMargin, kLayoutMargin, kLayoutMargin);
  layout->addWidget(text_);
  // Decoding the images for every step of a drag would be slow.
  resize_timer_->setSingleShot(true);
  resize_timer_->setInterval(kResizeDelayMs);
  connect(resize_timer_, &QTimer::timeout, this, &ClassGuidelineWindow::Render);
  resize(300, 420);
}

bool ClassGuidelineWindow::event(QEvent* event)
{
  if (event->type() == QEvent::WindowActivate && parentWidget() != nullptr)
  {
    // Some window managers activate the window in spite of its flags.
    parentWidget()->window()->activateWindow();
  }
  else if (event->type() == QEvent::DevicePixelRatioChange)
  {
    resize_timer_->start();
  }
  return QWidget::event(event);
}

void ClassGuidelineWindow::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  resize_timer_->start();
}

int ClassGuidelineWindow::ImageWidth() const
{
  // With room for the scroll bar, whether it is shown or not: its appearance must not
  // change the width again. The frame and the document margin are on both sides.
  const int margins =
      kLayoutMargin + text_->frameWidth() + qRound(text_->document()->documentMargin());
  const int width = this->width() - 2 * margins - text_->verticalScrollBar()->sizeHint().width();
  return std::clamp(width, kMinImageWidth, kMaxImageWidth);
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

QImage ClassGuidelineWindow::ReadScaledImage(const QString& path, int max_width, int max_height,
                                             double pixel_ratio)
{
  QImageReader reader(path);
  const QSize size = reader.size();
  double ratio = 1.0;
  if (size.isValid())
  {
    // max_height <= 0: only the width is limited
    const QSize box(max_width, max_height > 0 ? max_height : size.height());
    if (size.width() > box.width() || size.height() > box.height())
    {
      const QSize shown = size.scaled(box, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
      // Not more pixels than the file has
      ratio = std::clamp(pixel_ratio, 1.0,
                         std::max(1.0, static_cast<double>(size.width()) / shown.width()));
      reader.setScaledSize((QSizeF(shown) * ratio).toSize().boundedTo(size));
    }
  }
  QImage image = reader.read();
  image.setDevicePixelRatio(ratio);
  return image;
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
    const QImage image =
        ReadScaledImage(path, classguidelines::kTooltipImageWidth, 0, qGuiApp->devicePixelRatio());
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
  note_.clear();
  if (pc != nullptr)
  {
    last_class_id_ = class_id;
  }
  else if ((pc = FindClass(config, last_class_id_)) != nullptr)
  {
    note_ = "<p><i>(last selected class)</i></p>";
  }

  class_name_ = pc != nullptr ? pc->name : QString();
  description_ = pc != nullptr ? pc->description : QString();
  images_ = pc != nullptr ? classguidelines::ResolveExampleImages(project_dir, pc->example_images)
                          : QStringList();
  has_class_ = pc != nullptr;
  Render();
  if (!isVisible())
    show();
}

void ClassGuidelineWindow::Render()
{
  const int image_width = ImageWidth();
  const QString html =
      has_class_
          ? classguidelines::BuildGuidelineHtml(class_name_, description_, images_, image_width) +
                note_
          : QStringLiteral(
                "<p><i>No class selected. Select a class (1-9, Tab) to see its "
                "guideline.</i></p>");
  const double ratio = devicePixelRatioF();

  // Rebuilding the document (and decoding the images) only when the content
  // changed keeps class switching cheap while the window is open.
  if (html == html_ && ratio == rendered_ratio_)
    return;
  html_ = html;
  rendered_ratio_ = ratio;
  QTextDocument* document = text_->document();
  document->clear();
  for (const QString& path : images_)
  {
    // Decode at display size and register under the URL used in the HTML,
    // so the document never loads the full-size file.
    const QImage image = ReadScaledImage(path, image_width, 0, ratio);
    if (!image.isNull())
      document->addResource(QTextDocument::ImageResource, QUrl::fromLocalFile(path), image);
  }
  document->setHtml(html_);
}
