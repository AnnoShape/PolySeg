#ifndef DISPLAYPALETTE_H
#define DISPLAYPALETTE_H

#include <QObject>
#include <QString>

#include <optional>

#include "pixelvalues.h"
#include "projectconfig.h"
#include "thermalpalette.h"

class QAction;
class QMenu;

// Colours for data files shown in place (rawdata.h), on the screen only. The grey picture stays
// the image of the project: edges, statistics, plugins and exports never see the colours.
namespace displaypalette
{

// Name of the grey picture where a palette name is stored. No own palette may be called so.
inline constexpr char kGreyName[] = "Grey";

// Black to white, for grey levels over another range than the one of the project.
const thermalpalette::Palette& Grey();

// True when the palette refers to temperatures in degrees C, not only to the display range.
bool NeedsCelsius(const thermalpalette::Palette& palette);

bool IsCelsius(const PixelValues& values);

// The user's range of the colours in one project. It is kept in the user's settings.
struct RangeChoice
{
  enum class Mode
  {
    kProject,    // as in Project Settings
    kAutomatic,  // of the values of each image
    kFixed,      // from, to
  };
  Mode mode = Mode::kProject;
  double from = 0.0;  // in the unit of the data
  double to = 0.0;

  // The range of `values`; `config` is the setting of the project.
  thermalpalette::Range Resolve(const PixelValues& values, RawDataConfig config) const;
  // Nothing is stored for kProject and without a project file.
  static RangeChoice Load(const QString& project_file);
  void Save(const QString& project_file) const;
};

}  // namespace displaypalette

// Fills View > Colours with "Grey", the palettes, "Range..." and "Edit Palettes...", and remembers
// the chosen palette for all projects.
//
// A project may name its own palette. Then a choice in the menu holds for that project until it is
// closed and the choice for the other projects stays.
class DisplayPaletteMenu : public QObject
{
  Q_OBJECT

 public:
  // `menu` is filled again every time it opens, so new palette files show up without a restart.
  DisplayPaletteMenu(QMenu* menu, QObject* parent);

  // Palettes of the project are added to the built-in ones and the user's. Empty = no project.
  void SetProject(const QString& directory, const QString& palette);
  // `values` is false when an ordinary picture is shown: it has no range. `celsius` is false when
  // the shown file holds other numbers: then palettes in degrees C are disabled.
  void SetData(bool values, bool celsius);
  // The chosen palette; nullptr for grey, also when the chosen one is not in this project.
  const thermalpalette::Palette* Current() const { return library_.Find(SelectedName()); }
  // Reads the palette files again; the chosen palette may have changed or be gone.
  void Reload();
  // Reload(), then chooses `name` like a click in the menu.
  void ReloadAndChoose(const QString& name);

 signals:
  // Current() is another palette, or was chosen again after its file was edited.
  void PaletteChanged();
  void RangeRequested();
  void EditRequested();

 private:
  const QString& SelectedName() const;
  void Rebuild();
  QAction* AddChoice(const QString& text, const QString& name);
  void Choose(const QString& name);

  QMenu* menu_;
  QString project_directory_;
  thermalpalette::Library library_;
  QString selected_;                       // for all projects; empty = grey
  QString project_palette_;                // set by the project; empty = none
  std::optional<QString> project_choice_;  // chosen in the menu instead of project_palette_
  bool has_values_ = false;
  bool celsius_ = true;
};

#endif  // DISPLAYPALETTE_H
