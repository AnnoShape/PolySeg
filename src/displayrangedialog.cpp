#include "displayrangedialog.h"

#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

using displaypalette::RangeChoice;

DisplayRangeDialog::DisplayRangeDialog(const RangeChoice& choice,
                                       const thermalpalette::Range& shown, const QString& unit,
                                       const QString& note, QWidget* parent)
    : QDialog(parent),
      project_(new QRadioButton(tr("As in Project Settings"), this)),
      automatic_(new QRadioButton(tr("Automatic, for each image"), this)),
      fixed_(new QRadioButton(tr("From"), this)),
      from_(new QDoubleSpinBox(this)),
      to_(new QDoubleSpinBox(this)),
      buttons_(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
  setWindowTitle(tr("Range of the Colours"));
  project_->setObjectName("range_project");
  automatic_->setObjectName("range_automatic");
  fixed_->setObjectName("range_fixed");
  from_->setObjectName("range_from");
  to_->setObjectName("range_to");

  const bool fixed = choice.mode == RangeChoice::Mode::kFixed;
  for (QDoubleSpinBox* box : {from_, to_})
  {
    box->setDecimals(3);
    box->setRange(-1e9, 1e9);
    box->setSuffix(unit.isEmpty() ? QString() : " " + unit);
  }
  from_->setValue(fixed ? choice.from : shown.min);
  to_->setValue(fixed ? choice.to : shown.max);
  project_->setChecked(choice.mode == RangeChoice::Mode::kProject);
  automatic_->setChecked(choice.mode == RangeChoice::Mode::kAutomatic);
  fixed_->setChecked(fixed);

  auto* values = new QHBoxLayout();
  values->addWidget(fixed_);
  values->addWidget(from_, 1);
  values->addWidget(new QLabel(tr("to"), this));
  values->addWidget(to_, 1);
  auto* info = new QLabel(
      tr("Changes only the picture on the screen, for this project. Values outside the range get "
         "the first or the last colour."),
      this);
  info->setWordWrap(true);

  auto* layout = new QVBoxLayout(this);
  layout->addWidget(project_);
  layout->addWidget(automatic_);
  layout->addLayout(values);
  layout->addWidget(info);
  if (!note.isEmpty())
  {
    auto* note_label = new QLabel(note, this);
    note_label->setObjectName("range_note");
    note_label->setWordWrap(true);
    layout->addWidget(note_label);
  }
  layout->addWidget(buttons_);

  connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
  for (QRadioButton* button : {project_, automatic_, fixed_})
  {
    connect(button, &QRadioButton::toggled, this,
            [this](bool on)
            {
              if (on)
                OnEdited();
            });
  }
  for (QDoubleSpinBox* box : {from_, to_})
  {
    // Typing a value means that it is wanted
    connect(box, &QDoubleSpinBox::valueChanged, this,
            [this]()
            {
              if (fixed_->isChecked())
                OnEdited();
              else
                fixed_->setChecked(true);
            });
  }
}

RangeChoice DisplayRangeDialog::Choice() const
{
  if (fixed_->isChecked())
    return {RangeChoice::Mode::kFixed, from_->value(), to_->value()};
  return {automatic_->isChecked() ? RangeChoice::Mode::kAutomatic : RangeChoice::Mode::kProject};
}

bool DisplayRangeDialog::Valid() const
{
  return !fixed_->isChecked() || from_->value() < to_->value();
}

void DisplayRangeDialog::OnEdited()
{
  buttons_->button(QDialogButtonBox::Ok)->setEnabled(Valid());
  if (Valid())
    emit Changed();
}
