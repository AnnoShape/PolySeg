#ifndef CLASSGUIDELINEWINDOW_H
#define CLASSGUIDELINEWINDOW_H

#include <QWidget>

class ProjectConfig;
class QImage;
class QTextBrowser;

// Small non-modal tool window with the annotation guideline of one class.
// It is shown without taking the keyboard focus, so annotating on the canvas
// continues while it is open.
class ClassGuidelineWindow : public QWidget
{
  Q_OBJECT

 public:
  explicit ClassGuidelineWindow(QWidget* parent = nullptr);

  // Shows the guideline of the class with id `class_id`. When there is no such
  // class (e.g. -1 after a finished polygon) the last shown class stays, with a
  // note. The example images are decoded at display size; nothing is rebuilt
  // when the content did not change.
  void ShowClass(const ProjectConfig& config, const QString& project_dir, int class_id);

  // Rich text guideline of class `class_id`; example image paths are validated
  // against `project_dir` and missing or unsafe ones are left out. Returns an
  // empty string when there is no such class.
  static QString GuidelineHtml(const ProjectConfig& config, const QString& project_dir,
                               int class_id, int image_width);

  // Same guideline for a tooltip: the example images are decoded at tooltip
  // size and embedded as data URLs, so the tooltip never loads a full-size file
  // on the GUI thread.
  static QString TooltipHtml(const ProjectConfig& config, const QString& project_dir,
                             int class_id);

  // Reads `path` scaled down to fit `max_width` x `max_height` (aspect kept;
  // never scaled up). The full-size image is not decoded. Null on failure.
  static QImage ReadScaledImage(const QString& path, int max_width, int max_height);

  // Displayed rich text (tests).
  QString Html() const { return html_; }

 private:
  QTextBrowser* text_;
  QString html_;
  int last_class_id_ = -1;
};

#endif  // CLASSGUIDELINEWINDOW_H
