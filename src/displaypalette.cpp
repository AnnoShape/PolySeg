#include "displaypalette.h"

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QSettings>

#include <cmath>

#include "imageresume.h"
#include "rawdata.h"

namespace
{

constexpr char kSettingsKey[] = "View/displayPalette";
constexpr char kAutomaticRange[] = "automatic";

QString RangeKey(const QString& project_file)
{
  // The same identification of a project as for its last image
  return "DisplayRange/" + imageresume::SettingsKey(project_file).section('/', 1);
}

}  // namespace

namespace displaypalette
{

const thermalpalette::Palette& Grey()
{
  static const thermalpalette::Palette grey = []()
  {
    thermalpalette::Palette palette;
    palette.name = kGreyName;
    palette.stops = {{0.0, qRgb(0, 0, 0)}, {1.0, qRgb(255, 255, 255)}};
    return palette;
  }();
  return grey;
}

bool NeedsCelsius(const thermalpalette::Palette& palette)
{
  return palette.mode == thermalpalette::Palette::Mode::kAbsolute ||
         palette.min_temperature.has_value() || palette.max_temperature.has_value();
}

bool IsCelsius(const PixelValues& values)
{
  const QString unit = values.unit.simplified().remove(' ').toLower();
  return unit == QStringLiteral("\u00b0c") || unit == QStringLiteral("\u2103") || unit == "c" ||
         unit == "degc" || unit == "celsius";
}

thermalpalette::Range RangeChoice::Resolve(const PixelValues& values, RawDataConfig config) const
{
  if (mode == Mode::kFixed)
    return {from, to};
  if (mode == Mode::kAutomatic)
    config.auto_range = true;
  return rawdata::DisplayRange(values, config);
}

RangeChoice RangeChoice::Load(const QString& project_file)
{
  RangeChoice choice;
  if (project_file.isEmpty())
    return choice;
  const QString text = QSettings("PolySeg", "PolySeg").value(RangeKey(project_file)).toString();
  const QStringList parts = text.split("..");
  if (text == kAutomaticRange)
  {
    choice.mode = Mode::kAutomatic;
  }
  else if (parts.size() == 2)
  {
    bool from_ok = false;
    bool to_ok = false;
    const double from = parts[0].toDouble(&from_ok);
    const double to = parts[1].toDouble(&to_ok);
    if (from_ok && to_ok && std::isfinite(from) && std::isfinite(to) && from < to)
      choice = {Mode::kFixed, from, to};
  }
  return choice;
}

void RangeChoice::Save(const QString& project_file) const
{
  if (project_file.isEmpty())
    return;
  QSettings settings("PolySeg", "PolySeg");
  const QString key = RangeKey(project_file);
  if (mode == Mode::kProject)
    settings.remove(key);
  else if (mode == Mode::kAutomatic)
    settings.setValue(key, QString(kAutomaticRange));
  else
    settings.setValue(
        key, QString("%1..%2").arg(QString::number(from, 'g', 17), QString::number(to, 'g', 17)));
}

}  // namespace displaypalette

DisplayPaletteMenu::DisplayPaletteMenu(QMenu* menu, QObject* parent)
    : QObject(parent),
      menu_(menu),
      selected_(QSettings("PolySeg", "PolySeg").value(kSettingsKey).toString())
{
  menu_->setToolTipsVisible(true);
  connect(menu_, &QMenu::aboutToShow, this, &DisplayPaletteMenu::Reload);
  Reload();
}

void DisplayPaletteMenu::SetProject(const QString& directory, const QString& palette)
{
  if (directory != project_directory_ || palette != project_palette_)
    project_choice_.reset();
  project_directory_ = directory;
  project_palette_ = palette;
  Reload();
}

void DisplayPaletteMenu::SetData(bool values, bool celsius)
{
  if (has_values_ == values && celsius_ == celsius)
    return;
  has_values_ = values;
  celsius_ = celsius;
  Rebuild();
}

void DisplayPaletteMenu::ReloadAndChoose(const QString& name)
{
  library_ = thermalpalette::LoadPalettes(thermalpalette::DefaultSources(project_directory_));
  Choose(name);
}

const QString& DisplayPaletteMenu::SelectedName() const
{
  if (project_palette_.isEmpty())
    return selected_;
  return project_choice_.has_value() ? *project_choice_ : project_palette_;
}

void DisplayPaletteMenu::Reload()
{
  const bool had_palette = Current() != nullptr;
  library_ = thermalpalette::LoadPalettes(thermalpalette::DefaultSources(project_directory_));
  Rebuild();
  if (had_palette != (Current() != nullptr))
    emit PaletteChanged();
}

void DisplayPaletteMenu::Rebuild()
{
  // Not QMenu::clear(): the action whose signal led here may be one of them
  const QList<QAction*> old_actions = menu_->actions();
  for (QAction* action : old_actions)
  {
    menu_->removeAction(action);
    action->deleteLater();
  }
  auto* group = new QActionGroup(menu_);
  QAction* grey = AddChoice(tr("Grey"), QString());
  group->setParent(grey);
  group->addAction(grey);
  grey->setChecked(Current() == nullptr);
  menu_->addSeparator();
  for (const thermalpalette::Palette& palette : library_.palettes)
  {
    QString text = palette.name;
    text.replace('&', "&&");
    if (palette.origin != "built-in")
      text += QString(" (%1)").arg(palette.origin);
    QAction* action = AddChoice(text, palette.name);
    group->addAction(action);
    action->setChecked(&palette == Current());
    action->setToolTip(palette.description);
    if (!celsius_ && displaypalette::NeedsCelsius(palette))
    {
      action->setEnabled(false);
      action->setToolTip(
          tr("This palette is defined in \u00b0C. Set the unit of the values to \u00b0C in "
             "Project Settings > Import/Export."));
    }
  }
  if (!library_.errors.isEmpty())
  {
    menu_->addSeparator();
    QAction* skipped =
        menu_->addAction(tr("Skipped palette files: %1").arg(library_.errors.size()));
    skipped->setEnabled(false);
    skipped->setToolTip(library_.errors.join("\n"));
  }
  menu_->addSeparator();
  QAction* range = menu_->addAction(tr("Range..."), this, &DisplayPaletteMenu::RangeRequested);
  range->setEnabled(has_values_);
  range->setToolTip(tr("The values between which the colours are spread"));
  menu_->addAction(tr("Edit Palettes..."), this, &DisplayPaletteMenu::EditRequested);
}

QAction* DisplayPaletteMenu::AddChoice(const QString& text, const QString& name)
{
  QAction* action = menu_->addAction(text);
  action->setCheckable(true);
  action->setData(name);
  connect(action, &QAction::triggered, this, [this, name]() { Choose(name); });
  return action;
}

void DisplayPaletteMenu::Choose(const QString& name)
{
  if (project_palette_.isEmpty())
  {
    selected_ = name;
    QSettings("PolySeg", "PolySeg").setValue(kSettingsKey, name);
  }
  else
  {
    project_choice_ = name;
  }
  Rebuild();
  emit PaletteChanged();
}
