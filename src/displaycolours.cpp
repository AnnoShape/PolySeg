#include "displaycolours.h"

#include <QTimer>

#include "colourbar.h"
#include "displayrangedialog.h"
#include "paletteeditor.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "rawdata.h"

using displaypalette::RangeChoice;
using thermalpalette::Palette;

namespace
{

constexpr int kPreviewDelayMs = 40;  // a dragged colour does not draw the image for every pixel
// Offered for a palette with fixed temperatures when no image in degrees C is shown
constexpr thermalpalette::Range kDefaultCelsius{15.0, 40.0};

}  // namespace

DisplayColours::DisplayColours(QMenu* menu, PolygonCanvas* canvas, ColourBar* bar,
                               const ProjectConfig* config, QWidget* window)
    : QObject(window),
      canvas_(canvas),
      bar_(bar),
      config_(config),
      window_(window),
      menu_(new DisplayPaletteMenu(menu, this))
{
  bar_->hide();
  connect(menu_, &DisplayPaletteMenu::PaletteChanged, this, &DisplayColours::Refresh);
  connect(menu_, &DisplayPaletteMenu::RangeRequested, this, &DisplayColours::EditRange);
  connect(menu_, &DisplayPaletteMenu::EditRequested, this, &DisplayColours::EditPalettes);
}

void DisplayColours::SetProject(const QString& project_file, const QString& directory)
{
  project_file_ = project_file;
  project_directory_ = directory;
  range_ = RangeChoice::Load(project_file);
  menu_->SetProject(directory, config_->GetDisplayPalette());
  Refresh();
}

void DisplayColours::ShowImage(const QString& path)
{
  image_path_ = path;
  frame_values_.reset();
  frame_read_ = false;
  Refresh();
}

const PixelValues* DisplayColours::Values() const
{
  if (image_path_.isEmpty())
    return nullptr;
  if (const PixelValues* values = canvas_->GetEdgeAssist().ImagePixelValues())
    return values;
  if (!frame_read_)
  {
    frame_read_ = true;
    frame_values_ = rawdata::FrameValues(image_path_, config_->GetRawDataConfig());
    // The numbers must belong to the picture on the canvas
    if (frame_values_ != nullptr &&
        QSize(frame_values_->width, frame_values_->height) != canvas_->GetPixmap().size())
      frame_values_.reset();
  }
  return frame_values_.get();
}

void DisplayColours::Refresh()
{
  const PixelValues* values = Values();
  menu_->SetData(values != nullptr, values == nullptr || displaypalette::IsCelsius(*values));
  const Palette* palette = preview_.has_value() ? &*preview_ : menu_->Current();
  if (values != nullptr && palette != nullptr && displaypalette::NeedsCelsius(*palette) &&
      !displaypalette::IsCelsius(*values))
    palette = nullptr;
  if (palette == nullptr && range_.mode != RangeChoice::Mode::kProject)
    palette = &displaypalette::Grey();
  const bool shown = values != nullptr && palette != nullptr;
  bar_->setVisible(shown);
  if (!shown)
  {
    canvas_->SetDisplayImage(QImage());
    return;
  }
  const thermalpalette::Range range = range_.Resolve(*values, config_->GetRawDataConfig());
  canvas_->SetDisplayImage(rawdata::ColourImage(*values, range, *palette));
  bar_->ShowScale(*palette, range, values->unit);
}

void DisplayColours::EditRange()
{
  const PixelValues* values = Values();
  if (values == nullptr)
    return;
  const RangeChoice before = range_;
  const Palette* palette = menu_->Current();
  const QString note =
      palette != nullptr && palette->mode == Palette::Mode::kAbsolute
          ? tr("The palette \"%1\" has fixed temperatures, so the range does not change it.")
                .arg(palette->name)
          : QString();
  DisplayRangeDialog dialog(before, before.Resolve(*values, config_->GetRawDataConfig()),
                            values->unit, note, window_);
  connect(&dialog, &DisplayRangeDialog::Changed, this,
          [this, &dialog]()
          {
            range_ = dialog.Choice();
            Refresh();
          });
  if (dialog.exec() == QDialog::Accepted)
  {
    range_ = dialog.Choice();
    range_.Save(project_file_);
  }
  else
  {
    range_ = before;
  }
  Refresh();
}

void DisplayColours::EditPalettes()
{
  const PixelValues* values = Values();
  const bool celsius = values != nullptr && displaypalette::IsCelsius(*values);
  const thermalpalette::Range range =
      celsius ? range_.Resolve(*values, config_->GetRawDataConfig()) : kDefaultCelsius;
  const Palette* current = menu_->Current();
  PaletteEditor editor(project_directory_, current != nullptr ? current->name : QString(), range,
                       window_);
  QTimer delay;
  delay.setSingleShot(true);
  delay.setInterval(kPreviewDelayMs);
  connect(&delay, &QTimer::timeout, this, &DisplayColours::Refresh);
  const auto preview = [this, &delay](const Palette& palette)
  {
    preview_ = palette;
    if (!delay.isActive())
      delay.start();
  };
  connect(&editor, &PaletteEditor::PreviewChanged, this, preview);
  connect(&editor, &PaletteEditor::Saved, menu_, &DisplayPaletteMenu::ReloadAndChoose);
  preview(editor.Edited());
  editor.exec();
  preview_.reset();
  menu_->Reload();
  Refresh();
}
