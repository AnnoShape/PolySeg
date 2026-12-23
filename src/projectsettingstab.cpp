#include "projectsettingstab.h"

#include <QColorDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QToolTip>
#include <QVBoxLayout>

#include "classguidelines.h"
#include "projectconfig.h"
#include "ui_projectsettingstab.h"

namespace
{

constexpr int kThumbnailSize = 96;

// Configured key of the guideline window (Shortcuts settings, default F2).
QString GuidelineShortcutText()
{
  QSettings settings("PolySeg", "PolySeg");
  return settings.value("Shortcuts/Class Guideline", "F2").toString();
}

}  // namespace

ProjectSettingsTab::ProjectSettingsTab(ProjectConfig& config, const QString& project_dir,
                                       QWidget* parent)
    : BaseSettingsTab(parent),
      ui_(new Ui::ProjectSettingsTab),
      config_(config),
      project_dir_(project_dir)
{
  ui_->setupUi(this);

  // Configure table headers
  ui_->classes_table_->horizontalHeader()->setStretchLastSection(true);

  // Class buttons
  connect(ui_->add_class_button_, &QPushButton::clicked, this, &ProjectSettingsTab::OnAddClass);
  connect(ui_->edit_class_button_, &QPushButton::clicked, this, &ProjectSettingsTab::OnEditClass);
  connect(ui_->remove_class_button_, &QPushButton::clicked, this, &ProjectSettingsTab::OnRemoveClass);
  connect(ui_->move_up_button_, &QPushButton::clicked, this, &ProjectSettingsTab::OnMoveClassUp);
  connect(ui_->move_down_button_, &QPushButton::clicked, this, &ProjectSettingsTab::OnMoveClassDown);

  // Browse buttons
  connect(ui_->browse_images_button_, &QPushButton::clicked, this,
          &ProjectSettingsTab::OnBrowseImagesFolder);
  connect(ui_->browse_labels_button_, &QPushButton::clicked, this,
          &ProjectSettingsTab::OnBrowseLabelsFolder);

  SetupGuidelineGroup();
}

ProjectSettingsTab::~ProjectSettingsTab()
{
  delete ui_;
}

void ProjectSettingsTab::LoadFromConfig(const ProjectConfig& config)
{
  // Basic settings
  ui_->project_name_edit_->setText(config.GetProjectName());

  // Annotation type
  AnnotationType anno_type = config.GetAnnotationType();
  ui_->annotation_type_combo_->setCurrentIndex(static_cast<int>(anno_type));

  // Classes
  const auto& classes = config.GetClasses();
  ui_->classes_table_->setRowCount(classes.size());
  for (int i = 0; i < classes.size(); ++i)
  {
    const ProjectClass& pc = classes[i];

    // Index column
    QTableWidgetItem* index_item = new QTableWidgetItem(QString::number(pc.index));
    index_item->setTextAlignment(Qt::AlignCenter);
    ui_->classes_table_->setItem(i, 0, index_item);

    // Name column
    ui_->classes_table_->setItem(i, 1, new QTableWidgetItem(pc.name));

    // Color column
    QTableWidgetItem* color_item = new QTableWidgetItem("");
    color_item->setBackground(QBrush(pc.color));
    color_item->setFlags(color_item->flags() & ~Qt::ItemIsEditable);
    ui_->classes_table_->setItem(i, 2, color_item);
  }
  ui_->classes_table_->resizeColumnToContents(0);
  RefreshGuideline();

  // Custom folder paths (using defaults for now)
  ui_->images_folder_edit_->setText("images");
  ui_->labels_folder_edit_->setText("labels");
}

void ProjectSettingsTab::SaveToConfig(ProjectConfig& config)
{
  // Basic settings
  config.SetProjectName(ui_->project_name_edit_->text());

  // Annotation type
  int anno_idx = ui_->annotation_type_combo_->currentIndex();
  config.SetAnnotationType(static_cast<AnnotationType>(anno_idx));
}

