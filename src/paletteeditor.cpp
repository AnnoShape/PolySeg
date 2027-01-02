#include "paletteeditor.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <initializer_list>

#include "atomicfile.h"
#include "displaypalette.h"
#include "gradientedit.h"

using thermalpalette::Palette;

namespace
{

constexpr int kMaxNameLength = 60;

QIcon ColorIcon(QRgb color)
{
  QPixmap pixmap(32, 14);
  pixmap.fill(QColor(color));
  return pixmap;
}

// File name for a palette: its name without characters that are special in paths.
QString FileBaseName(const QString& name)
{
  static const QRegularExpression kSpecial("[^\\p{L}\\p{N}_-]+");
  QString base = name.toLower();
  base.replace(kSpecial, "_");
  return base.isEmpty() || base == "_" ? QString("palette") : base;
}

}  // namespace

PaletteEditor::PaletteEditor(const QString& project_directory, const QString& name,
                             const thermalpalette::Range& celsius, QWidget* parent)
    : QDialog(parent), project_directory_(project_directory)
{
  BuildUi();
  {
    const QSignalBlocker block_from(from_);
    const QSignalBlocker block_to(to_);
    from_->setValue(celsius.min);
    to_->setValue(celsius.max);
  }
  ReloadList(name);
}

void PaletteEditor::BuildUi()
{
  setWindowTitle(tr("Colour Palettes"));
  list_ = new QListWidget(this);
  list_->setObjectName("palette_list");
  list_->setIconSize(QSize(64, 14));
  auto* new_button = new QPushButton(tr("New"), this);
  new_button->setObjectName("palette_new");
  new_button->setToolTip(tr("A new palette that starts as a copy of the selected one"));
  auto* import_button = new QPushButton(tr("Import..."), this);
  import_button->setToolTip(tr("A palette file, or a picture of a colour bar"));
  delete_button_ = new QPushButton(tr("Delete"), this);

  name_ = new QLineEdit(this);
  name_->setObjectName("palette_name");
  name_->setMaxLength(kMaxNameLength);
  gradient_ = new GradientEdit(this);
  position_ = new QDoubleSpinBox(this);
  position_->setObjectName("stop_position");
  position_->setKeyboardTracking(false);  // 3 is not a step on the way to 35
  color_button_ = new QPushButton(tr("Colour..."), this);
  add_button_ = new QPushButton(tr("Add"), this);
  add_button_->setToolTip(tr("Add a colour after the selected one"));
  remove_button_ = new QPushButton(tr("Remove"), this);
  reverse_button_ = new QPushButton(tr("Reverse"), this);

  relative_ = new QRadioButton(tr("Over the range of the image"), this);
  relative_->setToolTip(tr("The range is set with View > Colours > Range"));
  absolute_ = new QRadioButton(tr("Fixed, from"), this);
  absolute_->setObjectName("palette_absolute");
  from_ = new QDoubleSpinBox(this);
  from_->setObjectName("palette_from");
  to_ = new QDoubleSpinBox(this);
  to_->setObjectName("palette_to");
  for (QDoubleSpinBox* box : {from_, to_})
  {
    box->setKeyboardTracking(false);
    box->setRange(-1e6, 1e6);
    box->setDecimals(2);
    box->setSuffix(QStringLiteral(" \u00b0C"));
  }
  below_ = new QCheckBox(tr("Own colour below the range"), this);
  below_button_ = new QPushButton(this);
  above_ = new QCheckBox(tr("Own colour above the range"), this);
  above_button_ = new QPushButton(this);
  limits_ = new QCheckBox(this);
  limits_->setObjectName("palette_limits");

  location_ = new QComboBox(this);
  location_->setObjectName("palette_location");
  location_->addItem(tr("For me, in all projects"), "user");
  if (!project_directory_.isEmpty())
    location_->addItem(tr("In this project, for everyone who opens it"), "project");
  hint_ = new QLabel(this);
  hint_->setObjectName("palette_hint");
  hint_->setWordWrap(true);
  save_button_ = new QPushButton(tr("Save"), this);
  save_button_->setObjectName("palette_save");
  auto* close_button = new QPushButton(tr("Close"), this);
  // Return in a field must not press a button
  for (QPushButton* button : findChildren<QPushButton*>())
    button->setAutoDefault(false);

  auto* list_buttons = new QHBoxLayout();
  for (QPushButton* button : {new_button, import_button, delete_button_})
    list_buttons->addWidget(button);
  auto* left = new QVBoxLayout();
  left->addWidget(list_);
  left->addLayout(list_buttons);

  auto* stop_row = new QHBoxLayout();
  stop_row->addWidget(new QLabel(tr("Selected colour at"), this));
  stop_row->addWidget(position_);
  for (QPushButton* button : {color_button_, add_button_, remove_button_, reverse_button_})
    stop_row->addWidget(button);
  auto* colors = new QGroupBox(tr("Colours"), this);
  auto* colors_layout = new QVBoxLayout(colors);
  colors_layout->addWidget(gradient_);
  colors_layout->addLayout(stop_row);

  auto* fixed_row = new QHBoxLayout();
  fixed_row->addWidget(absolute_);
  fixed_row->addWidget(from_, 1);
  fixed_row->addWidget(new QLabel(tr("to"), this));
  fixed_row->addWidget(to_, 1);
  auto* below_row = new QHBoxLayout();
  below_row->addWidget(below_, 1);
  below_row->addWidget(below_button_);
  auto* above_row = new QHBoxLayout();
  above_row->addWidget(above_, 1);
  above_row->addWidget(above_button_);
  auto* range = new QGroupBox(tr("Values"), this);
  auto* range_layout = new QVBoxLayout(range);
  range_layout->addWidget(relative_);
  range_layout->addLayout(fixed_row);
  range_layout->addLayout(below_row);
  range_layout->addLayout(above_row);
  range_layout->addWidget(limits_);

  auto* form = new QFormLayout();
  form->addRow(tr("Name:"), name_);
  auto* save_form = new QFormLayout();
  save_form->addRow(tr("Save:"), location_);
  auto* bottom = new QHBoxLayout();
  bottom->addStretch(1);
  bottom->addWidget(save_button_);
  bottom->addWidget(close_button);
  auto* right = new QVBoxLayout();
  right->addLayout(form);
  right->addWidget(colors);
  right->addWidget(range);
  right->addLayout(save_form);
  right->addWidget(hint_);
  right->addStretch(1);
  right->addLayout(bottom);
  auto* layout = new QHBoxLayout(this);
  layout->addLayout(left, 2);
  layout->addLayout(right, 3);

  connect(list_, &QListWidget::currentRowChanged, this, &PaletteEditor::OnRowChanged);
  connect(new_button, &QPushButton::clicked, this,
          [this]()
          {
            if (ConfirmLeave())
              NewFromSelected();
          });
  connect(import_button, &QPushButton::clicked, this, &PaletteEditor::Import);
  connect(delete_button_, &QPushButton::clicked, this, &PaletteEditor::Delete);
  connect(gradient_, &GradientEdit::Changed, this, &PaletteEditor::OnEdited);
  connect(gradient_, &GradientEdit::SelectionChanged, this, &PaletteEditor::UpdateControls);
  connect(gradient_, &GradientEdit::ColorRequested, this, &PaletteEditor::ChooseStopColor);
  connect(position_, &QDoubleSpinBox::valueChanged, this,
          [this](double shown)
          {
            if (!updating_)
              gradient_->MoveSelected(ShownToPosition(shown));
          });
  // Shows the nearest possible value when the stop could not go where it was typed
  connect(position_, &QDoubleSpinBox::editingFinished, this, &PaletteEditor::UpdateControls);
  connect(color_button_, &QPushButton::clicked, this, &PaletteEditor::ChooseStopColor);
  connect(add_button_, &QPushButton::clicked, gradient_, &GradientEdit::AddStopAfterSelected);
  connect(remove_button_, &QPushButton::clicked, gradient_, &GradientEdit::RemoveSelected);
  connect(reverse_button_, &QPushButton::clicked, gradient_, &GradientEdit::Reverse);
  connect(name_, &QLineEdit::textChanged, this, &PaletteEditor::OnEdited);
  connect(absolute_, &QRadioButton::toggled, this, &PaletteEditor::OnEdited);
  for (QDoubleSpinBox* box : {from_, to_})
    connect(box, &QDoubleSpinBox::valueChanged, this, &PaletteEditor::OnEdited);
  for (QCheckBox* box : {below_, above_, limits_})
    connect(box, &QCheckBox::toggled, this, &PaletteEditor::OnEdited);
  connect(below_button_, &QPushButton::clicked, this,
          [this]() { ChooseOutsideColor(below_button_, &below_color_); });
  connect(above_button_, &QPushButton::clicked, this,
          [this]() { ChooseOutsideColor(above_button_, &above_color_); });
  connect(save_button_, &QPushButton::clicked, this, &PaletteEditor::Save);
  connect(close_button, &QPushButton::clicked, this, &QDialog::reject);
}

