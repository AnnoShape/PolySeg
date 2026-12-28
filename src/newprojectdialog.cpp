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

  connect(name_edit_, &QLineEdit::textEdited, this, [this]() {
    name_error_->hide();
    name_depends_on_location_ = false;
  });
  connect(location_edit_, &QLineEdit::textEdited, this, &NewProjectDialog::LocationChanged);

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
  const projectcreator::InputCheck check = projectcreator::CheckInput(Location(), Name());
  if (check.Ok())
  {
    QDialog::accept();
    return;
  }
  name_depends_on_location_ = check.status == projectcreator::Status::kAlreadyExists;
  ShowError(name_error_, check.name_error);
  ShowError(location_error_, check.location_error);
  (check.name_error.isEmpty() ? location_edit_ : name_edit_)->setFocus();
}

void NewProjectDialog::ShowError(QLabel* label, const QString& error)
{
  label->setText(error);
  label->setVisible(!error.isEmpty());
}

void NewProjectDialog::LocationChanged()
{
  location_error_->hide();
  // "Already exists" is about the name in this location: a new location may resolve it.
  if (name_depends_on_location_)
  {
    name_error_->hide();
    name_depends_on_location_ = false;
  }
}

void NewProjectDialog::BrowseLocation()
{
  const QString dir =
      QFileDialog::getExistingDirectory(this, "Select Project Location", QDir::homePath());
  if (!dir.isEmpty())
  {
    location_edit_->setText(dir);
    LocationChanged();
  }
}