void ProjectSettingsTab::OnAddClass()
{
  bool ok;
  QString name =
      QInputDialog::getText(this, "Add Class", "Class name:", QLineEdit::Normal, "", &ok);
  if (!ok || name.isEmpty())
    return;

  QColor color = QColorDialog::getColor(Qt::red, this, "Select Class Color");
  if (!color.isValid())
    return;

  config_.AddClass(name, color);
  LoadFromConfig(config_);  // Refresh UI
  emit classesChanged();
}

void ProjectSettingsTab::OnEditClass()
{
  int row = ui_->classes_table_->currentRow();
  if (row < 0)
  {
    QMessageBox::information(this, "Edit Class", "Please select a class first.");
    return;
  }

  const auto& classes = config_.GetClasses();
  if (row >= classes.size())
    return;

  int class_id = classes[row].id;
  ProjectClass* pc = config_.GetClass(class_id);
  if (!pc)
    return;

  bool ok;
  QString name =
      QInputDialog::getText(this, "Edit Class", "Class name:", QLineEdit::Normal, pc->name, &ok);
  if (!ok || name.isEmpty())
    return;

  QColor color = QColorDialog::getColor(pc->color, this, "Select Class Color");
  if (!color.isValid())
    return;

  config_.UpdateClass(class_id, name, color);
  LoadFromConfig(config_);  // Refresh UI
  ui_->classes_table_->selectRow(row);
  emit classesChanged();
}

void ProjectSettingsTab::OnRemoveClass()
{
  int row = ui_->classes_table_->currentRow();
  if (row < 0)
  {
    QMessageBox::information(this, "Remove Class", "Please select a class first.");
    return;
  }

  const auto& classes = config_.GetClasses();
  if (row >= classes.size())
    return;

  int class_id = classes[row].id;
  ProjectClass* pc = config_.GetClass(class_id);
  if (!pc)
    return;

  auto reply = QMessageBox::question(this, "Remove Class", "Remove class '" + pc->name + "'?",
                                      QMessageBox::Yes | QMessageBox::No);
  if (reply == QMessageBox::Yes)
  {
    config_.RemoveClass(class_id);
    config_.ReindexClasses();
    LoadFromConfig(config_);  // Refresh UI
    emit classesChanged();
  }
}

void ProjectSettingsTab::OnMoveClassUp()
{
  int row = ui_->classes_table_->currentRow();
  if (row <= 0)
    return;

  const auto& classes = config_.GetClasses();
  if (row >= classes.size())
    return;

  int class_id = classes[row].id;
  config_.MoveClass(class_id, -1);  // Move up
  LoadFromConfig(config_);          // Refresh UI
  ui_->classes_table_->selectRow(row - 1);
  emit classesChanged();
}

void ProjectSettingsTab::OnMoveClassDown()
{
  int row = ui_->classes_table_->currentRow();
  const auto& classes = config_.GetClasses();

  if (row < 0 || row >= classes.size() - 1)
    return;

  int class_id = classes[row].id;
  config_.MoveClass(class_id, 1);  // Move down
  LoadFromConfig(config_);         // Refresh UI
  ui_->classes_table_->selectRow(row + 1);
  emit classesChanged();
}

void ProjectSettingsTab::OnBrowseImagesFolder()
{
  QString dir = QFileDialog::getExistingDirectory(this, "Select Images Folder");
  if (!dir.isEmpty())
    ui_->images_folder_edit_->setText(dir);
}

void ProjectSettingsTab::OnBrowseLabelsFolder()
{
  QString dir = QFileDialog::getExistingDirectory(this, "Select Labels Folder");
  if (!dir.isEmpty())
    ui_->labels_folder_edit_->setText(dir);
}

