#ifndef NEWPROJECTDIALOG_H
#define NEWPROJECTDIALOG_H

#include <QDialog>
#include <QString>

class QLabel;
class QLineEdit;

// New Project dialog: project name and location.
//
// Create validates both with projectcreator::CheckInput before the dialog
// closes. On invalid input the dialog stays open with the typed values and
// the error is shown below the field it belongs to (PS-533); editing that
// field hides the error again. Name() and Location() are trimmed.
class NewProjectDialog : public QDialog
{
  Q_OBJECT

 public:
  explicit NewProjectDialog(QWidget* parent = nullptr);

  QString Name() const;
  QString Location() const;

 public slots:
  void accept() override;

 private:
  void BrowseLocation();

  QLineEdit* name_edit_ = nullptr;
  QLineEdit* location_edit_ = nullptr;
  QLabel* name_error_ = nullptr;
  QLabel* location_error_ = nullptr;
};

#endif  // NEWPROJECTDIALOG_H
