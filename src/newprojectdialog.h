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
// each error is shown below the field it belongs to, both at once when both
// are wrong (PS-533). Editing a field hides its error; a new location also
// hides an "already exists" name error. Name() and Location() are trimmed.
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
  void LocationChanged();
  static void ShowError(QLabel* label, const QString& error);

  QLineEdit* name_edit_ = nullptr;
  QLineEdit* location_edit_ = nullptr;
  QLabel* name_error_ = nullptr;
  QLabel* location_error_ = nullptr;
  bool name_depends_on_location_ = false;  // name error is "already exists"
};

#endif  // NEWPROJECTDIALOG_H
