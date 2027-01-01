#ifndef CLASSGUIDELINEWINDOW_H
#define CLASSGUIDELINEWINDOW_H

#include <QStringList>
#include <QWidget>

class ProjectConfig;
class QImage;
class QTextBrowser;
class QTimer;

// Small non-modal tool window with the annotation guideline of one class.
// It never takes the keyboard focus, also when it is clicked or scrolled, so
// annotating on the canvas continues while it is open.
class ClassGuidelineWindow : public QWidget
{
  Q_OBJECT

 public:
  explicit ClassGuidelineWindow(QWidget* parent = nullptr);

  // Shows the guideline of the class with id `class_id`. When there is no such
  // class (e.g. -1 after a finished polygon) the last shown class stays, with a
  // note. The example images are as wide as the window and are decoded at
  // display size; nothing is rebuilt when the content did not change.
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

  // Reads `path` scaled down to fit `max_width` x `max_height` device-independent
  // pixels (aspect kept; never scaled up). `max_height` <= 0: no limit. For a screen
  // with `pixel_ratio` > 1 the image has more pixels and its device pixel ratio set,
  // as far as the file has them. The full-size image is not decoded. Null on failure.
  static QImage ReadScaledImage(const QString& path, int max_width, int max_height,
                                double pixel_ratio = 1.0);

  // Displayed rich text (tests).
  QString Html() const { return html_; }

 protected:
  bool event(QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

 private:
  // Width of the example images in the current window.
  int ImageWidth() const;
  // Builds the document when the content, the image width or the screen changed.
  void Render();

  QTextBrowser* text_;
  QTimer* resize_timer_;
  // Shown content; has_class_ is false before a class was selected.
  bool has_class_ = false;
  QString class_name_;
  QString description_;
  QStringList images_;
  QString note_;
  // What the document was built from.
  QString html_;
  double rendered_ratio_ = 0.0;
  int last_class_id_ = -1;
};

#endif  // CLASSGUIDELINEWINDOW_H
