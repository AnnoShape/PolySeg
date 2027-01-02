#ifndef DISPLAYCOLOURS_H
#define DISPLAYCOLOURS_H

#include <QObject>
#include <QString>

#include <memory>
#include <optional>

#include "displaypalette.h"
#include "pixelvalues.h"
#include "thermalpalette.h"

class ColourBar;
class PolygonCanvas;
class ProjectConfig;
class QMenu;

// View > Colours for the image on the canvas: draws data files in the chosen palette and range and
// shows the colour bar. Only the display image of the canvas changes.
class DisplayColours : public QObject
{
  Q_OBJECT

 public:
  // `config` is the one of the open project and is read on every refresh.
  DisplayColours(QMenu* menu, PolygonCanvas* canvas, ColourBar* bar, const ProjectConfig* config,
                 QWidget* window);

  // Another project was opened, or its settings changed.
  void SetProject(const QString& project_file, const QString& directory);
  // The canvas shows another image, from file `path`; empty = none.
  void ShowImage(const QString& path);

  void EditRange();
  void EditPalettes();

 private:
  const PixelValues* Values() const;
  void Refresh();

  PolygonCanvas* canvas_;
  ColourBar* bar_;
  const ProjectConfig* config_;
  QWidget* window_;
  DisplayPaletteMenu* menu_;
  QString project_file_;
  QString project_directory_;
  QString image_path_;
  displaypalette::RangeChoice range_;
  std::optional<thermalpalette::Palette> preview_;  // while the palette editor is open
  // Temperatures of a text frame, read when they are first needed
  mutable std::shared_ptr<const PixelValues> frame_values_;
  mutable bool frame_read_ = false;
};

#endif  // DISPLAYCOLOURS_H