void ProjectSettingsTab::SetupGuidelineGroup()
{
  guideline_group_ = new QGroupBox("Class Guideline", this);
  auto* layout = new QVBoxLayout(guideline_group_);

  auto* info = new QLabel(
      QString("Describe what counts as the selected class and where its boundary is. Up to %1 "
              "example images are copied into the project's %2/ folder. Press %3 while "
              "annotating to show the guideline of the current class; hover a class name "
              "above to preview it.")
          .arg(classguidelines::kMaxExampleImages)
          .arg(classguidelines::kGuidelinesFolder)
          .arg(GuidelineShortcutText()),
      guideline_group_);
  info->setTextFormat(Qt::PlainText);
  info->setStyleSheet("color: gray; font-size: 10px;");
  info->setWordWrap(true);
  layout->addWidget(info);

  description_edit_ = new QPlainTextEdit(guideline_group_);
  description_edit_->setObjectName("guideline_description_edit_");
  description_edit_->setPlaceholderText("Definition of the class, boundary rules, exceptions...");
  description_edit_->setMaximumHeight(100);
  layout->addWidget(description_edit_);

  example_list_ = new QListWidget(guideline_group_);
  example_list_->setObjectName("guideline_example_list_");
  example_list_->setViewMode(QListView::IconMode);
  example_list_->setIconSize(QSize(kThumbnailSize, kThumbnailSize));
  example_list_->setResizeMode(QListView::Adjust);
  example_list_->setMovement(QListView::Static);
  example_list_->setFixedHeight(kThumbnailSize + 40);
  layout->addWidget(example_list_);

  auto* buttons = new QHBoxLayout();
  buttons->addStretch();
  add_example_button_ = new QPushButton("Add Images...", guideline_group_);
  remove_example_button_ = new QPushButton("Remove Image", guideline_group_);
  add_example_button_->setObjectName("guideline_add_button_");
  remove_example_button_->setObjectName("guideline_remove_button_");
  buttons->addWidget(add_example_button_);
  buttons->addWidget(remove_example_button_);
  layout->addLayout(buttons);

  ui_->content_layout_->insertWidget(ui_->content_layout_->indexOf(ui_->classes_group_) + 1,
                                     guideline_group_);

  // Class name tooltips are built on hover: they decode the example images.
  ui_->classes_table_->viewport()->installEventFilter(this);
  connect(ui_->classes_table_, &QTableWidget::itemSelectionChanged, this,
          &ProjectSettingsTab::OnClassRowChanged);
  connect(description_edit_, &QPlainTextEdit::textChanged, this,
          [this]() { SetGuidelineDescription(description_edit_->toPlainText()); });
  connect(add_example_button_, &QPushButton::clicked, this,
          &ProjectSettingsTab::OnAddExampleImages);
  connect(remove_example_button_, &QPushButton::clicked, this,
          &ProjectSettingsTab::OnRemoveExampleImage);
  connect(example_list_, &QListWidget::itemSelectionChanged, this,
          [this]()
          {
            remove_example_button_->setEnabled(SelectedClass() != nullptr &&
                                               example_list_->currentRow() >= 0);
          });

  RefreshGuideline();
}

QString ProjectSettingsTab::ClassTooltip(int row) const
{
  const auto& classes = config_.GetClasses();
  if (row < 0 || row >= classes.size())
    return {};
  const ProjectClass& pc = classes[row];
  return classguidelines::BuildGuidelineHtml(
      pc.name, pc.description,
      classguidelines::ResolveExampleImages(project_dir_, pc.example_images),
      classguidelines::kTooltipImageWidth);
}

bool ProjectSettingsTab::eventFilter(QObject* obj, QEvent* event)
{
  if (event->type() == QEvent::ToolTip && obj == ui_->classes_table_->viewport())
  {
    auto* help = static_cast<QHelpEvent*>(event);
    const QModelIndex index = ui_->classes_table_->indexAt(help->pos());
    if (index.isValid() && index.column() == 1)
    {
      QToolTip::showText(help->globalPos(), ClassTooltip(index.row()),
                         ui_->classes_table_->viewport(), ui_->classes_table_->visualRect(index));
      return true;
    }
  }
  return BaseSettingsTab::eventFilter(obj, event);
}

ProjectClass* ProjectSettingsTab::SelectedClass()
{
  const int row = ui_->classes_table_->currentRow();
  const auto& classes = config_.GetClasses();
  if (row < 0 || row >= classes.size())
    return nullptr;
  return config_.GetClass(classes[row].id);
}

void ProjectSettingsTab::SelectClassRow(int row)
{
  ui_->classes_table_->selectRow(row);
  ui_->classes_table_->setCurrentCell(row, 1);
  RefreshGuideline();
}

void ProjectSettingsTab::OnClassRowChanged()
{
  RefreshGuideline();
}

