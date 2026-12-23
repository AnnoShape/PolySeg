#include "classguidelinewindow.h"

#include <QTextBrowser>
#include <QVBoxLayout>

#include "classguidelines.h"
#include "projectconfig.h"

namespace
{

constexpr int kWindowImageWidth = 240;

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
  for (const ProjectClass& pc : config.GetClasses())
  {
    if (pc.id != class_id)
      continue;
    QStringList images;
    for (const QString& relative : pc.example_images)
    {
      const QString path = classguidelines::ResolveExampleImage(project_dir, relative);
      if (!path.isEmpty())
        images.append(path);
    }
    return classguidelines::BuildGuidelineHtml(pc.name, pc.description, images, image_width);
  }
  return {};
}

void ClassGuidelineWindow::ShowClass(const ProjectConfig& config, const QString& project_dir,
                                     int class_id)
{
  html_ = GuidelineHtml(config, project_dir, class_id, kWindowImageWidth);
  if (html_.isEmpty())
  {
    html_ = "<p><i>No class selected. Select a class (1-9, Tab) to see its guideline.</i></p>";
  }
  text_->setHtml(html_);
  if (!isVisible())
    show();
}
