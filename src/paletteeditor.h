#ifndef PALETTEEDITOR_H
#define PALETTEEDITOR_H

#include <QDialog>
#include <QString>

#include "thermalpalette.h"

class GradientEdit;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRadioButton;

// View > Colours > Edit Palettes...: makes and changes own palettes, stored as palette files
// (thermalpalette.h) for the user or in the project. Built-in palettes can only be copied.
class PaletteEditor : public QDialog
{
  Q_OBJECT

 public:
  // `project_directory` may be empty. `name` is the palette selected first. `celsius` is the range
  // offered when a palette gets fixed temperatures.
  PaletteEditor(const QString& project_directory, const QString& name,
                const thermalpalette::Range& celsius, QWidget* parent = nullptr);

  // The palette as it is edited now.
  thermalpalette::Palette Edited() const;
  bool HasUnsavedEdits() const { return dirty_; }

  // The buttons, without their questions and message boxes.
  void NewFromSelected();
  // A palette file or a picture of a colour bar becomes a new, unsaved palette.
  bool ImportFile(const QString& path, QString* error);
  // Writes the palette. On failure the edits stay and `error` has the reason.
  bool SaveEdited(QString* error);

 signals:
  void PreviewChanged(const thermalpalette::Palette& palette);
  void Saved(const QString& name);
  void Deleted(const QString& name);

 protected:
  void reject() override;  // also Close and the window button

 private:
  void BuildUi();
  void ReloadList(const QString& name);
  void ShowPalette(const thermalpalette::Palette& palette);
  void StartNew(thermalpalette::Palette palette, const QString& name);
  void OnRowChanged();
  void OnEdited();
  void UpdateControls();
  void ChooseStopColor();
  void ChooseOutsideColor(QPushButton* button, QRgb* color);
  void Import();
  void Delete();
  bool Save();  // with a message box on failure
  // Asks Save / Discard / Cancel when there are unsaved edits. False = stay.
  bool ConfirmLeave();
  QString UnusedName(const QString& wanted) const;
  bool BuiltIn() const { return base_.origin == "built-in"; }
  double PositionToShown(double at) const;
  double ShownToPosition(double shown) const;

  QString project_directory_;
  thermalpalette::Library library_;
  // The palette the edits started from: its file (empty = new) and what has no control here
  thermalpalette::Palette base_;
  QRgb below_color_ = 0;
  QRgb above_color_ = 0;
  bool dirty_ = false;
  bool updating_ = false;  // the controls are being filled

  QListWidget* list_;
  QPushButton* delete_button_;
  QLineEdit* name_;
  GradientEdit* gradient_;
  QDoubleSpinBox* position_;
  QPushButton* color_button_;
  QPushButton* add_button_;
  QPushButton* remove_button_;
  QPushButton* reverse_button_;
  QRadioButton* relative_;
  QRadioButton* absolute_;
  QDoubleSpinBox* from_;
  QDoubleSpinBox* to_;
  QCheckBox* below_;
  QPushButton* below_button_;
  QCheckBox* above_;
  QPushButton* above_button_;
  QCheckBox* limits_;
  QComboBox* location_;
  QLabel* hint_;
  QPushButton* save_button_;
};

#endif  // PALETTEEDITOR_H
