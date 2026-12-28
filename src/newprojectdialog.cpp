#include "newprojectdialog.h"

#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "projectcreator.h"

namespace
{

QLabel* NewErrorLabel(const QString& object_name)
{
  auto* label = new QLabel();
  label->setObjectName(object_name);
  label->setStyleSheet("QLabel { color: #c00000; }");
  label->setWordWrap(true);
  label->hide();
  return label;
}

}  // namespace

NewProjectDialog::NewProjectDialog(QWidget* parent) : QDialog(parent)
{
  setWindowTitle("New Project");
  setMinimumWidth(500);

  auto* layout = new QVBoxLayout(this);

  name_edit_ = new QLineEdit("MyDataset");
  name_edit_->setObjectName("projectNameEdit");
  name_error_ = NewErrorLabel("projectNameError");
  layout->addWidget(new QLabel("Project name:"));
  layout->addWidget(name_edit_);
  layout->addWidget(name_error_);

  location_edit_ = new QLineEdit();
  location_edit_->setObjectName("projectLocationEdit");
  location_edit_->setPlaceholderText("Select project location...");
  auto* browse_btn = new QPushButton("Browse...");
  connect(browse_btn, &QPushButton::clicked, this, &NewProjectDialog::BrowseLocation);
  auto* location_layout = new QHBoxLayout();
  location_layout->addWidget(location_edit_);
  location_layout->addWidget(browse_btn);
  location_error_ = NewErrorLabel("projectLocationError");
  layout->addWidget(new QLabel("Project location:"));
  layout->addLayout(location_layout);
  layout->addWidget(location_error_);

  connect(name_edit_, &QLineEdit::textEdited, name_error_, &QLabel::hide);
  connect(location_edit_, &QLineEdit::textEdited, location_error_, &QLabel::hide);

  layout->addSpacing(10);
  auto* button_layout = new QHBoxLayout();
  button_layout->addStretch();
  auto* create_btn = new QPushButton("Create");
  create_btn->setObjectName("createProjectButton");
  create_btn->setDefault(true);
  auto* cancel_btn = new QPushButton("Cancel");
  connect(create_btn, &QPushButton::clicked, this, &NewProjectDialog::accept);
  connect(cancel_btn, &QPushButton::clicked, this, &NewProjectDialog::reject);
  button_layout->addWidget(create_btn);
  button_layout->addWidget(cancel_btn);
  layout->addLayout(button_layout);
}

QString NewProjectDialog::Name() const
{
  return name_edit_->text().trimmed();
}

QString NewProjectDialog::Location() const
{
  return location_edit_->text().trimmed();
}

void NewProjectDialog::accept()
{
  name_error_->hide();
  location_error_->hide();
  const projectcreator::InputCheck check = projectcreator::CheckInput(Location(), Name());
  if (check.Ok())
  {
    QDialog::accept();
    return;
  }
  const bool location_field = check.field == projectcreator::InputField::kLocation;
  QLabel* error_label = location_field ? location_error_ : name_error_;
  QLineEdit* edit = location_field ? location_edit_ : name_edit_;
  error_label->setText(check.error);
  error_label->show();
  edit->setFocus();
}

void NewProjectDialog::BrowseLocation()
{
  const QString dir =
      QFileDialog::getExistingDirectory(this, "Select Project Location", QDir::homePath());
  if (!dir.isEmpty())
  {
    location_edit_->setText(dir);
    location_error_->hide();
  }
}