void PaletteEditor::ReloadList(const QString& name)
{
  library_ = thermalpalette::LoadPalettes(thermalpalette::DefaultSources(project_directory_));
  int row = 0;
  {
    const QSignalBlocker block(list_);
    list_->clear();
    for (const Palette& palette : library_.palettes)
    {
      auto* item = new QListWidgetItem(QPixmap::fromImage(palette.ColorBar(64, 14)),
                                       QString("%1 (%2)").arg(palette.name, palette.origin), list_);
      item->setToolTip(palette.description);
      if (palette.name.compare(name, Qt::CaseInsensitive) == 0)
        row = list_->count() - 1;
    }
    list_->setCurrentRow(row);
  }
  if (row < library_.palettes.size())
    ShowPalette(library_.palettes[row]);
}

void PaletteEditor::ShowPalette(const Palette& palette)
{
  updating_ = true;
  base_ = palette;
  const bool absolute = palette.mode == Palette::Mode::kAbsolute;
  std::vector<thermalpalette::Stop> stops = palette.stops;
  if (absolute)
  {
    const double first = stops.front().at;
    const double last = stops.back().at;
    from_->setValue(first);
    to_->setValue(last);
    for (auto& stop : stops)
      stop.at = (stop.at - first) / (last - first);
    // A limit at the end of the range does nothing there, but would cut a range made larger
    if (base_.min_temperature.has_value() && *base_.min_temperature <= first)
      base_.min_temperature.reset();
    if (base_.max_temperature.has_value() && *base_.max_temperature >= last)
      base_.max_temperature.reset();
  }
  gradient_->SetStops(stops);
  name_->setText(palette.name);
  (absolute ? absolute_ : relative_)->setChecked(true);
  below_->setChecked(palette.below.has_value());
  above_->setChecked(palette.above.has_value());
  below_color_ = palette.below.value_or(stops.front().color);
  above_color_ = palette.above.value_or(stops.back().color);
  QStringList limits;
  if (base_.min_temperature.has_value())
    limits << tr("under %1 \u00b0C").arg(*base_.min_temperature);
  if (base_.max_temperature.has_value())
    limits << tr("over %1 \u00b0C").arg(*base_.max_temperature);
  limits_->setText(tr("Treat values %1 as outside the range").arg(limits.join(tr(" and "))));
  limits_->setVisible(!limits.isEmpty());
  limits_->setChecked(!limits.isEmpty());
  const int location = location_->findData(palette.origin);
  if (location >= 0)
    location_->setCurrentIndex(location);
  updating_ = false;
  dirty_ = false;
  UpdateControls();
  emit PreviewChanged(Edited());
}