void ProjectSettingsTab::RefreshGuideline()
{
  if (guideline_group_ == nullptr)
    return;

  const ProjectClass* pc = SelectedClass();
  guideline_group_->setTitle(pc ? "Class Guideline: " + pc->name : "Class Guideline");

  {
    // Loading the text must not write it back into the config.
    const QSignalBlocker blocker(description_edit_);
    description_edit_->setPlainText(pc ? pc->description : QString());
  }
  description_edit_->setEnabled(pc != nullptr);

  example_list_->clear();
  if (pc != nullptr)
  {
    for (const QString& relative : pc->example_images)
    {
      const QString path = classguidelines::ResolveExampleImage(project_dir_, relative);
      auto* item = new QListWidgetItem(QFileInfo(relative).fileName(), example_list_);
      // Rich text with the path escaped: a hand-edited entry must not inject markup.
      item->setToolTip("<p>" + relative.toHtmlEscaped() +
                       (path.isEmpty() ? " (missing or outside the project)" : "") + "</p>");
      QPixmap pixmap(path);
      if (!pixmap.isNull())
      {
        item->setIcon(QIcon(pixmap.scaled(kThumbnailSize, kThumbnailSize, Qt::KeepAspectRatio,
                                          Qt::SmoothTransformation)));
      }
    }
  }

  // Images can only be copied into a project that exists on disk.
  add_example_button_->setEnabled(pc != nullptr && !project_dir_.isEmpty() &&
                                  pc->example_images.size() < classguidelines::kMaxExampleImages);
  remove_example_button_->setEnabled(pc != nullptr && example_list_->currentRow() >= 0);
}

void ProjectSettingsTab::SetGuidelineDescription(const QString& description)
{
  ProjectClass* pc = SelectedClass();
  if (pc == nullptr || pc->description == description)
    return;
  pc->description = description;
}

QStringList ProjectSettingsTab::AddExampleImages(const QStringList& paths)
{
  QStringList errors;
  ProjectClass* pc = SelectedClass();
  if (pc == nullptr || project_dir_.isEmpty())
  {
    errors.append("Select a class of a saved project first.");
    return errors;
  }

  for (const QString& path : paths)
  {
    if (pc->example_images.size() >= classguidelines::kMaxExampleImages)
    {
      errors.append(QString("Limit of %1 example images reached; %2 not added.")
                        .arg(classguidelines::kMaxExampleImages)
                        .arg(QFileInfo(path).fileName()));
      continue;
    }
    QString relative;
    QString error;
    if (!classguidelines::ImportExampleImage(project_dir_, pc->id, path, &relative, &error))
    {
      errors.append(error);
      continue;
    }
    if (!pc->example_images.contains(relative))
      pc->example_images.append(relative);
  }

  // Only the guideline widgets: LoadFromConfig would reset unsaved edits in
  // the other fields of this tab.
  RefreshGuideline();
  return errors;
}

void ProjectSettingsTab::RemoveExampleImage(int index)
{
  ProjectClass* pc = SelectedClass();
  if (pc == nullptr || index < 0 || index >= pc->example_images.size())
    return;
  // Only the reference is removed. The copied file stays in the project folder:
  // the dialog can still be cancelled, and the image may be a project image
  // that was referenced in place.
  pc->example_images.removeAt(index);
  RefreshGuideline();
}

void ProjectSettingsTab::OnAddExampleImages()
{
  const QStringList paths =
      QFileDialog::getOpenFileNames(this, "Add Example Images", QString(),
                                    "Images (*.png *.jpg *.jpeg *.bmp *.gif *.tif *.tiff *.webp)");
  if (paths.isEmpty())
    return;

  const QStringList errors = AddExampleImages(paths);
  if (!errors.isEmpty())
  {
    // Plain text: the messages contain file names.
    QMessageBox box(QMessageBox::Warning, "Add Example Images", errors.join("\n"), QMessageBox::Ok,
                    this);
    box.setTextFormat(Qt::PlainText);
    box.exec();
  }
}

void ProjectSettingsTab::OnRemoveExampleImage()
{
  RemoveExampleImage(example_list_->currentRow());
}
