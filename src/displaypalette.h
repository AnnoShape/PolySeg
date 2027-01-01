#ifndef DISPLAYPALETTE_H
#define DISPLAYPALETTE_H

#include <QImage>
#include <QObject>
#include <QString>

#include "pixelvalues.h"
#include "projectconfig.h"
#include "thermalpalette.h"

class QAction;
class QMenu;

// Colours for data files shown in place (rawdata.h), on the screen only. The grey picture stays
// the image of the project: edges, statistics, plugins and exports never see the colours.
namespace displaypalette
{

// True when the palette refers to temperatures in degrees C, not only to the display range.
bool NeedsCelsius(const thermalpalette::Palette& palette);

// True when the numbers of a raw file are degrees C. `values` is what rawdata::LoadImage() gave:
// null for a thermal text frame, which always holds temperatures.
bool IsCelsius(const PixelValues* values);

// The picture to show instead of the grey one for the raw file `path`, of the same size. Null
// when the grey picture is to be shown: without a palette, for an ordinary picture, and when the
// palette needs degrees C and the file holds something else.
QImage Render(const QString& path, const RawDataConfig& config, const PixelValues* values,
              const thermalpalette::Palette* palette);

}  // namespace displaypalette

// Fills View > Colours with "Grey" and the palettes, and remembers the choice for all projects.
class DisplayPaletteMenu : public QObject
{
  Q_OBJECT

 public:
  // `menu` is filled again every time it opens, so new palette files show up without a restart.
  DisplayPaletteMenu(QMenu* menu, QObject* parent);

  // Palettes of the project are added to the built-in ones and the user's. Empty = no project.
  void SetProjectDirectory(const QString& directory);
  // False disables the palettes that refer to degrees C (the shown file holds other numbers).
  void SetCelsius(bool celsius);
  // The chosen palette; nullptr for grey, also when the chosen one is not in this project.
  const thermalpalette::Palette* Current() const { return library_.Find(selected_); }

 signals:
  // Current() is another palette, or was chosen again after its file was edited.
  void PaletteChanged();

 private:
  void Reload();
  void Rebuild();
  QAction* AddChoice(const QString& text, const QString& name);
  void Choose(const QString& name);

  QMenu* menu_;
  QString project_directory_;
  thermalpalette::Library library_;
  QString selected_;  // name; empty = grey
  bool celsius_ = true;
};

#endif  // DISPLAYPALETTE_H
