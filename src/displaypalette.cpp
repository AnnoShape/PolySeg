#include "displaypalette.h"

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QSettings>

#include "logger.h"
#include "rawdata.h"

namespace
{

constexpr char kSettingsKey[] = "View/displayPalette";

}  // namespace

namespace displaypalette
{

bool NeedsCelsius(const thermalpalette::Palette& palette)
{
  return palette.mode == thermalpalette::Palette::Mode::kAbsolute ||
         palette.min_temperature.has_value() || palette.max_temperature.has_value();
}

bool IsCelsius(const PixelValues* values)
{
  if (values == nullptr)
    return true;
  const QString unit = values->unit.simplified().remove(' ').toLower();
  return unit == QStringLiteral("\u00b0c") || unit == QStringLiteral("\u2103") || unit == "c" ||
         unit == "degc" || unit == "celsius";
}

QImage Render(const QString& path, const RawDataConfig& config, const PixelValues* values,
              const thermalpalette::Palette* palette)
{
  if (palette == nullptr || (NeedsCelsius(*palette) && !IsCelsius(values)))
    return {};
  QString error;
  const QImage image = rawdata::ColourImage(path, config, values, *palette, &error);
  if (!error.isEmpty())
    spdlog::warn("[Palette] {}: {}", path.toStdString(), error.toStdString());
  return image;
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

void DisplayPaletteMenu::SetProjectDirectory(const QString& directory)
{
  project_directory_ = directory;
  Reload();
}

void DisplayPaletteMenu::SetCelsius(bool celsius)
{
  if (celsius_ == celsius)
    return;
  celsius_ = celsius;
  Rebuild();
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
  selected_ = name;
  QSettings("PolySeg", "PolySeg").setValue(kSettingsKey, name);
  emit PaletteChanged();
}
