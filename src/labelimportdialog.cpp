#include "labelimportdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "datasetimporter.h"

LabelImportDialog::LabelImportDialog(const ImportedDataset& dataset,
                                     const QVector<ProjectClass>& classes, int labeled_images,
                                     QWidget* parent)
    : QDialog(parent)
{
  setWindowTitle("Import Labels");
  auto* layout = new QVBoxLayout(this);
  auto* summary = new QLabel(QString("The dataset has %1 polygons in %2 images. Choose the project "
                                     "class for each of its classes:")
                                 .arg(dataset.ObjectCount())
                                 .arg(dataset.images.size()));
  summary->setWordWrap(true);
  layout->addWidget(summary);

  table_ = new QTableWidget(static_cast<int>(dataset.classes.size()), 3);
  table_->setObjectName("class_table");
  table_->setHorizontalHeaderLabels({"Dataset class", "Polygons", "Import as"});
  table_->verticalHeader()->hide();
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table_->setSelectionMode(QAbstractItemView::NoSelection);
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  for (int row = 0; row < table_->rowCount(); ++row)
  {
    const ImportedClass& source = dataset.classes[row];
    Mapping mapping;
    mapping.source_class = source.id;
    mapping.name = source.name.trimmed();
    if (mapping.name.isEmpty())
      mapping.name = QString("class_%1").arg(source.id);
    sources_.append(mapping);

    table_->setItem(row, 0, new QTableWidgetItem(mapping.name));
    table_->setItem(row, 1, new QTableWidgetItem(QString::number(source.object_count)));
    auto* target = new QComboBox;
    target->addItem(QString("New class \"%1\"").arg(mapping.name), kCreateClass);
    target->addItem("Do not import", kSkipClass);
    int preset = 0;
    for (const ProjectClass& cls : classes)
    {
      // An exact match wins over one that differs in case only
      if (cls.name == mapping.name ||
          (preset == 0 && cls.name.compare(mapping.name, Qt::CaseInsensitive) == 0))
        preset = target->count();
      target->addItem(cls.name, cls.id);
    }
    // COCO lists categories no annotation uses: do not fill the project with them
    if (preset == 0 && source.object_count == 0)
      preset = 1;
    target->setCurrentIndex(preset);
    table_->setCellWidget(row, 2, target);
  }
  layout->addWidget(table_);

  replace_existing_ = new QCheckBox(
      QString("Replace the labels of %1 images that already have some (a copy is kept in "
              "labels/*.txt.bak)")
          .arg(labeled_images));
  replace_existing_->setObjectName("replace_existing");
  replace_existing_->setVisible(labeled_images > 0);
  layout->addWidget(replace_existing_);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
  buttons->button(QDialogButtonBox::Ok)->setText("Import");
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  layout->addWidget(buttons);
  resize(620, 420);
}

QVector<LabelImportDialog::Mapping> LabelImportDialog::Mappings() const
{
  QVector<Mapping> mappings = sources_;
  for (int row = 0; row < mappings.size(); ++row)
  {
    if (const auto* target = qobject_cast<QComboBox*>(table_->cellWidget(row, 2)))
      mappings[row].target = target->currentData().toInt();
  }
  return mappings;
}

bool LabelImportDialog::ReplaceExisting() const
{
  return replace_existing_->isChecked();
}