Palette PaletteEditor::Edited() const
{
  Palette palette = base_;
  palette.name = name_->text().trimmed();
  palette.mode = absolute_->isChecked() ? Palette::Mode::kAbsolute : Palette::Mode::kRelative;
  palette.stops = gradient_->Stops();
  if (absolute_->isChecked())
  {
    for (auto& stop : palette.stops)
      stop.at = from_->value() + stop.at * (to_->value() - from_->value());
  }
  palette.below = below_->isChecked() ? std::optional<QRgb>(below_color_) : std::nullopt;
  palette.above = above_->isChecked() ? std::optional<QRgb>(above_color_) : std::nullopt;
  if (!limits_->isChecked())
  {
    palette.min_temperature.reset();
    palette.max_temperature.reset();
  }
  return palette;
}

void PaletteEditor::OnEdited()
{
  if (updating_)
    return;
  dirty_ = true;
  UpdateControls();
  if (from_->value() < to_->value() || !absolute_->isChecked())
    emit PreviewChanged(Edited());
}

double PaletteEditor::PositionToShown(double at) const
{
  return absolute_->isChecked() ? from_->value() + at * (to_->value() - from_->value())
                                : at * 100.0;
}

double PaletteEditor::ShownToPosition(double shown) const
{
  if (!absolute_->isChecked())
    return shown / 100.0;
  const double span = to_->value() - from_->value();
  return span > 0.0 ? (shown - from_->value()) / span : 0.0;
}

