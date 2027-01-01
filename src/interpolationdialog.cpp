#include "interpolationdialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <utility>

InterpolationDialog::InterpolationDialog(labelinterpolation::Request request, QWidget* parent)
    : QDialog(parent), request_(std::move(request))
{
  setWindowTitle("Interpolate Between Images");
  const int count = static_cast<int>(request_.images.size());

  auto* info = new QLabel(
      "Every image of the range that has a label is a key frame. The images between two key "
      "frames get the polygons in between, for review. Labels you saved are not changed.",
      this);
  info->setWordWrap(true);

  const auto make_spin = [this, count](const char* name, int index)
  {
    auto* spin = new QSpinBox(this);
    spin->setObjectName(name);
    spin->setRange(1, count);
    spin->setValue(index + 1);
    spin->setKeyboardTracking(false);
    connect(spin, &QSpinBox::valueChanged, this, &InterpolationDialog::UpdateSummary);
    return spin;
  };
  first_ = make_spin("interpolationFirst", request_.first);
  last_ = make_spin("interpolationLast", request_.last);
  first_name_ = new QLabel(this);
  last_name_ = new QLabel(this);
  for (QLabel* label : {first_name_, last_name_})
  {
    label->setTextFormat(Qt::PlainText);
  }
  auto* all_button = new QPushButton("All Images", this);
  all_button->setObjectName("interpolationAll");
  connect(all_button, &QPushButton::clicked, this,
          [this, count]()
          {
            const QSignalBlocker blocker(first_);
            const QSignalBlocker last_blocker(last_);
            first_->setValue(1);
            last_->setValue(count);
            UpdateSummary();
          });

  auto* grid = new QGridLayout();
  grid->addWidget(new QLabel("From image:", this), 0, 0);
  grid->addWidget(first_, 0, 1);
  grid->addWidget(first_name_, 0, 2);
  grid->addWidget(new QLabel("To image:", this), 1, 0);
  grid->addWidget(last_, 1, 1);
  grid->addWidget(last_name_, 1, 2);
  grid->addWidget(all_button, 2, 1);
  grid->setColumnStretch(2, 1);

  replace_ = new QCheckBox("Replace polygons that are waiting for review", this);
  replace_->setObjectName("interpolationReplace");
  replace_->setToolTip("AI detections and earlier interpolations that were not approved yet");
  connect(replace_, &QCheckBox::toggled, this, &InterpolationDialog::UpdateSummary);

  summary_ = new QLabel(this);
  summary_->setObjectName("interpolationSummary");
  summary_->setTextFormat(Qt::PlainText);
  summary_->setWordWrap(true);
  summary_->setMinimumHeight(summary_->fontMetrics().lineSpacing() * 5);
  summary_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
  create_button_ = buttons->addButton("Create Polygons", QDialogButtonBox::AcceptRole);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

  auto* layout = new QVBoxLayout(this);
  layout->addWidget(info);
  layout->addLayout(grid);
  layout->addWidget(replace_);
  layout->addWidget(summary_);
  layout->addStretch();
  layout->addWidget(buttons);
  setMinimumWidth(460);

  UpdateSummary();
}

void InterpolationDialog::UpdateSummary()
{
  request_.first = first_->value() - 1;
  request_.last = last_->value() - 1;
  request_.replace_pending = replace_->isChecked();
  first_name_->setText(request_.images.value(request_.first));
  last_name_->setText(request_.images.value(request_.last));

  const labelinterpolation::Result preview = labelinterpolation::Preview(request_);
  create_button_->setEnabled(preview.written > 0);
  summary_->setText(DescribeInterpolation(preview, false));
}

QString DescribeInterpolation(const labelinterpolation::Result& result, bool finished)
{
  const auto count = [](int n, const QString& noun)
  { return QString("%1 %2%3").arg(n).arg(noun, n == 1 ? "" : "s"); };

  QStringList lines;
  if (result.key_frames < 2)
  {
    lines << "The range needs at least two images with a label.";
  }
  else if (result.written == 0)
  {
    lines << QString("No image %1 polygons.").arg(finished ? "got" : "would get");
  }
  else
  {
    lines << QString("%1 %2 %3 between %4.")
                 .arg(count(result.written, "image"),
                      finished ? "got" : (result.written == 1 ? "gets" : "get"),
                      count(result.polygons, "polygon"), count(result.key_frames, "key frame"));
  }
  if (result.kept_pending > 0)
  {
    lines << QString("%1 already waiting for review: left as is.")
                 .arg(count(result.kept_pending, "image"));
  }
  if (result.without_object > 0)
  {
    lines << QString("%1 between key frames without a common object: skipped.")
                 .arg(count(result.without_object, "image"));
  }
  if (result.unmatched > 0)
  {
    lines << QString(
                 "%1 of key frames without a counterpart (class, holes and parts) in the "
                 "next one: not interpolated.")
                 .arg(count(result.unmatched, "polygon"));
  }
  for (const QString& error : result.errors.mid(0, 3))
  {
    lines << error;
  }
  if (result.errors.size() > 3)
  {
    lines << QString("...and %1 more problems.").arg(result.errors.size() - 3);
  }
  return lines.join('\n');
}
