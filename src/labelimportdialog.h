#ifndef LABELIMPORTDIALOG_H
#define LABELIMPORTDIALOG_H

#include <QDialog>
#include <QString>
#include <QVector>

#include "projectconfig.h"

class QCheckBox;
class QTableWidget;
struct ImportedDataset;

// File > Import Labels: which project class each class of the dataset becomes, and whether
// existing labels are replaced. Changes nothing itself.
class LabelImportDialog : public QDialog
{
  Q_OBJECT

 public:
  // Targets that are not a project class id.
  static constexpr int kSkipClass = -1;
  static constexpr int kCreateClass = -2;

  struct Mapping
  {
    int source_class = -1;  // ImportedClass::id
    QString name;           // name in the dataset, also of a new class
    int target = kSkipClass;
  };

  // A class with the name of a project class (upper and lower case alike) is preset to that
  // class, any other to a new class. `labeled_images`: matching images that have labels.
  LabelImportDialog(const ImportedDataset& dataset, const QVector<ProjectClass>& classes,
                    int labeled_images, QWidget* parent = nullptr);

  QVector<Mapping> Mappings() const;
  bool ReplaceExisting() const;

 private:
  QVector<Mapping> sources_;  // targets are read from the table
  QTableWidget* table_;
  QCheckBox* replace_existing_;
};

#endif  // LABELIMPORTDIALOG_H