void PaletteEditor::UpdateControls()
{
  const bool editable = !BuiltIn();
  const bool absolute = absolute_->isChecked();
  const bool range_ok = !absolute || from_->value() < to_->value();
  for (QWidget* widget : std::initializer_list<QWidget*>{
           name_, gradient_, position_, color_button_, add_button_, reverse_button_, relative_,
           absolute_, below_, above_, limits_, location_})
    widget->setEnabled(editable);
  remove_button_->setEnabled(editable && gradient_->CanRemove());
  from_->setEnabled(editable && absolute);
  to_->setEnabled(editable && absolute);
  below_button_->setEnabled(editable && below_->isChecked());
  above_button_->setEnabled(editable && above_->isChecked());
  delete_button_->setEnabled(editable && !base_.path.isEmpty());

  const auto& stop = gradient_->Stops()[static_cast<size_t>(gradient_->Selected())];
  {
    const QSignalBlocker block(position_);
    position_->setDecimals(absolute ? 2 : 1);
    position_->setSuffix(absolute ? QStringLiteral(" \u00b0C") : QStringLiteral(" %"));
    if (range_ok)
      position_->setRange(PositionToShown(0.0), PositionToShown(1.0));
    position_->setValue(PositionToShown(stop.at));
  }
  color_button_->setIcon(ColorIcon(stop.color));
  below_button_->setIcon(ColorIcon(below_color_));
  above_button_->setIcon(ColorIcon(above_color_));

  save_button_->setEnabled(editable && dirty_ && range_ok && !name_->text().trimmed().isEmpty());
  if (!editable)
    hint_->setText(tr("Built-in palettes cannot be changed. New makes a copy that can."));
  else if (!range_ok)
    hint_->setText(tr("The first temperature must be lower than the second."));
  else if (absolute)
    hint_->setText(tr("Fixed temperatures work only for images in \u00b0C."));
  else
    hint_->clear();
}

void PaletteEditor::ChooseStopColor()
{
  if (BuiltIn())
    return;
  const auto& stop = gradient_->Stops()[static_cast<size_t>(gradient_->Selected())];
  const QColor color = QColorDialog::getColor(QColor(stop.color), this, tr("Colour"));
  if (color.isValid())
    gradient_->SetSelectedColor(color.rgb());
}

void PaletteEditor::ChooseOutsideColor(QPushButton* button, QRgb* color)
{
  const QColor chosen = QColorDialog::getColor(QColor(*color), this, tr("Colour"));
  if (!chosen.isValid())
    return;
  *color = chosen.rgb();
  button->setIcon(ColorIcon(*color));
  OnEdited();
}

QString PaletteEditor::UnusedName(const QString& wanted) const
{
  QString name = wanted;
  for (int i = 2; library_.Find(name) != nullptr ||
                  name.compare(displaypalette::kGreyName, Qt::CaseInsensitive) == 0;
       ++i)
    name = QString("%1 %2").arg(wanted).arg(i);
  return name;
}

void PaletteEditor::StartNew(Palette palette, const QString& name)
{
  palette.name = UnusedName(name.left(kMaxNameLength - 4));
  palette.path.clear();
  palette.origin.clear();
  {
    const QSignalBlocker block(list_);
    list_->setCurrentRow(-1);
  }
  ShowPalette(palette);
  dirty_ = true;
  UpdateControls();
  name_->setFocus();
  name_->selectAll();
}

void PaletteEditor::NewFromSelected()
{
  Palette palette = Edited();
  palette.description.clear();  // describes the other palette
  StartNew(palette, tr("My %1").arg(palette.name));
}

bool PaletteEditor::ImportFile(const QString& path, QString* error)
{
  const QFileInfo info(path);
  if (info.suffix().compare("json", Qt::CaseInsensitive) == 0)
  {
    // Through the loader, which checks the size of the file as well
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
      *error = file.errorString();
      return false;
    }
    const auto palette = thermalpalette::ParsePalette(file.read(1 << 20), error);
    if (!palette.has_value())
      return false;
    StartNew(*palette, palette->name);
    return true;
  }
  QImageReader reader(path);
  const QImage picture = reader.read();
  if (picture.isNull())
  {
    *error = reader.errorString();
    return false;
  }
  const auto palette = thermalpalette::PaletteFromPicture(picture, error);
  if (!palette.has_value())
    return false;
  StartNew(*palette, info.completeBaseName());
  return true;
}

void PaletteEditor::Import()
{
  if (!ConfirmLeave())
    return;
  const QString path = QFileDialog::getOpenFileName(
      this, tr("Import a Palette File or a Picture of a Colour Bar"), QString(),
      tr("Palettes and pictures (*.json *.png *.jpg *.jpeg *.bmp);;All files (*)"));
  QString error;
  if (!path.isEmpty() && !ImportFile(path, &error))
    QMessageBox::warning(this, windowTitle(),
                         tr("%1 cannot be used:\n%2").arg(QFileInfo(path).fileName(), error));
}

bool PaletteEditor::SaveEdited(QString* error)
{
  Palette palette = Edited();
  const QString origin = location_->currentData().toString();
  const QString directory = origin == "project"
                                ? thermalpalette::ProjectPaletteDirectory(project_directory_)
                                : thermalpalette::UserPaletteDirectory();
  if (palette.name.isEmpty())
  {
    *error = tr("The palette needs a name.");
    return false;
  }
  const bool same_folder = !base_.path.isEmpty() &&
                           QFileInfo(base_.path).absolutePath() == QDir(directory).absolutePath();
  const auto taken = [&](const QList<thermalpalette::Source>& sources)
  {
    const thermalpalette::Library library = thermalpalette::LoadPalettes(sources);
    const Palette* other = library.Find(palette.name);
    return other != nullptr && (!same_folder || QFileInfo(other->path) != QFileInfo(base_.path));
  };
  // A palette of the project hides the user's with the same name, so the new one would not appear
  QList<thermalpalette::Source> sources{{":/palettes", "built-in"}, {directory, origin}};
  if (origin == "user" && !project_directory_.isEmpty())
    sources.append({thermalpalette::ProjectPaletteDirectory(project_directory_), "project"});
  if (palette.name.compare(displaypalette::kGreyName, Qt::CaseInsensitive) == 0 || taken(sources))
  {
    *error = tr("There is already a palette called \"%1\". Choose another name.").arg(palette.name);
    return false;
  }
  QString path = same_folder ? base_.path : QString();
  const QString base_name = FileBaseName(palette.name);
  for (int i = 1; path.isEmpty(); ++i)
  {
    const QString file = i == 1 ? base_name : QString("%1-%2").arg(base_name).arg(i);
    const QString candidate = QDir(directory).filePath(file + ".json");
    if (!QFileInfo::exists(candidate))
      path = candidate;
  }
  // The text must be one that can be read again
  const QByteArray text = thermalpalette::ToJson(palette);
  if (!thermalpalette::ParsePalette(text, error).has_value())
    return false;
  if (!QDir().mkpath(directory))
  {
    *error = tr("Cannot create the folder %1").arg(QDir::toNativeSeparators(directory));
    return false;
  }
  if (!atomicfile::WriteFile(path, text, atomicfile::Mode::kText, error))
    return false;
  dirty_ = false;
  ReloadList(palette.name);
  emit Saved(palette.name);
  return true;
}

bool PaletteEditor::Save()
{
  QString error;
  if (SaveEdited(&error))
    return true;
  QMessageBox::warning(this, windowTitle(), tr("The palette was not saved.\n\n%1").arg(error));
  return false;
}

void PaletteEditor::Delete()
{
  const QString name = base_.name;
  if (QMessageBox::question(
          this, windowTitle(),
          tr("Delete the palette \"%1\"?\n%2").arg(name, QDir::toNativeSeparators(base_.path))) !=
      QMessageBox::Yes)
    return;
  QFile file(base_.path);
  if (!file.remove())
  {
    QMessageBox::warning(this, windowTitle(),
                         tr("The palette was not deleted.\n\n%1").arg(file.errorString()));
    return;
  }
  dirty_ = false;
  ReloadList(QString());
  emit Deleted(name);
}

bool PaletteEditor::ConfirmLeave()
{
  if (!dirty_)
    return true;
  const auto answer = QMessageBox::question(
      this, windowTitle(), tr("Save the changes to \"%1\"?").arg(name_->text().trimmed()),
      QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
  if (answer == QMessageBox::Save)
    return Save();
  if (answer == QMessageBox::Discard)
    dirty_ = false;
  return answer == QMessageBox::Discard;
}

void PaletteEditor::OnRowChanged()
{
  const int row = list_->currentRow();
  if (row < 0 || row >= library_.palettes.size())
    return;
  const QString wanted = library_.palettes[row].name;
  if (ConfirmLeave())
  {
    // Saving has filled the list again
    ReloadList(wanted);
    return;
  }
  const QSignalBlocker block(list_);
  int edited = -1;
  for (int i = 0; i < library_.palettes.size(); ++i)
  {
    if (!base_.path.isEmpty() && library_.palettes[i].path == base_.path)
      edited = i;
  }
  list_->setCurrentRow(edited);
}

void PaletteEditor::reject()
{
  if (ConfirmLeave())
    QDialog::reject();
}
