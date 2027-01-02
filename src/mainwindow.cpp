#include "mainwindow.h"

#include <segcore/geometry.h>
#include <segcore/rings.h>

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QBrush>
#include <QBuffer>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QIcon>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTextEdit>
#include <QTimer>
#include <QToolTip>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
#include <utility>

#include "aipluginmanager.h"
#include "batchreport.h"
#include "classguidelinewindow.h"
#include "classlookup.h"
#include "datafileimport.h"
#include "datasetexporter.h"
#include "datasetexportrequest.h"
#include "datasetimporter.h"
#include "displaypalette.h"
#include "edgeassistdialogs.h"
#include "edgelevelbar.h"
#include "filestamp.h"
#include "imageextensions.h"
#include "imagelistdock.h"
#include "imagelistmodel.h"
#include "imagenavigator.h"
#include "imageremoval.h"
#include "imageresume.h"
#include "importedimagename.h"
#include "interpolationdialog.h"
#include "labelimportdialog.h"
#include "labelinterpolation.h"
#include "labelstore.h"
#include "logger.h"
#include "metadataimporter.h"
#include "metadataimportsettingsdialog.h"
#include "navigationkeys.h"
#include "newprojectdialog.h"
#include "objectlist.h"
#include "pluginwizard.h"
#include "polygoncanvas.h"
#include "projectcreator.h"
#include "rawdata.h"
#include "settingsdialog.h"
#include "shortcuthelp.h"
#include "shortcutssettingstab.h"
#include "ui_mainwindow.h"
#include "viewfiltersummary.h"

namespace
{

// What Add Images writes to images/ for `source_path`: the file itself, or with the project
// crop the cropped image encoded as the copy is saved (QImage::save picks the format from the
// suffix). Empty when the file cannot be read or the crop does not fit (it is not added then).
QByteArray AddedImageContent(const QString& source_path, bool crop_enabled, const CropConfig& crop)
{
  QFile file(source_path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return QByteArray();
  }
  const QByteArray bytes = file.readAll();
  if (!crop_enabled)
  {
    return bytes;
  }
  const QImage image = QImage::fromData(bytes);
  if (image.isNull())
  {
    return bytes;  // copied uncropped, like AddImageFiles does
  }
  QImage cropped;
  QString error;
  if (!datafileimport::ApplyProjectCrop(image, crop, &cropped, &error))
  {
    return QByteArray();
  }
  QBuffer buffer;
  buffer.open(QIODevice::WriteOnly);
  const QByteArray format = QFileInfo(source_path).suffix().toLower().toLatin1();
  return cropped.save(&buffer, format.constData()) ? buffer.data() : QByteArray();
}

// True when the file at `path` holds exactly `content` (never for empty content).
bool FileHasContent(const QString& path, const QByteArray& content)
{
  if (content.isEmpty() || QFileInfo(path).size() != content.size())
  {
    return false;
  }
  QFile file(path);
  return file.open(QIODevice::ReadOnly) && file.readAll() == content;
}

}  // namespace

MainWindow::MainWindow(QWidget* parent, bool load_last_project)
    : QMainWindow(parent),
      ui(new Ui::MainWindow),
      current_image_index_(-1),
      current_class_id_(-1),
      status_left_(nullptr),
      status_center_(nullptr),
      status_right_(nullptr),
      ai_plugin_manager_(nullptr)
{
  ui->setupUi(this);

  // Initialize AI Plugin Manager
  ai_plugin_manager_ = new AIPluginManager(this);
  ai_plugin_manager_->SetProjectConfig(&project_config_);
  ai_plugin_manager_->SetCanvas(ui->label);
  ai_plugin_manager_->SetStatusBar(statusBar());

  // Connect AI Plugin Manager signals
  connect(ai_plugin_manager_, &AIPluginManager::StatusMessage, this,
          [this](const QString& msg, int timeout) { statusBar()->showMessage(msg, timeout); });
  // A plugin may auto-create classes: draw them with their own color, not the fallback
  connect(ai_plugin_manager_, &AIPluginManager::ClassesUpdated, this,
          [this]()
          {
            ui->label->SetClassColors(BuildClassColorTable());
            ui->label->update();
            UpdateStatusBar();
          });
  connect(ai_plugin_manager_, &AIPluginManager::BatchProgress, this,
          &MainWindow::ShowBatchProgress);
  connect(ai_plugin_manager_, &AIPluginManager::BatchFinished, this, &MainWindow::ShowBatchReport);
  // A batch may write a .meta for the current image
  connect(ai_plugin_manager_, &AIPluginManager::BatchProgress, this,
          &MainWindow::UpdateReviewActions);
  connect(ai_plugin_manager_, &AIPluginManager::BatchFinished, this,
          &MainWindow::UpdateReviewActions);
  ai_plugin_manager_->SetCurrentImageSource([this]() { return current_image_path_; });

  // Setup status bar
  status_left_ = new QLabel(this);
  status_center_ = new QLabel(this);
  status_right_ = new QLabel(this);

  statusBar()->addWidget(status_left_, 1);
  statusBar()->addWidget(status_center_, 2);
  statusBar()->addWidget(status_right_, 1);

  // Lasting indicator of a serve auto-detect, which runs in the background; its button cancels
  // it without taking the keyboard focus from the canvas
  auto_detect_indicator_ = new QWidget(this);
  auto* indicator_layout = new QHBoxLayout(auto_detect_indicator_);
  indicator_layout->setContentsMargins(0, 0, 0, 0);
  indicator_layout->addWidget(new QLabel("Auto-detect running...", auto_detect_indicator_));
  auto* auto_detect_cancel = new QPushButton("Cancel", auto_detect_indicator_);
  auto_detect_cancel->setObjectName("autoDetectCancelButton");
  auto_detect_cancel->setFocusPolicy(Qt::NoFocus);
  indicator_layout->addWidget(auto_detect_cancel);
  statusBar()->addPermanentWidget(auto_detect_indicator_);
  auto_detect_indicator_->hide();
  connect(auto_detect_cancel, &QPushButton::clicked, this,
          [this]()
          {
            if (ai_plugin_manager_->IsAutoDetectRunning())
            {
              ai_plugin_manager_->CancelBatch();
            }
          });
  connect(ai_plugin_manager_, &AIPluginManager::AutoDetectRunning, auto_detect_indicator_,
          &QWidget::setVisible);

  // The same for a training, which may run for hours; Stop asks first
  training_indicator_ = new QWidget(this);
  auto* training_layout = new QHBoxLayout(training_indicator_);
  training_layout->setContentsMargins(0, 0, 0, 0);
  training_layout->addWidget(new QLabel("Training running...", training_indicator_));
  auto* training_stop = new QPushButton("Stop", training_indicator_);
  training_stop->setObjectName("trainingStopButton");
  training_stop->setFocusPolicy(Qt::NoFocus);
  training_layout->addWidget(training_stop);
  statusBar()->addPermanentWidget(training_indicator_);
  training_indicator_->hide();
  connect(training_stop, &QPushButton::clicked, this, &MainWindow::StopTraining);
  connect(ai_plugin_manager_, &AIPluginManager::TrainingRunning, training_indicator_,
          &QWidget::setVisible);
  connect(ai_plugin_manager_, &AIPluginManager::TrainingRunning, ui->actionStopTraining,
          &QAction::setEnabled);

  status_left_->setText("Ready");
  status_center_->setText("No project loaded");
  status_right_->setText("No class selected");

  // Setup recent projects menu
  recent_projects_menu_ = new QMenu("Recent Projects", this);
  ui->menuFile->insertMenu(ui->actionOpenProject, recent_projects_menu_);
  ui->menuFile->insertSeparator(ui->actionOpenProject);
  UpdateRecentProjectsMenu();

  connect(ui->actionNewProject, &QAction::triggered, this, &MainWindow::CreateNewProject);
  connect(ui->actionOpenProject, &QAction::triggered, this, &MainWindow::OpenProject);
  connect(ui->actionOpenProjectFile, &QAction::triggered, this, &MainWindow::OpenProjectFile);
  connect(ui->actionRefreshProject, &QAction::triggered, this, &MainWindow::RefreshProject);
  connect(ui->actionAddImages, &QAction::triggered, this, &MainWindow::AddImagesToProject);
  connect(ui->actionImportDataAsImage, &QAction::triggered, this, &MainWindow::ImportDataAsImage);
  connect(ui->actionSave, &QAction::triggered, this, &MainWindow::Save);
  connect(ui->actionExportDataset, &QAction::triggered, this, &MainWindow::ExportDataset);
  connect(ui->actionImportCoco, &QAction::triggered, this, &MainWindow::ImportCocoLabels);
  connect(ui->actionImportYolo, &QAction::triggered, this, &MainWindow::ImportYoloLabels);
  connect(ui->actionImportLabelMe, &QAction::triggered, this, &MainWindow::ImportLabelMeLabels);
  connect(ui->actionRemoveImage, &QAction::triggered, this,
          &MainWindow::RemoveCurrentImageFromProject);
  connect(ui->actionExit, &QAction::triggered, this, &QMainWindow::close);

  connect(ui->actionZoomIn, &QAction::triggered, this, &MainWindow::Increase);
  connect(ui->actionZoomOut, &QAction::triggered, this, &MainWindow::Decrease);
  connect(ui->actionResetZoom, &QAction::triggered, this, &MainWindow::ResetZoom);
  connect(ui->actionFitToWindow, &QAction::triggered, ui->label, &PolygonCanvas::FitToWindow);
  connect(ui->label, &PolygonCanvas::ZoomChanged, this, [this](double scale) {
    statusBar()->showMessage(tr("Zoom %1%").arg(qRound(scale * 100.0)), 2000);
  });

  // Polygon display toggles
  connect(ui->actionHidePolygons, &QAction::toggled, ui->label, &PolygonCanvas::SetPolygonsHidden);
  connect(ui->actionFillPolygons, &QAction::toggled, ui->label, &PolygonCanvas::SetFillPolygons);
  connect(ui->actionOutlinesOnly, &QAction::toggled, ui->label, &PolygonCanvas::SetOutlinesOnly);
  connect(ui->actionCurrentClassOnly, &QAction::toggled, ui->label,
          &PolygonCanvas::SetCurrentClassOnly);
  connect(ui->actionFillOpacity, &QAction::triggered, this, &MainWindow::ChangeFillOpacity);
  // Filters that hide annotations stay visible in the status bar, so an image never looks
  // unannotated (or Undo/Delete never act on unseen polygons) without a cue
  view_filter_label_ = new QLabel(this);
  view_filter_label_->setStyleSheet("QLabel { color: #d08000; font-weight: bold; }");
  statusBar()->addPermanentWidget(view_filter_label_);
  for (QAction* action :
       {ui->actionHidePolygons, ui->actionCurrentClassOnly, ui->actionOutlinesOnly})
  {
    connect(action, &QAction::toggled, this, &MainWindow::UpdateViewFilterIndicator);
  }
  UpdateViewFilterIndicator();
  ui->label->SetFillOpacity(
      QSettings("PolySeg", "PolySeg").value("View/fillOpacity", ui->label->GetFillOpacity())
          .toDouble());

  display_palette_menu_ = new DisplayPaletteMenu(ui->menuColours, this);
  connect(display_palette_menu_, &DisplayPaletteMenu::PaletteChanged, this,
          &MainWindow::UpdateDisplayColours);

  connect(ui->actionSnapToEdges, &QAction::toggled, ui->label,
          &PolygonCanvas::SetSnapToEdges);
  connect(ui->actionEdgeMapOnly, &QAction::toggled, ui->label,
          &PolygonCanvas::SetEdgeMapOnly);

  // Edge assist (all modes off by default)
  connect(ui->actionShowIsotherms, &QAction::toggled, ui->label,
          &PolygonCanvas::SetIsothermsVisible);
  connect(ui->actionShowEdges, &QAction::toggled, ui->label, &PolygonCanvas::SetEdgesVisible);
  connect(ui->actionGradientSnap, &QAction::toggled, ui->label,
          &PolygonCanvas::SetGradientSnapEnabled);
  connect(ui->actionLiveWire, &QAction::toggled, ui->label, &PolygonCanvas::SetLiveWireEnabled);
  connect(ui->actionSnapToPolygons, &QAction::toggled, ui->label,
          &PolygonCanvas::SetSnapToPolygons);
  connect(ui->actionMoveSharedPoints, &QAction::toggled, ui->label,
          &PolygonCanvas::SetMoveSharedPoints);
  connect(ui->actionValueWand, &QAction::toggled, ui->label, &PolygonCanvas::SetValueWand);
  connect(ui->label, &PolygonCanvas::ValueWandChanged, ui->actionValueWand, &QAction::setChecked);
  connect(ui->actionSimplifyPolygon, &QAction::triggered, this,
          [this]() { SimplifyPolygons(true); });
  connect(ui->actionSimplifyAllPolygons, &QAction::triggered, this,
          [this]() { SimplifyPolygons(false); });
  connect(ui->actionFitSelectedToEdges, &QAction::triggered, this,
          [this]() { FitPolygonsToEdges(true); });
  connect(ui->actionFitAllToEdges, &QAction::triggered, this,
          [this]() { FitPolygonsToEdges(false); });
  connect(ui->actionEdgeAssistSettings, &QAction::triggered, this,
          &MainWindow::ShowEdgeAssistSettings);
  connect(ui->actionTemperatureStatistics, &QAction::triggered, this,
          &MainWindow::ShowTemperatureStatistics);
  SetupEdgeLevelBar();
  ui->label->SetEdgeAssistSettings(EdgeAssistSettings::Load());
  connect(ui->label, &PolygonCanvas::EdgeAssistMessage, this,
          [this](const QString& msg) { statusBar()->showMessage(msg, 4000); });
  auto* polygon_temperature_label = new QLabel(this);
  polygon_temperature_label->setObjectName("polygon_temperature_label");
  polygon_temperature_label->setToolTip(
      "Temperatures or pixel values of the polygon under the cursor, or of the selected polygon.\n"
      "delta-T, delta: mean of the polygon minus mean of its background ring (Selection Assistant "
      "Settings).");
  // The unit of pixel values is text from the project file
  polygon_temperature_label->setTextFormat(Qt::PlainText);
  statusBar()->addPermanentWidget(polygon_temperature_label);
  connect(ui->label, &PolygonCanvas::PolygonTemperatureChanged, polygon_temperature_label,
          &QLabel::setText);
  // Cursor temperature goes to a permanent label, so it never overwrites status messages
  cursor_temperature_label_ = new QLabel(this);
  cursor_temperature_label_->setObjectName("cursor_temperature_label");
  cursor_temperature_label_->setTextFormat(Qt::PlainText);
  statusBar()->addPermanentWidget(cursor_temperature_label_);
  connect(ui->label, &PolygonCanvas::CursorTemperatureChanged, cursor_temperature_label_,
          &QLabel::setText);

  // Class cycling. The actions carry the configurable keys (default Tab / Shift+Tab) and are
  // live only while the canvas has focus: a window-wide Tab would take focus navigation away
  // from the docks and fields of the main window.
  for (QAction* action : {ui->actionNextClass, ui->actionPreviousClass})
  {
    action->setShortcutContext(Qt::WidgetShortcut);
    ui->label->addAction(action);
  }
  connect(ui->actionNextClass, &QAction::triggered, this, &MainWindow::NextClass);
  connect(ui->actionPreviousClass, &QAction::triggered, this, &MainWindow::PreviousClass);

  // Edit menu
  connect(ui->actionUndo, &QAction::triggered, this, &MainWindow::Undo);
  connect(ui->actionRedo, &QAction::triggered, this, &MainWindow::Redo);
  connect(ui->actionCopy, &QAction::triggered, this, &MainWindow::CopyPolygon);
  connect(ui->actionPaste, &QAction::triggered, this, &MainWindow::PastePolygon);
  connect(ui->actionDelete, &QAction::triggered, [this]() { ui->label->DeleteSelectedPolygon(); });
  connect(ui->actionChangeSelectedClass, &QAction::triggered, this,
          &MainWindow::ChangeSelectedClassToCurrent);
  connect(ui->actionJoinPolygons, &QAction::triggered, ui->label, &PolygonCanvas::StartJoin);
  connect(ui->actionSplitPolygon, &QAction::triggered, ui->label,
          &PolygonCanvas::SplitSelectedPolygon);

  // Connect polygon canvas signal to auto-save and status update
  connect(ui->label, &PolygonCanvas::PolygonsChanged, this, &MainWindow::AutoSaveCurrentImage);
  connect(ui->label, &PolygonCanvas::PolygonsChanged, this, &MainWindow::UpdateStatusBar);
  connect(ui->label, &PolygonCanvas::CurrentClassChanged, this, [this](int class_id) {
    current_class_id_ = class_id;
    UpdateStatusBar();
    RefreshClassGuideline();
  });

  connect(ui->actionNextImage, &QAction::triggered, this, &MainWindow::NextImage);
  connect(ui->actionPreviousImage, &QAction::triggered, this, &MainWindow::PreviousImage);
  connect(ui->actionFirstImage, &QAction::triggered, this, &MainWindow::FirstImage);
  connect(ui->actionLastImage, &QAction::triggered, this, &MainWindow::LastImage);
  connect(ui->actionNextUnlabeled, &QAction::triggered, this, &MainWindow::NextUnlabeledImage);
  connect(ui->actionPreviousUnlabeled, &QAction::triggered, this,
          &MainWindow::PreviousUnlabeledImage);

  connect(ui->actionPluginWizard, &QAction::triggered, this, &MainWindow::ShowPluginWizard);
  connect(ui->actionAutoDetect, &QAction::triggered, this, &MainWindow::RunAutoDetect);
  connect(ui->actionClickToMask, &QAction::toggled, this,
          [this](bool on)
          {
            if (on && !ui->label->IsClickToMask() && !ai_plugin_manager_->EnsurePromptsPossible())
              ui->actionClickToMask->setChecked(false);
            else
              ui->label->SetClickToMask(on);
          });
  connect(ui->label, &PolygonCanvas::ClickToMaskChanged, ui->actionClickToMask,
          &QAction::setChecked);
  connect(ui->label, &PolygonCanvas::PromptChanged, this,
          [this](int sequence, const QJsonObject& prompt)
          { ai_plugin_manager_->SegmentPrompt(current_image_path_, prompt, sequence); });
  connect(ai_plugin_manager_, &AIPluginManager::PromptResult, ui->label,
          &PolygonCanvas::SetPromptOutline);
  connect(ai_plugin_manager_, &AIPluginManager::PromptsUnavailable, ui->label,
          [this]() { ui->label->SetClickToMask(false); });
  connect(ui->actionBatchDetect, &QAction::triggered, this, &MainWindow::RunBatchDetect);
  connect(ui->actionTrainModel, &QAction::triggered, this, &MainWindow::RunTrainModel);
  connect(ui->actionStopTraining, &QAction::triggered, this, &MainWindow::StopTraining);
  connect(ui->actionProjectSettings, &QAction::triggered, this, &MainWindow::ShowProjectSettings);
  connect(ui->actionProjectStatistics, &QAction::triggered, this, &MainWindow::ShowProjectStatistics);

  connect(ui->actionApproveAnnotations, &QAction::triggered, this,
          &MainWindow::ApproveCurrentAnnotations);
  connect(ui->actionRejectAnnotations, &QAction::triggered, this,
          &MainWindow::RejectCurrentAnnotations);
  UpdateReviewActions();
  connect(ui->actionNextUnreviewed, &QAction::triggered, this, &MainWindow::NextUnreviewedImage);
  connect(ui->actionInterpolate, &QAction::triggered, this, &MainWindow::InterpolateBetweenImages);

  // Help menu
  connect(ui->actionKeyboardShortcuts, &QAction::triggered, this,
          &MainWindow::ShowKeyboardShortcuts);
  connect(ui->actionEditShortcuts, &QAction::triggered, this, &MainWindow::EditShortcuts);
  connect(ui->actionShowClassGuideline, &QAction::triggered, this,
          &MainWindow::ToggleClassGuideline);
  connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::ShowAboutDialog);

  // Image navigation keys are routed through a single application-wide filter (see
  // eventFilter). The scroll area must never take focus, otherwise it scrolls on arrow keys.
  ui->scrollArea->setFocusPolicy(Qt::NoFocus);
  qApp->installEventFilter(this);

  SetupImageListDock();
  SetupObjectListDock();
  SetupMovePolygonMenu();

  // Load keyboard shortcuts
  LoadShortcuts();
  ApplyShortcuts();

  // Load last opened project (not for windows opened for another project)
  if (load_last_project)
  {
    LoadLastProject();
  }

  // Select first class if available
  const auto& classes = project_config_.GetClasses();
  if (!classes.isEmpty())
  {
    OnClassSelected(0);
  }
}

MainWindow::~MainWindow()
{
  qApp->removeEventFilter(this);
  delete ui;
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
  // Number keys 1-9 for quick class selection; Ctrl+1-9 also moves the selected polygon to
  // that class. Plain digits never re-classify: a finished polygon stays selected, and
  // choosing the class of the next one must not change it.
  if (event->key() >= Qt::Key_1 && event->key() <= Qt::Key_9)
  {
    int number = event->key() - Qt::Key_0;  // Convert to 1-9
    if (event->modifiers() & Qt::ControlModifier)
    {
      ChangeSelectedClassByNumber(number);
    }
    else
    {
      SelectClassByNumber(number);
    }
    event->accept();
    return;
  }
  
  QMainWindow::keyPressEvent(event);
}

QAction* MainWindow::NavigationActionFor(const QKeyEvent* key) const
{
  const Qt::KeyboardModifiers mods = key->modifiers() & ~Qt::KeypadModifier;
  const QKeySequence pressed(QKeyCombination(mods, static_cast<Qt::Key>(key->key())));
  for (QAction* action : {ui->actionNextImage, ui->actionPreviousImage, ui->actionFirstImage,
                          ui->actionLastImage, ui->actionNextUnlabeled,
                          ui->actionPreviousUnlabeled})
  {
    if (action->isEnabled() && !action->shortcut().isEmpty() && action->shortcut() == pressed)
    {
      return action;
    }
  }
  return nullptr;
}

bool MainWindow::eventFilter(QObject* obj, QEvent* event)
{
  // The class guideline tooltip of the status bar is built on hover: it decodes the images.
  if (obj == status_right_ && event->type() == QEvent::ToolTip)
  {
    const QString html = ClassGuidelineTooltip();
    if (!html.isEmpty())
    {
      QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), html, status_right_);
      return true;
    }
  }
  // Qt first sends ShortcutOverride to the focus widget; accepting it here suppresses the
  // QAction shortcut path so the KeyPress is delivered and handled below in exactly one place,
  // independent of which widget inside the main window currently has focus.
  if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
  {
    auto* key = static_cast<QKeyEvent*>(event);
    QAction* action = NavigationActionFor(key);
    const NavigationKeyRoute route =
        action != nullptr ? RouteNavigationKey(obj, this) : NavigationKeyRoute::kIgnore;
    if (route == NavigationKeyRoute::kWidget && event->type() == QEvent::ShortcutOverride)
    {
      // Accepting the override hands the key to the widget (text field, list, combo box)
      // and keeps the QAction shortcut from switching images behind it
      event->accept();
      return false;
    }
    if (route == NavigationKeyRoute::kNavigate)
    {
      event->accept();
      // Holding Ctrl+L would rescan the label folder for every auto-repeat
      const bool unlabeled_search =
          action == ui->actionNextUnlabeled || action == ui->actionPreviousUnlabeled;
      if (event->type() == QEvent::KeyPress && !(unlabeled_search && key->isAutoRepeat()))
      {
        action->trigger();
      }
      return true;
    }
  }
  return QMainWindow::eventFilter(obj, event);
}

void MainWindow::Increase()
{
  ui->label->Increase();
}

void MainWindow::Decrease()
{
  ui->label->Decrease();
}

void MainWindow::ResetZoom()
{
  ui->label->ResetZoom();
}

void MainWindow::ChangeFillOpacity()
{
  bool ok = false;
  const int percent = QInputDialog::getInt(this, tr("Fill Opacity"), tr("Polygon fill opacity (%):"),
                                           qRound(ui->label->GetFillOpacity() * 100.0), 0, 100,
                                           5, &ok);
  if (!ok) return;
  ui->label->SetFillOpacity(percent / 100.0);
  QSettings("PolySeg", "PolySeg").setValue("View/fillOpacity", ui->label->GetFillOpacity());
  if (!ui->actionFillPolygons->isChecked()) ui->actionFillPolygons->setChecked(true);
}

void MainWindow::UpdateViewFilterIndicator()
{
  const QString summary = ViewFilterSummary(
      ui->actionHidePolygons->isChecked(), ui->actionCurrentClassOnly->isChecked(),
      ui->actionOutlinesOnly->isChecked(),
      object_list_model_ != nullptr ? object_list_model_->HiddenCount() : 0);
  view_filter_label_->setText(summary);
  view_filter_label_->setVisible(!summary.isEmpty());
}

void MainWindow::OnClassSelected(int index)
{
  const auto& classes = project_config_.GetClasses();
  if (index >= 0 && index < classes.size())
  {
    current_class_id_ = classes[index].id;
    ui->label->StartNewPolygon(current_class_id_, classes[index].color);
    UpdateStatusBar();
    RefreshClassGuideline();
  }
}

void MainWindow::NextClass()
{
  const auto& classes = project_config_.GetClasses();
  int count = classes.size();
  if (count > 0)
  {
    const int current_index = ClassPositionById(classes, current_class_id_);
    int next = (current_index + 1) % count;
    OnClassSelected(next);
  }
}

void MainWindow::PreviousClass()
{
  const auto& classes = project_config_.GetClasses();
  int count = classes.size();
  if (count > 0)
  {
    const int current_index = ClassPositionById(classes, current_class_id_);
    // Without a current class (removed), Previous starts from the end of the list
    const int prev = current_index < 0 ? count - 1 : (current_index - 1 + count) % count;
    OnClassSelected(prev);
  }
}

void MainWindow::SelectClassByNumber(int number)
{
  // Number is 1-9, convert to index 0-8
  int index = number - 1;
  const auto& classes = project_config_.GetClasses();
  if (index >= 0 && index < classes.size())
  {
    OnClassSelected(index);
  }
}

void MainWindow::ChangeSelectedClassByNumber(int number)
{
  const int index = number - 1;
  const auto& classes = project_config_.GetClasses();
  if (index < 0 || index >= classes.size())
  {
    return;
  }
  // Re-classify before making the class current: with "current class only" switching first
  // would hide and deselect the polygon.
  ChangeSelectedClassTo(index);
  OnClassSelected(index);
}

void MainWindow::ChangeSelectedClassToCurrent()
{
  const int index = ClassPositionById(project_config_.GetClasses(), current_class_id_);
  if (index >= 0)
  {
    ChangeSelectedClassTo(index);
  }
}

bool MainWindow::ChangeSelectedClassTo(int index)
{
  const auto& classes = project_config_.GetClasses();
  if (index < 0 || index >= classes.size() ||
      !ui->label->SetSelectedPolygonClass(classes[index].id))
  {
    return false;
  }
  statusBar()->showMessage(QString("Polygon moved to class %1").arg(classes[index].name), 3000);
  return true;
}

void MainWindow::AddImagesToProject()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project",
                         "Please create or open a project first.\n\n"
                         "Use File → New Project or File → Open Project.");
    return;
  }

  QStringList files = QFileDialog::getOpenFileNames(
      this, "Select Images to Add", QDir::homePath(),
      imageextensions::FileDialogFilter(project_config_.GetImageExtensions() +
                                        project_config_.GetRawDataConfig().extensions));

  if (files.isEmpty())
  {
    return;
  }
  AddImageFiles(files);
}

void MainWindow::AddImageFiles(const QStringList& files)
{
  // Copy images to project's images/ folder
  QString images_dir = project_directory_ + "/images";
  QDir dir;
  if (!dir.exists(images_dir))
  {
    dir.mkpath(images_dir);
  }

  int copied = 0;
  int skipped = 0;
  QStringList added;
  QStringList failed;
  // Images that would share a label file with another project image
  QStringList stem_conflicts;
  // Every file, not only the listed extensions: an unlisted extension may be listed later
  QStringList project_images = QDir(images_dir).entryList(QDir::Files);

  for (const QString& source_path : files)
  {
    QFileInfo file_info(source_path);
    QString filename = file_info.fileName();
    // Raw data files are copied as they are: a crop would turn the numbers of a TIFF into grey
    const bool crop_file = project_config_.IsCropEnabled() &&
                           !rawdata::IsRawFile(source_path, project_config_.GetRawDataConfig());

    // Folder-prefix naming from ImportPathConfig (shared with Import Data as Image)
    const ImportPathConfig& import_paths = project_config_.GetImportPathConfig();
    QString prefixed_filename = import_paths.FilePrefix(source_path) + filename;
    QString dest_path = images_dir + "/" + prefixed_filename;
    if (import_paths.base_path.isEmpty())
    {
      // Without a base path the plain name is used. A different file of that name moves this
      // one to the whole folder path name (the name Add Images used in old versions, so images
      // added that way are recognised too). A name holding the same image means the file is
      // already in the project.
      QStringList names{filename};
      const QString full_name = import_paths.FolderPathPrefix(source_path) + filename;
      if (full_name != filename)
      {
        names << full_name;
      }
      std::optional<QByteArray> content;  // what this file becomes in images/, read once
      QString free_name;
      bool already_added = false;
      for (const QString& name : names)
      {
        const QString path = images_dir + "/" + name;
        if (!QFile::exists(path))
        {
          if (free_name.isEmpty())
          {
            free_name = name;
          }
          continue;
        }
        if (!content)
        {
          content = AddedImageContent(source_path, crop_file, project_config_.GetCropConfig());
        }
        if (FileHasContent(path, *content))
        {
          already_added = true;
          break;
        }
      }
      if (already_added)
      {
        skipped++;
        continue;
      }
      if (free_name.isEmpty())
      {
        failed.append(filename + ": " + names.join(" and ") +
                      " are already in the project with other content");
        continue;
      }
      prefixed_filename = free_name;
      dest_path = images_dir + "/" + prefixed_filename;
    }
    else if (QFile::exists(dest_path))
    {
      skipped++;
      continue;
    }

    const QString stem_owner = LabelStore::FindLabelStemOwner(prefixed_filename, project_images);
    if (!stem_owner.isEmpty())
    {
      stem_conflicts.append(QString("%1 (label file of %2)").arg(prefixed_filename, stem_owner));
      continue;
    }

    // Copy file
    if (QFile::copy(source_path, dest_path))
    {
      // Apply crop if enabled. An image the crop does not fit is not added: kept uncropped,
      // its temperatures would still be shifted by the crop offset (LoadImageAtIndex).
      if (crop_file)
      {
        QImage image(dest_path);
        if (!image.isNull())
        {
          QImage cropped;
          QString crop_error;
          if (!datafileimport::ApplyProjectCrop(image, project_config_.GetCropConfig(), &cropped,
                                                &crop_error))
          {
            QFile::remove(dest_path);
            failed.append(prefixed_filename + ": " + crop_error);
            continue;
          }
          // Save cropped image (overwrite the copied file)
          if (!cropped.save(dest_path))
          {
            // If save fails, remove the file and mark as failed
            QFile::remove(dest_path);
            failed.append(prefixed_filename + ": cannot save the cropped image");
            continue;
          }
        }
      }

      copied++;
      added.append(prefixed_filename);
      project_images.append(prefixed_filename);
    }
    else
    {
      failed.append(prefixed_filename);
    }
  }

  // Rescan project images (this will update splits for labeled images)
  ScanProjectImages();
  const bool config_saved = SaveProjectConfig();

  // Show results
  QString message = QString("Images added: %1\n").arg(copied);
  if (!config_saved)
  {
    message += "Warning: project file not saved: " + last_save_error_ + "\n";
  }
  if (skipped > 0)
  {
    message += QString("Skipped (already exist): %1\n").arg(skipped);
  }
  if (!stem_conflicts.isEmpty())
  {
    message += QString(
                   "\nSkipped, the label file name is already used by another image "
                   "(same name, other extension or case):\n%1\n")
                   .arg(stem_conflicts.join("\n"));
  }
  // For example an 8-bit TIFF while tif is only a raw data extension
  QStringList unlisted;
  for (const QString& name : added)
  {
    if (!image_list_.contains(name))
      unlisted.append(name);
  }
  if (!unlisted.isEmpty())
  {
    message += QString(
                   "\nCopied to images/, but not shown in the image list:\n%1\n"
                   "8-bit, palette and RGB(A) TIFF files are shown when tif, tiff is added to "
                   "Project Settings > Import/Export > Supported Image Extensions. A file that is "
                   "not an image cannot be shown.\n")
                   .arg(unlisted.join("\n"));
  }
  if (!failed.isEmpty())
  {
    message += QString("\nNot added:\n%1").arg(failed.join("\n"));
  }

  QMessageBox::information(this, "Add Images Complete", message);

  // Load first new image if no image is currently loaded
  if (current_image_path_.isEmpty() && !image_list_.isEmpty())
  {
    LoadImageAtIndex(0);
  }
  else
  {
    UpdateWindowTitle();
    UpdateStatusBar();
  }
}

void MainWindow::Save()
{
  if (current_image_path_.isEmpty())
  {
    QMessageBox::warning(this, "No Image", "Please load an image first.");
    return;
  }

  // If project is open, save to the labels folder. Saving an image without
  // polygons is allowed: it marks the image as reviewed with no objects.
  if (!project_directory_.isEmpty())
  {
    const bool has_annotations = ui->label->HasAnnotations();
    if (SaveCurrentImageLabels(LabelStore::SaveKind::kExplicit))
    {
      FlushTemperatureStatsCsv();
      QMessageBox::information(this, "Success",
                               has_annotations
                                   ? "Annotations saved to labels/"
                                   : "Image marked as reviewed with no objects (empty label file "
                                     "saved to labels/).");
      UpdateStatusBar();
    }
    else
    {
      QMessageBox::critical(this, "Save Failed",
                            "Annotations could not be saved. The previous label file was "
                            "kept.\n\n" + last_save_error_);
    }
    return;
  }

  if (!ui->label->HasAnnotations())
  {
    QMessageBox::warning(this, "No Annotations",
                         "Please create polygon annotations first.\n\n"
                         "Select a class, then click on the image to add points.\n"
                         "Press Enter to finish the polygon.");
    return;
  }

  // Otherwise, ask user for location (legacy behavior)
  QFileInfo fileInfo(current_image_path_);
  QString txt_path = fileInfo.absolutePath() + "/" + fileInfo.completeBaseName() + ".txt";

  // The user picks the file; the default is a .txt next to the image
  QString filename = QFileDialog::getSaveFileName(this, tr("Save Annotations"), txt_path,
                                                  tr("Text Files (*.txt)"));

  if (filename.isEmpty())
  {
    return;
  }

  QString error;
  if (!ui->label->ExportAnnotations(filename, 0, &error))  // Export all polygons
  {
    QMessageBox::critical(this, "Save Failed", "Annotations could not be saved.\n\n" + error);
    return;
  }
  QMessageBox::information(this, "Success", "Annotations saved successfully!");
}

namespace
{

// Shows the wait cursor for the lifetime of the object.
class WaitCursorGuard
{
 public:
  WaitCursorGuard() { QApplication::setOverrideCursor(Qt::WaitCursor); }
  ~WaitCursorGuard() { QApplication::restoreOverrideCursor(); }
  WaitCursorGuard(const WaitCursorGuard&) = delete;
  WaitCursorGuard& operator=(const WaitCursorGuard&) = delete;
};

}  // namespace

void MainWindow::ExportDataset()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please open a project first.");
    return;
  }

  // The export reads label files: commit the polygon being drawn (as navigation
  // does) and save the open image, but only when its label file would change.
  SaveOpenImageIfChanged();

  const QString output_dir = QFileDialog::getExistingDirectory(
      this, "Export Dataset To", QFileInfo(project_directory_).absolutePath());
  if (output_dir.isEmpty())
    return;

  DatasetExportRequest request =
      BuildDatasetExportRequest(project_config_, project_directory_, image_list_, output_dir);

  const QStringList previous = FindPreviousExportFiles(output_dir);
  if (!previous.isEmpty())
  {
    const auto answer = QMessageBox::question(
        this, "Replace Previous Export",
        QString("The output directory contains %1 file(s) of a previous export "
                "(labels/*.txt, instances*.json, masks/*.png, mask_classes.json).\n\nReplace them "
                "with a new export? Files the new export does not rewrite are deleted after it "
                "succeeds; no other files are touched.")
            .arg(previous.size()),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
      return;
    request.replace_previous = true;
  }

  DatasetExportResult result;
  {
    WaitCursorGuard wait_cursor;
    result = ::ExportDataset(request);
  }

  QString skipped;
  if (!result.skipped_images.isEmpty())
  {
    skipped = QString("\n\nSkipped %1 labeled image(s):\n%2")
                  .arg(result.skipped_images.size())
                  .arg(FormatExportSkips(result.skipped_images, 10));
  }
  if (result.skipped_polygons > 0)
  {
    skipped += QString("\n\nSkipped %1 polygon(s) with fewer than %2 vertices or zero area%3.")
                   .arg(result.skipped_polygons)
                   .arg(segcore::kMinPolygonPoints)
                   .arg(request.options.format == DatasetExportFormat::kMaskPng
                            ? ", or that cover no pixel"
                            : "");
  }
  if (!result.unreadable_label_lines.isEmpty())
  {
    skipped += QString("\n\n%1 label file(s) have lines that could not be read:\n%2")
                   .arg(result.unreadable_label_lines.size())
                   .arg(FormatExportSkips(result.unreadable_label_lines, 10));
  }

  if (!result.ok)
  {
    spdlog::error("Dataset export failed: {}", result.error.toStdString());
    QString message = result.error;
    if (!result.removed_files.isEmpty() || !result.written_files.isEmpty())
    {
      message += QString(
                     "\n\n%1 previous file(s) were removed and %2 file(s) were written "
                     "before the failure.")
                     .arg(result.removed_files.size())
                     .arg(result.written_files.size());
    }
    QMessageBox::critical(this, "Export Failed", message + skipped);
    return;
  }

  spdlog::info("Exported {} images, {} polygons ({}) to {}", result.exported_images,
               result.exported_polygons,
               DatasetExportFormatToString(request.options.format).toStdString(),
               output_dir.toStdString());
  const QString message = QString(
                              "Exported %1 images with %2 polygons to\n%3\n\n%4 file(s) "
                              "written, %5 previous file(s) removed.")
                              .arg(result.exported_images)
                              .arg(result.exported_polygons)
                              .arg(output_dir)
                              .arg(result.written_files.size())
                              .arg(result.removed_files.size());
  QMessageBox::information(this, "Export Dataset", message + skipped);
}

void MainWindow::ImportCocoLabels()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please open a project first.");
    return;
  }
  const QString path = QFileDialog::getOpenFileName(this, "Import COCO Labels",
                                                    QFileInfo(project_directory_).absolutePath(),
                                                    "COCO JSON (*.json);;All Files (*)");
  if (path.isEmpty())
    return;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    QMessageBox::critical(this, "Import Labels",
                          QString("Cannot read %1:\n%2").arg(path, file.errorString()));
    return;
  }
  ImportedDataset dataset;
  {
    WaitCursorGuard wait_cursor;
    dataset = ReadCocoDataset(file.readAll());
  }
  ImportLabelDataset(dataset);
}

void MainWindow::ImportYoloLabels()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please open a project first.");
    return;
  }
  const QString directory =
      QFileDialog::getExistingDirectory(this, "Import YOLO Segmentation Labels: Label Folder",
                                        QFileInfo(project_directory_).absolutePath());
  if (directory.isEmpty())
    return;
  // Cancel: the classes are named after their ids
  const QString class_file = QFileDialog::getOpenFileName(
      this, "Class Names (data.yaml or classes.txt; Cancel to go on without names)",
      QFileInfo(directory).absolutePath(),
      "Class names (*.yaml *.yml *.txt *.names);;All Files (*)");
  ImportedDataset dataset;
  {
    WaitCursorGuard wait_cursor;
    dataset = ReadYoloDataset(directory, class_file);
  }
  ImportLabelDataset(dataset);
}

void MainWindow::ImportLabelMeLabels()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please open a project first.");
    return;
  }
  const QStringList files = QFileDialog::getOpenFileNames(
      this, "Import LabelMe Labels", QFileInfo(project_directory_).absolutePath(),
      "LabelMe JSON (*.json);;All Files (*)");
  if (files.isEmpty())
    return;
  ImportedDataset dataset;
  {
    WaitCursorGuard wait_cursor;
    dataset = ReadLabelMeDataset(files);
  }
  ImportLabelDataset(dataset);
}

void MainWindow::ImportLabelDataset(const ImportedDataset& dataset)
{
  if (!dataset.error.isEmpty())
  {
    QMessageBox::critical(this, "Import Labels", dataset.error);
    return;
  }
  // The label file of the open image may be replaced: save it first, as on navigation
  ui->label->FinishCurrentPolygon();
  if (!ConfirmCurrentImageSaved())
    return;

  LabelImportRequest request;
  request.project_directory = project_directory_;
  request.images = image_list_;
  request.blocked_images = label_blocked_images_;
  LabelImportDialog dialog(dataset, project_config_.GetClasses(),
                           CountLabeledMatches(dataset, request), this);
  if (dialog.exec() != QDialog::Accepted)
    return;
  request.replace_existing = dialog.ReplaceExisting();

  // New classes are saved before any label file refers to them
  const ProjectConfig previous_config = project_config_;
  bool classes_added = false;
  for (const LabelImportDialog::Mapping& mapping : dialog.Mappings())
  {
    if (mapping.target == LabelImportDialog::kSkipClass)
      continue;
    int class_id = mapping.target;
    if (class_id == LabelImportDialog::kCreateClass)
    {
      // Finds the class when an earlier dataset class of the same name created it
      const DetectionClass created = ResolveDetectionClass(project_config_, mapping.name, -1);
      class_id = created.id;
      classes_added = classes_added || created.created;
    }
    request.class_map.insert(mapping.source_class, class_id);
  }
  if (classes_added && !SaveProjectConfig())
  {
    project_config_ = previous_config;
    QMessageBox::critical(
        this, "Import Labels",
        "The new classes could not be saved, so no labels were imported.\n\n" + last_save_error_);
    return;
  }

  LabelImportResult result;
  {
    WaitCursorGuard wait_cursor;
    result = ImportLabels(dataset, request);
  }

  image_list_model_->RefreshAll();
  UpdateLabeledCount();
  if (current_image_index_ >= 0)
    LoadImageAtIndex(current_image_index_);  // its labels as they are on disk now
  const auto& classes = project_config_.GetClasses();
  if (!classes.isEmpty() && FindClassById(classes, current_class_id_) == nullptr)
    OnClassSelected(0);
  ui->label->SetClassColors(BuildClassColorTable());
  ui->label->update();
  UpdateStatusBar();
  RefreshClassGuideline();

  const QString details = FormatImportDetails(result);
  spdlog::info("Label import: {}\n{}", FormatImportSummary(result).toStdString(),
               details.toStdString());
  QMessageBox box(result.failed.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
                  "Import Labels", FormatImportSummary(result), QMessageBox::Ok, this);
  if (!details.isEmpty())
    box.setDetailedText(details);
  box.exec();
}

bool MainWindow::SaveProjectConfig()
{
  QString error;
  if (project_file_path_.isEmpty())
  {
    // No project loaded (e.g. the last project could not be read).
    last_save_error_ = "No project is open.";
    statusBar()->showMessage("Project file not saved: " + last_save_error_, kSaveErrorTimeoutMs);
    return false;
  }
  // A project file removed on disk is written again without asking: nothing is lost.
  const FileStamp on_disk = FileStamp::Capture(project_file_path_);
  if (on_disk.Exists() && !on_disk.SameContentAs(project_file_stamp_) &&
      !ConfirmOverwriteOfChangedProjectFile())
  {
    project_save_error_ = last_save_error_;
    statusBar()->showMessage("Project file not saved: " + last_save_error_, kSaveErrorTimeoutMs);
    return false;
  }
  if (!project_config_.SaveToFile(project_file_path_, &error))
  {
    last_save_error_ = error;
    project_save_error_ = error;
    statusBar()->showMessage("Project file not saved: " + error, kSaveErrorTimeoutMs);
    return false;
  }
  project_file_stamp_ = FileStamp::Capture(project_file_path_);
  project_save_error_.clear();
  return true;
}

bool MainWindow::ConfirmOverwriteOfChangedProjectFile()
{
  const QString path = QDir::toNativeSeparators(project_file_path_);
  const QString backup = NextBackupPath(project_file_path_);
  QMessageBox box(QMessageBox::Warning, "Project File Changed",
                  QString("%1 was changed by another program since PolySeg loaded it.\n\n"
                          "Overwrite: PolySeg writes its settings and keeps the version on disk "
                          "in %2.\n"
                          "Cancel: nothing is written; File > Refresh Project loads the other "
                          "version.")
                      .arg(path, QDir::toNativeSeparators(backup)),
                  QMessageBox::Cancel, this);
  QPushButton* overwrite = box.addButton("Overwrite", QMessageBox::AcceptRole);
  box.setDefaultButton(QMessageBox::Cancel);
  box.exec();
  if (box.clickedButton() != overwrite)
  {
    last_save_error_ =
        QString(
            "%1 was changed by another program; nothing was written. Use File > Refresh "
            "Project to load it.")
            .arg(path);
    return false;
  }
  if (!QFile::copy(project_file_path_, backup))
  {
    last_save_error_ = QString("Cannot back up %1 to %2.").arg(path, backup);
    return false;
  }
  spdlog::warn("Changed project file backed up to {}", backup.toStdString());
  return true;
}

bool MainWindow::SaveOpenImageIfChanged()
{
  ui->label->FinishCurrentPolygon();
  if (current_artifact_id_ == segcore::kInvalidArtifactId || current_image_path_.isEmpty())
    return true;
  const auto* art = project_core_.GetArtifact(current_artifact_id_);
  if (art == nullptr || Labels().ReadLabelText(current_image_path_) ==
                            segcore::SegmentsToNormalizedFormat(
                                project_core_.GetAnnotations(current_artifact_id_).GetSegments(),
                                art->width(), art->height()))
    return true;
  return AutoSaveCurrentImage();
}

bool MainWindow::AutoSaveCurrentImage()
{
  const bool ok = SaveCurrentImageLabels(LabelStore::SaveKind::kAutoSave);
  // The label state shown in the status bar ("Annotated", "Reviewed, no
  // objects") depends on the file just written. The UpdateStatusBar slot on
  // PolygonsChanged may run before this one (LoadImageAtIndex reconnects it),
  // so refresh here.
  UpdateStatusBar();
  return ok;
}

bool MainWindow::SaveCurrentImageLabels(LabelStore::SaveKind kind)
{
  // Nothing to save is not a failure.
  if (current_artifact_id_ == segcore::kInvalidArtifactId) return true;
  if (current_image_path_.isEmpty() || project_directory_.isEmpty()) return true;

  auto& anns = project_core_.GetAnnotations(current_artifact_id_);
  const auto* art = project_core_.GetArtifact(current_artifact_id_);
  if (!art) return true;

  if (label_reload_pending_)
  {
    // Refused, not failed: the editor's polygons are already in a backup and the reload
    // replaces them, so this does not mark them as unsaved.
    last_save_error_ = "The label file is being reloaded from disk.";
    return false;
  }
  if (IsLabelBlocked(current_image_path_))
  {
    // Writing would overwrite the labels of the other image with this image's polygons
    last_save_error_ = LabelStemCollisionSaveError(current_image_path_);
    statusBar()->showMessage("Annotations not saved: " + last_save_error_, kSaveErrorTimeoutMs);
    return false;
  }
  // A failed explicit save (the "reviewed, no objects" marker) stays explicit until written
  if (label_edits_unsaved_ == LabelStore::SaveKind::kExplicit)
  {
    kind = LabelStore::SaveKind::kExplicit;
  }
  const LabelStore labels = Labels();
  const std::string text =
      segcore::SegmentsToNormalizedFormat(anns.GetSegments(), art->width(), art->height());
  QString error;
  if (!FileStamp::Capture(labels.LabelPath(current_image_path_)).SameContentAs(label_stamp_) &&
      !KeepMyLabelsOverExternalChange(labels, text))
  {
    // After Reload from Disk the editor's polygons are in a backup, not lost.
    if (label_reload_pending_)
      label_edits_unsaved_.reset();
    else
      label_edits_unsaved_ = kind;
    statusBar()->showMessage(last_save_error_, kSaveErrorTimeoutMs);
    return false;
  }
  if (unreadable_label_lines_ > 0)
  {
    // The file still holds lines the editor could not load; keep a copy before
    // the rewrite drops them, and do not rewrite when that fails.
    const QString backup = labels.BackupLabelFile(current_image_path_, &error);
    if (backup.isEmpty())
    {
      last_save_error_ = error;
      label_edits_unsaved_ = kind;
      statusBar()->showMessage("Annotations not saved: " + error, kSaveErrorTimeoutMs);
      return false;
    }
    unreadable_label_lines_ = 0;
    spdlog::warn("Unreadable label lines kept in backup {}", backup.toStdString());
    statusBar()->showMessage("Original label file with unreadable lines backed up to " + backup,
                             kSaveErrorTimeoutMs);
  }
  const bool label_written = labels.WriteLabelText(current_image_path_, text, kind, &error);
  const int row = image_list_model_->RowOf(current_image_path_);
  const auto old_state =
      row >= 0 ? std::optional<ImageState>(image_list_model_->StateAt(row)) : std::nullopt;
  image_list_model_->RefreshImage(current_image_path_);
  if (old_state.has_value() && image_list_model_->StateAt(row) != *old_state)
    UpdateLabeledCount();
  if (label_written)
  {
    label_stamp_ = FileStamp::Capture(labels.LabelPath(current_image_path_));
    label_edits_unsaved_.reset();
  }
  else
  {
    label_edits_unsaved_ = kind;
    last_save_error_ = error;
    statusBar()->showMessage("Annotations not saved: " + error, kSaveErrorTimeoutMs);
  }
  // The statistics CSV follows on navigation, explicit save and close
  // (FlushTemperatureStatsCsv), not on every edit
  pending_stats_csv_ = PendingStatsCsv{labels.LabelPath(current_image_path_), label_written,
                                       !anns.GetSegments().empty()};
  return label_written;
}

bool MainWindow::KeepMyLabelsOverExternalChange(const LabelStore& labels, const std::string& mine)
{
  const QString label_path = labels.LabelPath(current_image_path_);
  const bool on_disk = QFile::exists(label_path);
  QMessageBox box(QMessageBox::Warning, "Label File Changed",
                  QString("%1 was %2 by another program since PolySeg loaded it.\n\n"
                          "Reload from Disk: show the version on disk; your polygons are saved "
                          "to a .bak file.\n"
                          "Keep Mine: save your polygons%3.")
                      .arg(QDir::toNativeSeparators(label_path), on_disk ? "changed" : "removed",
                           on_disk ? "; the version on disk is kept in a .bak file" : ""),
                  QMessageBox::NoButton, this);
  QPushButton* reload = box.addButton("Reload from Disk", QMessageBox::AcceptRole);
  box.addButton("Keep Mine", QMessageBox::RejectRole);
  box.setDefaultButton(reload);
  box.exec();

  QString error;
  if (box.clickedButton() == reload)
  {
    const QString backup = labels.BackupLabelText(current_image_path_, mine, &error);
    if (backup.isEmpty())
    {
      last_save_error_ = "Not reloaded, your polygons could not be backed up: " + error;
      return false;
    }
    spdlog::warn("Label file changed on disk; editor version backed up to {}",
                 backup.toStdString());
    last_save_error_ = "Label file reloaded from disk; your polygons were saved to " + backup;
    // The save may run inside a canvas signal that still uses the annotation set, so the
    // reload waits until that returns. No save may overwrite the file meanwhile.
    label_reload_pending_ = true;
    QTimer::singleShot(0, this,
                       [this, image = current_image_path_]()
                       {
                         if (!label_reload_pending_ || current_image_path_ != image)
                           return;
                         LoadImageAtIndex(current_image_index_);
                         statusBar()->showMessage(last_save_error_, kSaveErrorTimeoutMs);
                       });
    return false;
  }

  if (on_disk)
  {
    const QString backup = labels.BackupLabelFile(current_image_path_, &error);
    if (backup.isEmpty())
    {
      last_save_error_ = "Not saved, the version on disk could not be backed up: " + error;
      return false;
    }
    spdlog::warn("Label file changed on disk; that version backed up to {}", backup.toStdString());
    statusBar()->showMessage("The version on disk was backed up to " + backup, kSaveErrorTimeoutMs);
  }
  // The whole file on disk is in the backup, unreadable lines included.
  unreadable_label_lines_ = 0;
  return true;
}

bool MainWindow::ConfirmCurrentImageSaved()
{
  // Reload from Disk was chosen: the editor's polygons are in a backup, the reload replaces them
  if (label_reload_pending_)
    label_edits_unsaved_.reset();
  if (!label_edits_unsaved_.has_value())
    return true;
  // The failure may have been temporary (a synced folder, a full disk that was cleaned up)
  while (!SaveCurrentImageLabels(*label_edits_unsaved_))
  {
    // The retry found the file changed on disk and the user chose Reload from Disk
    if (!label_edits_unsaved_.has_value())
      return true;
    const auto choice = QMessageBox::warning(
        this, "Annotations Not Saved",
        "The annotations of " + QFileInfo(current_image_path_).fileName() +
            " could not be saved:\n" + last_save_error_ +
            "\n\nRetry the save, discard the changes, or cancel and keep the image open.",
        QMessageBox::Retry | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Retry);
    if (choice == QMessageBox::Discard)
      break;
    if (choice != QMessageBox::Retry)
      return false;
  }
  // Also when SaveCurrentImageLabels found nothing to save
  label_edits_unsaved_.reset();
  return true;
}

QVector<QColor> MainWindow::BuildClassColorTable() const
{
  // The canvas looks colors up by segment class id, not by list position
  return ClassColorTableById(project_config_.GetClasses());
}

void MainWindow::LoadImageAtIndex(int index)
{
  if (project_directory_.isEmpty() || image_list_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please create or open a project first.");
    return;
  }

  if (index < 0 || index >= image_list_.size())
  {
    spdlog::error("Invalid image index: {}", index);
    return;
  }

  // Read before anything changes: a failed load keeps the previous image, its index and any
  // annotations that still wait for a save.
  QString imagePath = project_directory_ + "/images/" + image_list_[index];
  const RawDataConfig& raw_data = project_config_.GetRawDataConfig();
  QString load_error;
  std::shared_ptr<const PixelValues> pixel_values;
  const QImage qimg = rawdata::LoadImage(imagePath, raw_data, &load_error, &pixel_values);
  if (qimg.isNull())
  {
    unreadable_images_.insert(image_list_[index]);
    image_list_model_->RefreshImage(imagePath);
    QMessageBox::critical(this, "Error",
                          "Failed to load image:\n" + imagePath + "\n\n" + load_error);
    return;
  }
  if (unreadable_images_.remove(image_list_[index]))
    image_list_model_->RefreshImage(imagePath);

  // The previous image and its annotations are removed below
  if (!ConfirmCurrentImageSaved())
    return;
  // Still the previous image: its statistics CSV is written before the switch
  FlushTemperatureStatsCsv();

  // Save clipboard from current image before switching (deep copy)
  std::optional<segcore::Segment> clipboard_backup;
  if (ui->label->GetAnnotationSet() != nullptr)
  {
    auto* current_set = dynamic_cast<segcore::AnnotationSet*>(ui->label->GetAnnotationSet());
    if (current_set != nullptr)
    {
      if (const segcore::Segment* cb = current_set->GetClipboard(); cb != nullptr)
      {
        clipboard_backup = *cb;
      }
    }
  }

  segcore::ArtifactId previous_artifact_id = current_artifact_id_;

  current_image_index_ = index;
  current_image_path_ = imagePath;

  // Temperature matrices are not cropped on import; tell edge assist where the
  // (possibly cropped) image sits inside them. A raw data file is shown whole.
  if (project_config_.IsCropEnabled() && !rawdata::IsRawFile(imagePath, raw_data))
  {
    const CropConfig& crop = project_config_.GetCropConfig();
    ui->label->SetTemperatureCropOffset(QPoint(crop.x, crop.y));
  }
  else
  {
    ui->label->SetTemperatureCropOffset(std::nullopt);
  }

  segcore::Artifact artifact;
  artifact.payload = segcore::ImageArtifact{qt_adapter::QImageToFrame(qimg), imagePath.toStdString()};
  current_artifact_id_ = project_core_.AddArtifact(std::move(artifact));
  project_core_.SetCurrentArtifact(current_artifact_id_);

  ui->label->SetPixelValues(std::move(pixel_values));
  ui->label->LoadArtifact(*project_core_.GetArtifact(current_artifact_id_));
  UpdateDisplayColours();
  ui->label->SetAnnotationSet(&project_core_.GetAnnotations(current_artifact_id_));

  // Restore clipboard to new image
  if (clipboard_backup.has_value())
  {
    auto* new_set = dynamic_cast<segcore::AnnotationSet*>(ui->label->GetAnnotationSet());
    if (new_set != nullptr)
    {
      new_set->SetClipboard(&clipboard_backup.value());
    }
  }

  if (previous_artifact_id != segcore::kInvalidArtifactId)
  {
    project_core_.RemoveArtifact(previous_artifact_id);
  }

  ui->label->SetClassColors(BuildClassColorTable());

  disconnect(ui->label, &PolygonCanvas::PolygonsChanged, this, &MainWindow::AutoSaveCurrentImage);

  // Stamped before reading: a write by another program in between shows up as a change.
  label_stamp_ = FileStamp::Capture(Labels().LabelPath(imagePath));
  segcore::NormalizedParseReport parse_report;
  if (auto segments = Labels().ReadLabels(imagePath, qimg.width(), qimg.height(), &parse_report))
  {
    // Loaded labels are the baseline: they must not be undoable (Ctrl+Z right after
    // opening an image would otherwise remove them and auto-save the loss).
    project_core_.GetAnnotations(current_artifact_id_).LoadSegments(*segments);
  }
  unreadable_label_lines_ = static_cast<int>(parse_report.diagnostics.size());
  label_reload_pending_ = false;
  label_edits_unsaved_.reset();

  connect(ui->label, &PolygonCanvas::PolygonsChanged, this, &MainWindow::AutoSaveCurrentImage);
  ui->label->SetReadOnly(IsLabelBlocked(imagePath));

  ui->label->update();
  UpdateWindowTitle();
  UpdateStatusBar();
  UpdateReviewActions();
  if (unreadable_label_lines_ > 0)
  {
    const QString details = QString::fromStdString(segcore::DescribeParseReport(parse_report));
    const QString backup = Labels().NextBackupPath(imagePath);
    spdlog::warn("{}: {} label line(s) not read exactly ({}); backup before the next save: {}",
                 imagePath.toStdString(), unreadable_label_lines_, details.toStdString(),
                 backup.toStdString());
    statusBar()->showMessage(
        QString("Warning: %1 label line(s) could not be read (%2). The file will be backed up "
                "to %3 before the next save.")
            .arg(unreadable_label_lines_)
            .arg(details, backup),
        kSaveErrorTimeoutMs);
  }

  OnImageShown();
  ui->label->setFocus();
}

void MainWindow::UpdateDisplayColours()
{
  const PixelValues* values = ui->label->GetEdgeAssist().ImagePixelValues();
  display_palette_menu_->SetCelsius(displaypalette::IsCelsius(values));
  ui->label->SetDisplayImage(displaypalette::Render(current_image_path_,
                                                    project_config_.GetRawDataConfig(), values,
                                                    display_palette_menu_->Current()));
}

bool MainWindow::BeginImageNavigation()
{
  if (image_list_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please open a project first.");
    return false;
  }

  // Auto-finish current polygon if drawing
  ui->label->FinishCurrentPolygon();
  return true;
}

void MainWindow::NextImage()
{
  if (!BeginImageNavigation()) return;
  LoadImageAtIndex(SkipUnreadable(ImageNavigator(image_list_, current_image_index_).Next()));
}

void MainWindow::PreviousImage()
{
  if (!BeginImageNavigation()) return;
  LoadImageAtIndex(
      SkipUnreadable(ImageNavigator(image_list_, current_image_index_).Previous(), -1));
}

void MainWindow::NextUnlabeledImage()
{
  GoToUnlabeledImage(1);
}

void MainWindow::PreviousUnlabeledImage()
{
  GoToUnlabeledImage(-1);
}

void MainWindow::GoToUnlabeledImage(int step)
{
  if (!BeginImageNavigation()) return;

  const LabelStore labels = Labels();
  // An image that cannot be read cannot be labeled either
  const auto is_labeled = [this, &labels](const QString& image)
  { return unreadable_images_.contains(image) || labels.HasLabel(image); };
  const ImageNavigator navigator(image_list_, current_image_index_);
  const int idx =
      step > 0 ? navigator.NextUnlabeled(is_labeled) : navigator.PreviousUnlabeled(is_labeled);
  if (idx == ImageNavigator::kNone)
  {
    // Status message, not a modal box: Ctrl+L is pressed repeatedly
    statusBar()->showMessage("All other images in the project have annotations", 4000);
    return;
  }
  LoadImageAtIndex(idx);
  if (current_image_index_ == idx)
    statusBar()->showMessage(
        QString("Unlabeled image %1/%2").arg(idx + 1).arg(image_list_.size()), 3000);
}

void MainWindow::FirstImage()
{
  if (!BeginImageNavigation()) return;
  LoadImageAtIndex(SkipUnreadable(ImageNavigator(image_list_, current_image_index_).First()));
}

void MainWindow::LastImage()
{
  if (!BeginImageNavigation()) return;
  LoadImageAtIndex(SkipUnreadable(ImageNavigator(image_list_, current_image_index_).Last(), -1));
}

void MainWindow::NavigateToImage(int index)
{
  if (index != current_image_index_ && BeginImageNavigation())
    LoadImageAtIndex(index);
  // The row the user activated is already selected in the list: when no other image is shown
  // (same image, refused or failed load) the list must mark the shown image again.
  image_list_dock_->SetCurrentImage(current_image_index_);
}

void MainWindow::GoToImage()
{
  if (image_list_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please open a project first.");
    return;
  }
  bool ok = false;
  const QString input = QInputDialog::getText(
      this, "Go to Image", QString("Image number (1-%1) or file name:").arg(image_list_.size()),
      QLineEdit::Normal, QString(), &ok);
  if (!ok || input.trimmed().isEmpty())
    return;
  if (!GoToImageInput(input))
  {
    QMessageBox::information(this, "Go to Image", "No image matches \"" + input.trimmed() + "\".");
  }
}

bool MainWindow::GoToImageInput(const QString& input)
{
  const int index = ImageNavigator(image_list_, current_image_index_).Find(input);
  if (index == ImageNavigator::kNone)
    return false;
  NavigateToImage(index);
  return true;
}

void MainWindow::SetupImageListDock()
{
  // States come from the label files of the open project; the model caches them
  image_list_model_ = new ImageListModel(
      [this](const QString& image)
      {
        return unreadable_images_.contains(image) ? ImageState::kUnreadable
                                                  : ImageStateFromLabels(Labels(), image);
      },
      this);
  image_list_dock_ = new ImageListDock(image_list_model_, this);
  addDockWidget(Qt::LeftDockWidgetArea, image_list_dock_);
  connect(image_list_dock_, &ImageListDock::ImageActivated, this, &MainWindow::NavigateToImage);

  go_to_image_action_ = new QAction("Go to Image...", this);
  go_to_image_action_->setObjectName("actionGoToImage");
  connect(go_to_image_action_, &QAction::triggered, this, &MainWindow::GoToImage);
  ui->menuGo->insertAction(ui->actionFirstImage, go_to_image_action_);
  ui->menuView->insertAction(ui->actionTemperatureStatistics, image_list_dock_->toggleViewAction());
  ui->menuView->insertSeparator(ui->actionTemperatureStatistics);

  // Batch detection writes .meta files for many images; a single detection for the shown one
  connect(ai_plugin_manager_, &AIPluginManager::BatchFinished, image_list_model_,
          &ImageListModel::RefreshAll);
  connect(ai_plugin_manager_, &AIPluginManager::DetectionComplete, this,
          [this]() { image_list_model_->RefreshImage(current_image_path_); });
}

void MainWindow::SetupObjectListDock()
{
  object_list_model_ = new ObjectListModel(this);
  object_list_dock_ = new ObjectListDock(object_list_model_, this);
  addDockWidget(Qt::LeftDockWidgetArea, object_list_dock_);
  ui->menuView->insertAction(image_list_dock_->toggleViewAction(),
                             object_list_dock_->toggleViewAction());
  // Its context menu
  object_list_dock_->View()->addActions(
      {ui->actionDelete, ui->actionJoinPolygons, ui->actionSplitPolygon});
  connect(object_list_dock_, &ObjectListDock::ObjectActivated, ui->label,
          &PolygonCanvas::SelectObject);
  connect(object_list_model_, &ObjectListModel::VisibilityEdited, this,
          [this](segcore::SegmentId id, bool visible)
          { ui->label->SetObjectHidden(id, !visible); });
  connect(ui->label, &PolygonCanvas::SelectionChanged, this, &MainWindow::RefreshObjectList);
}

void MainWindow::RefreshObjectList()
{
  if (object_list_dock_ == nullptr)
    return;  // still being constructed
  QVector<ObjectListModel::Object> objects;
  segcore::SegmentId selected = segcore::kInvalidSegmentId;
  if (const segcore::IAnnotationSet* set = ui->label->GetAnnotationSet())
  {
    const QStringList names = ClassNamesById(project_config_.GetClasses());
    const QVector<QColor> colors = BuildClassColorTable();
    for (const segcore::Segment& seg : set->GetSegments())
    {
      const QString name = names.value(seg.class_id);
      int points = 0;  // without the ends of bridges, which are there twice
      for (const std::vector<int>& ring : segcore::RingIndices(seg.points))
        points += static_cast<int>(ring.size());
      objects.append({seg.id, name.isEmpty() ? QString("class %1").arg(seg.class_id) : name,
                      colors.value(seg.class_id, Qt::red), points,
                      segcore::PolygonDoubleArea(seg.points) / 2.0,
                      !ui->label->IsObjectHidden(seg.id)});
    }
    selected = set->GetSelectedSegmentId();
  }
  object_list_model_->SetObjects(objects);
  object_list_dock_->SetSelectedObject(selected);
  UpdateViewFilterIndicator();
}

void MainWindow::SetupMovePolygonMenu()
{
  auto* menu = new QMenu("Move Polygon", this);
  ui->menuEdit->insertMenu(ui->actionChangeSelectedClass, menu);
  const std::pair<const char*, QPointF> directions[] = {
      {"Left", {-1, 0}}, {"Right", {1, 0}}, {"Up", {0, -1}}, {"Down", {0, 1}}};
  for (const int step : {1, 10})
  {
    for (const auto& [direction, unit] : directions)
    {
      QString name = QStringLiteral("Move Polygon %1").arg(direction);
      if (step > 1)
        name += QStringLiteral(" %1 px").arg(step);
      QAction* action = menu->addAction(name);
      connect(action, &QAction::triggered, this,
              [this, delta = unit * step]() { ui->label->MoveSelectedPolygon(delta); });
      move_polygon_actions_[name] = action;
    }
    if (step == 1)
      menu->addSeparator();
  }
}

void MainWindow::OnImageShown()
{
  image_list_dock_->SetCurrentImage(current_image_index_);
  if (project_file_path_.isEmpty())
    return;
  QSettings settings("PolySeg", "PolySeg");
  imageresume::Store(settings, project_file_path_, image_list_[current_image_index_]);
}

void MainWindow::UpdateLabeledCount()
{
  project_config_.UpdateStatistics(image_list_.size(), Labels().CountLabeled(image_list_),
                                   project_config_.GetTotalPolygons());
  UpdateWindowTitle();
}

void MainWindow::UpdateWindowTitle()
{
  QString title = "PolySeg";

  if (!project_config_.GetProjectName().isEmpty())
  {
    title += " - " + project_config_.GetProjectName();

    int total = project_config_.GetTotalImages();
    int labeled = project_config_.GetLabeledImages();
    if (total > 0)
    {
      title += QString(" [%1 labeled / %2 total]").arg(labeled).arg(total);
    }

    // Add split counts if enabled
    if (project_config_.IsSplitEnabled())
    {
      int train = project_config_.GetTrainCount();
      int val = project_config_.GetValCount();
      int test = project_config_.GetTestCount();
      title += QString(" [T:%1 V:%2 Te:%3]").arg(train).arg(val).arg(test);
    }
  }

  setWindowTitle(title);
}

void MainWindow::CreateNewProject()
{
  // Name and location are validated in the dialog.
  NewProjectDialog dialog(this);
  if (dialog.exec() != QDialog::Accepted)
  {
    return;
  }
  const QString projectName = dialog.Name();
  const QString projectDir = dialog.Location();

  // Build the new project locally: this window keeps its own project.
  // Settings only, no per-project data. Edge assist parameters are the ones this
  // window uses (its project's block, or the user's defaults without one).
  ProjectConfig base = projectcreator::TemplateFrom(project_config_, project_directory_);
  base.SetEdgeAssistSettings(
      EdgeAssistSettings::ForProject(project_config_.GetEdgeAssistSettings(),
                                     EdgeAssistSettings::Load())
          .ProjectJson());
  const projectcreator::NewProject created =
      projectcreator::CreateProject(projectDir, projectName, base);
  if (created.status == projectcreator::Status::kAlreadyExists ||
      created.status == projectcreator::Status::kInvalidInput)
  {
    QMessageBox::warning(this, "Error", created.error);
    return;
  }
  if (created.status != projectcreator::Status::kOk)
  {
    // Nothing is opened (or added to recent projects) without a project file.
    QMessageBox::critical(this, "Project Not Created",
                          "The project could not be created.\n\n" + created.error);
    return;
  }

  // Open new project in a new window
  MainWindow* newWindow = new MainWindow(nullptr, false);
  newWindow->project_directory_ = created.directory;
  newWindow->display_palette_menu_->SetProjectDirectory(created.directory);
  newWindow->project_file_path_ = created.project_file;
  newWindow->project_config_ = created.config;
  newWindow->project_file_stamp_ = FileStamp::Capture(created.project_file);
  newWindow->ApplyProjectEdgeAssistSettings();

  // Add to recent projects
  newWindow->AddToRecentProjects(newWindow->project_file_path_);

  // Select first class if available
  const auto& classes = newWindow->project_config_.GetClasses();
  if (!classes.isEmpty())
  {
    newWindow->OnClassSelected(0);
  }

  // As Open Project: image list and AI plugin manager of the new project.
  newWindow->ScanProjectImages();
  if (!newWindow->image_list_.isEmpty())
  {
    newWindow->LoadImageAtIndex(newWindow->SkipUnreadable(0));
  }
  newWindow->UpdateWindowTitle();
  newWindow->show();

  QMessageBox::information(
      newWindow, "Success",
      "Project created at:\n" + created.directory + "\n\nAdd images to the 'images' folder.");
}

void MainWindow::OpenProject()
{
  const QString home = QDir::homePath();  // HOME is not set on Windows
  const QString project_dir = QFileDialog::getExistingDirectory(this, "Open PolySeg Project", home);
  if (!project_dir.isEmpty())
  {
    OpenProjectPath(project_dir);
  }
}

void MainWindow::OpenProjectFile()
{
  const QString home = QDir::homePath();  // HOME is not set on Windows
  const QString project_file = QFileDialog::getOpenFileName(
      this, "Open PolySeg Project File", home, "PolySeg Projects (*.polyseg);;All Files (*)");
  if (!project_file.isEmpty())
  {
    OpenProjectPath(project_file);
  }
}

void MainWindow::OpenProjectPath(const QString& path)
{
  const QString project_file = ChooseProjectFile(path);
  if (project_file.isEmpty())
  {
    return;
  }
  MainWindow* window = OpenProjectInNewWindow(project_file);
  if (window == nullptr)
  {
    return;
  }
  QMessageBox::information(window, "Project Opened",
                           QString("Loaded: %1\nImages found: %2")
                               .arg(window->project_config_.GetProjectName())
                               .arg(window->image_list_.size()));
}

QString MainWindow::ChooseProjectFile(const QString& path)
{
  // The project file may have any name: a renamed or copied project folder
  // keeps "<old name>.polyseg".
  const QStringList candidates = ProjectConfig::FindProjectFiles(path);
  if (candidates.isEmpty())
  {
    QMessageBox::warning(this, "Error",
                         "Not a valid PolySeg project!\nNo project file (*.polyseg) found at:\n" +
                             QDir::toNativeSeparators(path));
    return {};
  }
  if (candidates.size() == 1)
  {
    return candidates.first();
  }

  QStringList names;
  for (const QString& candidate : candidates)
  {
    names << QFileInfo(candidate).fileName();
  }
  bool ok = false;
  const QString name = QInputDialog::getItem(
      this, "Choose Project File",
      QString("%1 contains several project files. Open:").arg(QDir::toNativeSeparators(path)),
      names, 0, false, &ok);
  const int index = names.indexOf(name);
  return (ok && index >= 0) ? candidates.at(index) : QString();
}

MainWindow* MainWindow::OpenProjectInNewWindow(const QString& project_file)
{
  if (ActivateProjectWindow(project_file))
  {
    return nullptr;
  }

  // Parsed here first, so the error and the version warning belong to this
  // window and no window is created for a project that does not open.
  ProjectConfig config;
  QString error;
  if (!config.LoadFromFile(project_file, &error))
  {
    QMessageBox::warning(this, "Error", "Failed to load project!\n\n" + error);
    return nullptr;
  }
  if (config.IsNewerMajorVersion() && !ConfirmNewerProjectVersion(project_file, config))
  {
    return nullptr;
  }

  MainWindow* window = new MainWindow(nullptr, false);
  window->ApplyLoadedProject(project_file, config);
  window->AddToRecentProjects(project_file);
  window->show();
  const QString missing = window->project_config_.MissingFilesWarning();
  if (!missing.isEmpty())
  {
    QMessageBox::warning(window, "Missing Project Files", missing);
  }
  return window;
}

bool MainWindow::ConfirmNewerProjectVersion(const QString& project_file,
                                            const ProjectConfig& config)
{
  QMessageBox box(QMessageBox::Warning, "Newer Project Version",
                  QString("%1 was written by a newer PolySeg (project version %2; this version "
                          "supports %3.x).\n\nSettings this version does not know are kept and "
                          "the project file keeps version %2, but features of the newer version "
                          "are not available and changes made here may not be what it expects.\n\n"
                          "Open the project anyway?")
                      .arg(QDir::toNativeSeparators(project_file), config.GetVersion())
                      .arg(ProjectConfig::kSupportedMajorVersion),
                  QMessageBox::Cancel, this);
  QPushButton* open_anyway = box.addButton("Open Anyway", QMessageBox::AcceptRole);
  box.setDefaultButton(QMessageBox::Cancel);
  box.exec();
  return box.clickedButton() == open_anyway;
}

void MainWindow::SaveProject()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please create or open a project first.");
    return;
  }

  if (!SaveProjectConfig())
  {
    QMessageBox::critical(this, "Save Failed",
                          "The project could not be saved. The previous project file was "
                          "kept.\n\n" + last_save_error_);
    return;
  }
  QMessageBox::information(this, "Success", "Project saved!");
}

void MainWindow::RefreshProject()
{
  if (project_file_path_.isEmpty())
  {
    QMessageBox::warning(this, "No Project", "Please create or open a project first.");
    return;
  }
  // As on navigation: the polygon being drawn is finished (and auto-saved, asking first when the
  // label file changed on disk), and a failed save is retried or decided by the user.
  ui->label->FinishCurrentPolygon();
  if (!ConfirmCurrentImageSaved())
    return;

  // Stamped before reading: a write by another program in between shows up as a change.
  const FileStamp stamp = FileStamp::Capture(project_file_path_);
  ProjectConfig config;
  QString error;
  if (!config.LoadFromFile(project_file_path_, &error))
  {
    QMessageBox::warning(this, "Refresh Project",
                         "The project file could not be read. Nothing was refreshed.\n\n" + error);
    return;
  }
  if (config.IsNewerMajorVersion() && !ConfirmNewerProjectVersion(project_file_path_, config))
    return;
  // Settings changed here whose write failed or was cancelled exist only in memory.
  if (!project_save_error_.isEmpty() &&
      !ConfirmDiscardBeforeRefresh("The project settings changed in this session could not be "
                                   "saved:\n" +
                                   project_save_error_))
    return;

  const QStringList old_images = image_list_;
  config.SetProjectDirectory(project_directory_);
  project_config_ = config;
  project_file_stamp_ = stamp;
  project_save_error_.clear();
  ApplyProjectEdgeAssistSettings();
  ai_plugin_manager_->OnPluginConfigChanged();

  // The rescan keeps current_image_index_ on the shown image while it still exists.
  ScanProjectImages();
  if (current_image_index_ >= 0)
    LoadImageAtIndex(current_image_index_);  // its labels as they are on disk now
  else if (!current_image_path_.isEmpty())
    ReplaceImageMissingFromList();
  else if (!image_list_.isEmpty())
    LoadImageAtIndex(SkipUnreadable(0));

  // As after a settings edit: keep the current class if it still exists.
  const auto& classes = project_config_.GetClasses();
  if (!classes.isEmpty() && FindClassById(classes, current_class_id_) == nullptr)
  {
    OnClassSelected(0);
  }
  ui->label->SetClassColors(BuildClassColorTable());
  ui->label->update();
  UpdateWindowTitle();
  UpdateStatusBar();
  RefreshClassGuideline();

  int added = 0;
  for (const QString& image : image_list_)
    if (!old_images.contains(image))
      ++added;
  int removed = 0;
  for (const QString& image : old_images)
    if (!image_list_.contains(image))
      ++removed;
  statusBar()->showMessage(QString("Project refreshed: %1 images (%2 new, %3 removed), %4 classes")
                               .arg(image_list_.size())
                               .arg(added)
                               .arg(removed)
                               .arg(classes.size()),
                           5000);
}

bool MainWindow::ConfirmDiscardBeforeRefresh(const QString& reason)
{
  QMessageBox box(QMessageBox::Warning, "Refresh Project", reason + "\n\nRefreshing discards them.",
                  QMessageBox::Cancel, this);
  QPushButton* discard = box.addButton("Discard Changes", QMessageBox::DestructiveRole);
  box.setDefaultButton(QMessageBox::Cancel);
  box.exec();
  return box.clickedButton() == discard;
}

void MainWindow::ScanProjectImages()
{
  if (project_directory_.isEmpty())
  {
    return;
  }

  image_list_ = rawdata::ListImages(project_directory_, project_config_);
  unreadable_images_.clear();
  for (const QString& image : image_list_)
  {
    const QString problem = rawdata::HeaderProblem(project_directory_ + "/images/" + image,
                                                   project_config_.GetRawDataConfig());
    if (problem.isEmpty())
      continue;
    unreadable_images_.insert(image);
    spdlog::warn("{} cannot be read: {}", image.toStdString(), problem.toStdString());
  }
  // The list is sorted by name, so images added before the shown one shift its index;
  // navigation and the "Image i/n" status start from current_image_index_.
  if (current_image_index_ >= 0)
  {
    current_image_index_ = image_list_.indexOf(QFileInfo(current_image_path_).fileName());
  }
  project_config_.SetTotalImages(image_list_.size());
  UpdateLabelStemCollisions();

  // Count labeled images and build list
  const QStringList labeled_images = Labels().LabeledImages(image_list_);
  const int labeled = labeled_images.size();

  // Assignments of deleted or renamed images go; new labeled images get one
  // (splits enabled only). The others keep theirs.
  project_config_.PruneImageSplits(project_directory_ + "/images");
  project_config_.UpdateImageSplits(labeled_images);

  // statistics.total_polygons of the project file; reads each label file once per scan.
  const int total_polygons = Labels().ComputeStatistics(image_list_).TotalPolygons();
  project_config_.UpdateStatistics(image_list_.size(), labeled, total_polygons);

  spdlog::info("Found {} images, {} labeled", image_list_.size(), labeled);

  // Show split statistics if enabled
  if (project_config_.IsSplitEnabled())
  {
    spdlog::info("Split counts - Train: {} Val: {} Test: {}", project_config_.GetTrainCount(),
                 project_config_.GetValCount(), project_config_.GetTestCount());
  }

  // Update AI plugin manager with project info
  ai_plugin_manager_->SetProjectDirectory(project_directory_);
  ai_plugin_manager_->SetImageList(&image_list_);

  image_list_model_->SetImages(image_list_);
  image_list_dock_->SetCurrentImage(current_image_index_);
}

int MainWindow::SkipUnreadable(int index, int step) const
{
  const int count = static_cast<int>(image_list_.size());
  for (int i = 0; i < count && index >= 0 && index < count; ++i)
  {
    const int candidate = ((index + i * step) % count + count) % count;
    if (!unreadable_images_.contains(image_list_[candidate]))
      return candidate;
  }
  return index;
}

void MainWindow::UpdateLabelStemCollisions()
{
  // Where file names are case-sensitive, case-only groups are warned about but stay editable
  label_blocked_images_.clear();
  for (const QStringList& group :
       LabelStore::FindLabelStemCollisions(image_list_, LabelStore::kLabelFileCase))
  {
    for (const QString& image : group)
      label_blocked_images_.insert(image);
  }
  ai_plugin_manager_->SetLabelBlockedImages(label_blocked_images_);
  ui->label->SetReadOnly(IsLabelBlocked(current_image_path_));

  // Warn once per change, not on every rescan of the same project state
  const QList<QStringList> groups = LabelStore::FindLabelStemCollisions(image_list_);
  if (groups == warned_label_stem_collisions_)
    return;
  warned_label_stem_collisions_ = groups;
  if (groups.isEmpty())
    return;

  QStringList lines;
  for (const QStringList& group : groups)
  {
    lines << group.join(", ") + (IsLabelBlocked(group.first())
                                     ? " - labels not saved"
                                     : " - differ only in case: editable here, but they share "
                                       "one label file on Windows and macOS");
  }
  spdlog::warn("Images sharing a label file name: {}", lines.join("; ").toStdString());
  QMessageBox::warning(
      this, "Images Share Label Files",
      "These images differ only in extension or case and map to the same label file name:\n\n" +
          lines.join("\n") +
          "\n\nImages whose labels are not saved are shown read-only. Rename or remove all but "
          "one image of each group in images/, then close this window and open the project "
          "again (File > Open Project...) to rescan it.");
}

bool MainWindow::IsLabelBlocked(const QString& image) const
{
  return !image.isEmpty() && label_blocked_images_.contains(QFileInfo(image).fileName());
}

QString MainWindow::LabelStemCollisionSaveError(const QString& image) const
{
  const QString owner = LabelStore::FindLabelStemOwner(image, image_list_);
  return QString("%1 shares the label file %2 with %3. Rename or remove one of the images.")
      .arg(QFileInfo(image).fileName(), Labels().RelativeLabelPath(image), owner);
}

bool MainWindow::ReplaceImageMissingFromList(QString* kept_reason)
{
  if (current_image_path_.isEmpty() || current_image_index_ >= 0)
    return true;

  // The polygon being drawn is finished (and auto-saved) as on navigation
  ui->label->FinishCurrentPolygon();
  bool replaced = false;
  if (image_list_.isEmpty())
  {
    replaced = ClearShownImage();
  }
  else
  {
    const int first = SkipUnreadable(0);
    LoadImageAtIndex(first);
    replaced = current_image_index_ == first;
  }
  if (!replaced && kept_reason != nullptr)
  {
    // LoadImageAtIndex reads the image before it asks about unsaved annotations
    const QString first = image_list_.value(SkipUnreadable(0));
    *kept_reason = unreadable_images_.contains(first) ? first + " could not be read"
                                                      : QString("annotations not saved");
  }
  return replaced;
}

bool MainWindow::ClearShownImage()
{
  if (!ConfirmCurrentImageSaved())
    return false;
  // Still the shown image: its statistics CSV is written before it goes
  FlushTemperatureStatsCsv();
  disconnect(ui->label, &PolygonCanvas::PolygonsChanged, this, &MainWindow::AutoSaveCurrentImage);
  ui->label->SetAnnotationSet(nullptr);
  ui->label->setPixmap(QPixmap());
  if (current_artifact_id_ != segcore::kInvalidArtifactId)
  {
    project_core_.RemoveArtifact(current_artifact_id_);
    current_artifact_id_ = segcore::kInvalidArtifactId;
  }
  current_image_path_.clear();
  current_image_index_ = -1;
  image_list_dock_->SetCurrentImage(-1);
  ui->label->update();
  UpdateReviewActions();
  return true;
}

void MainWindow::RemoveCurrentImageFromProject()
{
  if (project_directory_.isEmpty() || current_image_index_ < 0 ||
      current_image_index_ >= image_list_.size())
  {
    QMessageBox::warning(this, "No Image", "Please open an image of a project first.");
    return;
  }
  if (ai_plugin_manager_->IsBatchRunning())
  {
    QMessageBox::warning(this, "Remove Image from Project",
                         "Detection is running on the project images. Wait for it to finish or "
                         "cancel it first.");
    return;
  }

  const QString image_file = image_list_[current_image_index_];
  const LabelStore labels = Labels();
  const QDir project(project_directory_);
  QStringList names;
  for (const QString& path : imageremoval::RelatedFiles(labels, image_file))
  {
    names << "    " + project.relativeFilePath(path);
  }
  QString question = QString(
                         "Remove %1 from the project?\n\nThese files move to a new folder in "
                         "%2/ of the project; moving them back restores the image:\n%3\n")
                         .arg(image_file, imageremoval::kTrashDirectory, names.join('\n'));
  const QString split = project_config_.GetImageSplit(image_file);
  if (!split.isEmpty())
    question += QString("\nIts split assignment (%1) is removed.").arg(split);
  const segcore::IAnnotationSet* set = ui->label->GetAnnotationSet();
  if (set != nullptr && set->GetInProgress() != nullptr)
    question += "\nThe polygon being drawn is discarded.";
  question += "\nUndo history of this image is discarded.";
  const QMessageBox::StandardButton answer =
      QMessageBox::question(this, "Remove Image from Project", question,
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if (answer != QMessageBox::Yes)
    return;

  // The deferred statistics CSV of the image must not be written once its
  // files are in the trash; it is kept only if the image stays.
  const std::optional<PendingStatsCsv> pending_stats_csv = pending_stats_csv_;
  pending_stats_csv_.reset();
  const QString removed_path = current_image_path_;
  const int removed_index = current_image_index_;
  const imageremoval::RemovalResult result = imageremoval::MoveImageToTrash(
      labels, image_file, QDateTime::currentDateTime(), &project_config_);
  if (!result.ok)
  {
    pending_stats_csv_ = pending_stats_csv;
    QMessageBox::critical(this, "Remove Image from Project",
                          "The image was not removed.\n\n" + result.error);
    return;
  }
  // Unsaved edits belonged to the removed image; a later save (Refresh Project)
  // must not write its label file again.
  label_edits_unsaved_.reset();
  spdlog::info("Removed {} from the project: {} file(s) moved to {}", image_file.toStdString(),
               result.moved_files.size(), result.trash_directory.toStdString());

  // The rescan drops the image from image_list_ (and the plugin manager's list)
  // and updates the image counts saved below.
  ScanProjectImages();
  const int next_index = imageremoval::IndexAfterRemoval(removed_index, image_list_.size());
  if (next_index >= 0)
    LoadImageAtIndex(SkipUnreadable(next_index));
  // No image left, or the next one failed to load: nothing of the removed
  // image may stay on screen, where an edit would write its label again.
  if (current_image_path_ == removed_path)
    ClearShownImage();
  UpdateWindowTitle();
  UpdateStatusBar();

  const QString trash = project.relativeFilePath(result.trash_directory);
  if (!SaveProjectConfig())
  {
    QMessageBox::critical(this, "Save Failed",
                          QString("The image was moved to %1, but the project file could not be "
                                  "saved.\n\n%2")
                              .arg(trash, last_save_error_));
    return;
  }
  statusBar()->showMessage(QString("%1 removed; %2 file(s) moved to %3")
                               .arg(image_file)
                               .arg(result.moved_files.size())
                               .arg(trash),
                           kSaveErrorTimeoutMs);
}

// ============================================================================
// AI Plugin System (delegated to AIPluginManager)
// ============================================================================

void MainWindow::RunAutoDetect()
{
  if (IsLabelBlocked(current_image_path_))
  {
    statusBar()->showMessage(LabelStemCollisionSaveError(current_image_path_), kSaveErrorTimeoutMs);
    return;
  }
  ai_plugin_manager_->RunAutoDetect(current_image_path_);
}

void MainWindow::RunTrainModel()
{
  // The split files list the labeled images on disk. Edits are saved as they are made, so
  // only a failed save is retried here: saving always would turn AI detections that are
  // shown for review (.meta) into an approved label.
  if (!ConfirmCurrentImageSaved())
  {
    return;
  }
  ai_plugin_manager_->RunTrainModel();
}

void MainWindow::StopTraining()
{
  if (ai_plugin_manager_->IsTrainingRunning() &&
      ai_plugin_manager_->Ask({"Stop Training",
                               "Stop the running training? Its progress is lost.",
                               "Stop Training", "Keep Running"}))
  {
    ai_plugin_manager_->StopTraining();
  }
}

void MainWindow::RunBatchDetect()
{
  // As in RunTrainModel(): only a failed save is retried, detections under review are not
  // approved by starting a batch.
  if (!ConfirmCurrentImageSaved())
  {
    return;
  }
  ai_plugin_manager_->RunBatchDetect();
}

void MainWindow::ShowBatchProgress(int done, int total, const QString& image_path)
{
  if (batch_progress_ == nullptr)
  {
    batch_progress_ = new QProgressDialog(this);
    batch_progress_->setWindowTitle("Batch Detection");
    batch_progress_->setWindowModality(Qt::NonModal);
    batch_progress_->setAutoClose(false);
    batch_progress_->setAutoReset(false);
    batch_progress_->setMinimumDuration(0);
    // Shown without taking the focus from the canvas, where Esc cancels a polygon
    batch_progress_->setAttribute(Qt::WA_ShowWithoutActivating);
    // Only the button stops the batch; Esc and closing the window just hide it. After the
    // report it reads Close, and an auto-detect started since is not this window's to cancel.
    auto* cancel_button = new QPushButton("Cancel", batch_progress_);
    batch_progress_->setCancelButton(cancel_button);
    connect(cancel_button, &QPushButton::clicked, this,
            [this]()
            {
              const AIPluginManager* manager = ai_plugin_manager_;
              if (manager->IsBatchRunning() && !manager->IsAutoDetectRunning() &&
                  !manager->IsPromptRunning())
              {
                ai_plugin_manager_->CancelBatch();
              }
            });
  }
  batch_progress_->setCancelButtonText("Cancel");
  batch_progress_->setMaximum(std::max(total, 1));
  batch_progress_->setValue(done);
  batch_progress_->setLabelText(image_path.isEmpty()
                                    ? QString("Processed %1 of %2 images").arg(done).arg(total)
                                    : QString("Image %1 of %2: %3")
                                          .arg(done + 1)
                                          .arg(total)
                                          .arg(QFileInfo(image_path).fileName()));
  batch_progress_->show();
}

void MainWindow::ShowBatchReport(const BatchDetectSummary& summary)
{
  if (batch_progress_ == nullptr)
  {
    return;
  }
  const QString report = FormatBatchReport(summary);
  if (report.isEmpty())
  {
    batch_progress_->hide();
    return;
  }
  // The report stays in the progress window, which never blocks the main window
  batch_progress_->setMaximum(std::max(summary.total, 1));
  batch_progress_->setValue(batch_progress_->maximum());
  batch_progress_->setLabelText(report);
  batch_progress_->setCancelButtonText("Close");
  batch_progress_->show();
}

void MainWindow::ShowPluginWizard()
{
  if (project_directory_.isEmpty())
  {
    QMessageBox::warning(this, "No Project",
                         "Please create or open a project first.\n\n"
                         "Use File -> New Project or File -> Open Project.");
    return;
  }

  // Determine wizard context
  WizardContext context = WizardContext::ExistingProject;
  if (project_config_.GetPluginConfig().enabled)
  {
    context = WizardContext::Reconfiguration;
  }

  PluginWizard wizard(this, project_directory_, context);
  int class_count = 1;  // A model has one output per class id up to the highest one
  for (const ProjectClass& project_class : project_config_.GetClasses())
  {
    class_count = std::max(class_count, project_class.id + 1);
  }
  wizard.SetClassCount(class_count);

  if (wizard.exec() == QDialog::Accepted)
  {
    // Get configured plugin from wizard
    PluginConfig new_config = wizard.BuildPluginConfig();

    // Update project configuration
    project_config_.SetPluginConfig(new_config);
    const bool saved = SaveProjectConfig();

    // Update AI plugin manager
    ai_plugin_manager_->SetProjectConfig(&project_config_);
    ai_plugin_manager_->OnPluginConfigChanged();

    if (!saved)
    {
      QMessageBox::warning(this, "Plugin Not Saved",
                           "The plugin is configured for this session, but the project file "
                           "could not be saved:\n" +
                               last_save_error_);
      return;
    }

    QMessageBox::information(this, "Plugin Configured",
                             QString("Plugin '%1' has been configured successfully.\n\n"
                                     "You can now use Tools -> Auto Detect to run AI detection.")
                                 .arg(new_config.name));
  }
}

void MainWindow::PromptModelRegistration()
{
  ai_plugin_manager_->PromptModelRegistration();
}

void MainWindow::RegisterModelManually()
{
  ai_plugin_manager_->RegisterModelManually();
}

// ============================================================================
// Annotation Review
// ============================================================================

void MainWindow::ApproveCurrentAnnotations()
{
  if (current_image_path_.isEmpty())
  {
    QMessageBox::warning(this, "No Image", "Please load an image first.");
    return;
  }

  // The .meta is removed only after the label was written, so a failed save
  // never loses the AI detections. Approving an image without polygons writes
  // an empty label file (reviewed, no objects). The save reports its errors.
  if (!SaveCurrentImageLabels(LabelStore::SaveKind::kExplicit)) return;
  ai_plugin_manager_->DeleteMetaFile(current_image_path_);
  image_list_model_->RefreshImage(current_image_path_);
  UpdateReviewActions();
  statusBar()->showMessage("Annotations approved and saved!", 3000);
  NextUnreviewedImage();
}

void MainWindow::RejectCurrentAnnotations()
{
  if (current_image_path_.isEmpty())
  {
    QMessageBox::warning(this, "No Image", "Please load an image first.");
    return;
  }

  if (IsLabelBlocked(current_image_path_))
  {
    statusBar()->showMessage(LabelStemCollisionSaveError(current_image_path_), kSaveErrorTimeoutMs);
    return;
  }

  // Reject is only for AI detections under review (.meta). Other polygons are removed with
  // Delete and restored with Undo, so the action never touches them.
  const LabelStore labels = Labels();
  if (!labels.HasMeta(current_image_path_))
  {
    UpdateReviewActions();
    statusBar()->showMessage("Nothing to reject: this image has no AI detections under review.",
                             3000);
    return;
  }

  // The review moves on to the next image, so the deletion cannot be undone: always ask.
  QString question = labels.GetLabelState(current_image_path_) == LabelStore::LabelState::kAnnotated
                         ? QString(
                               "This image already has approved labels.\n\n"
                               "Reject the AI detections and delete all %1 polygons?\n"
                               "This cannot be undone.")
                         : QString(
                               "Reject the AI detections and delete all %1 polygons?\n"
                               "This cannot be undone.");
  question = question.arg(ui->label->GetAnnotationCount());
  const segcore::IAnnotationSet* set = ui->label->GetAnnotationSet();
  if (set != nullptr && set->GetInProgress() != nullptr)
    question += "\nThe polygon being drawn is discarded.";
  const QMessageBox::StandardButton answer = QMessageBox::question(
      this, "Reject & Clear", question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if (answer != QMessageBox::Yes)
    return;

  ui->label->DeleteAllPolygons();
  ai_plugin_manager_->DeleteMetaFile(current_image_path_);
  image_list_model_->RefreshImage(current_image_path_);
  UpdateReviewActions();
  statusBar()->showMessage("AI detections rejected. Canvas cleared.", 3000);
  NextUnreviewedImage();
}

void MainWindow::UpdateReviewActions()
{
  ui->actionRejectAnnotations->setEnabled(!current_image_path_.isEmpty() &&
                                          Labels().HasMeta(current_image_path_));
}

void MainWindow::NextUnreviewedImage()
{
  if (image_list_.isEmpty())
  {
    QMessageBox::information(this, "No Images", "No images in project.");
    return;
  }

  const LabelStore labels = Labels();
  int idx = labels.FindNextUnreviewed(image_list_, current_image_index_);
  // Images that cannot be read are passed over, at most one round
  for (int i = 0;
       i < image_list_.size() && idx >= 0 && unreadable_images_.contains(image_list_[idx]); ++i)
    idx = labels.FindNextUnreviewed(image_list_, idx);
  if (idx >= 0 && unreadable_images_.contains(image_list_[idx]))
    idx = -1;
  if (idx >= 0)
  {
    const QString image_path = labels.ImagePath(image_list_[idx]);
    const bool has_meta = labels.HasMeta(image_path);

    LoadImageAtIndex(idx);

    if (IsLabelBlocked(image_path))
    {
      // Its .meta may hold the other image's detections
      statusBar()->showMessage(LabelStemCollisionSaveError(image_path), kSaveErrorTimeoutMs);
    }
    else if (has_meta)
    {
      ai_plugin_manager_->LoadFromMetaFile(image_path);
      UpdateStatusBar();  // the polygon count
      statusBar()->showMessage(
          QString("Reviewing AI detections - Edit and Approve/Reject (Image %1/%2)")
              .arg(idx + 1)
              .arg(image_list_.size()),
          5000);
    }
    else
    {
      statusBar()->showMessage(QString("No detections - Annotate manually (Image %1/%2)")
                                   .arg(idx + 1)
                                   .arg(image_list_.size()),
                               5000);
    }
    return;
  }

  QMessageBox::information(this, "Review Complete",
                           "All images have been reviewed!\n\n"
                           "No unreviewed detections remaining.");
}

void MainWindow::InterpolateBetweenImages()
{
  if (project_directory_.isEmpty() || image_list_.isEmpty())
  {
    QMessageBox::information(this, "Interpolate Between Images",
                             "Please open a project with images first.");
    return;
  }
  if (ai_plugin_manager_->IsBatchRunning())
  {
    QMessageBox::warning(this, "Interpolate Between Images",
                         "Detection is running on the project images. Wait for it to finish or "
                         "cancel it first.");
    return;
  }
  // The current image may be a key frame
  if (!ConfirmCurrentImageSaved())
  {
    return;
  }

  labelinterpolation::Request request;
  request.labels = Labels();
  request.images = image_list_;
  request.blocked_images = label_blocked_images_;
  request.image_size = [this](const QString& image_path)
  { return rawdata::ImageSize(image_path, project_config_.GetRawDataConfig()); };
  const labelinterpolation::Range range =
      labelinterpolation::SuggestRange(request.labels, image_list_, current_image_index_);
  request.first = range.first;
  request.last = range.last;

  InterpolationDialog dialog(std::move(request), this);
  if (dialog.exec() != QDialog::Accepted)
  {
    return;
  }
  const labelinterpolation::Result result = labelinterpolation::Run(dialog.GetRequest());
  spdlog::info("Interpolation: {} images, {} polygons, {} errors", result.written, result.polygons,
               result.errors.size());
  image_list_model_->RefreshAll();
  UpdateReviewActions();

  QMessageBox box(result.errors.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
                  "Interpolate Between Images",
                  DescribeInterpolation(result, true) +
                      "\n\nCheck them with AI Tools > Review > Next Unreviewed.",
                  QMessageBox::Ok, this);
  box.setTextFormat(Qt::PlainText);
  box.exec();
}

void MainWindow::ShowProjectSettings()
{
  SettingsDialog dialog(project_config_, project_directory_, this);

  // Connect signal for model registration
  connect(&dialog, &SettingsDialog::RequestModelRegistration, this, [this, &dialog]() {
    RegisterModelManually();
    // After registration, refresh the model list in the dialog
    dialog.RefreshModelList();
  });

  // Connect signal for plugin wizard
  connect(&dialog, &SettingsDialog::RequestPluginWizard, this, [this, &dialog]() {
    dialog.close();
    ShowPluginWizard();
  });

  if (dialog.exec() == QDialog::Accepted)
  {
    const bool saved = ApplySettingsDialogEdits(dialog.GetConfig(), dialog.PendingClassRemap());
    if (!saved)
    {
      QMessageBox::warning(this, "Settings Not Saved",
                           "The settings apply to this session, but the project file could not "
                           "be saved:\n" +
                               last_save_error_);
      return;
    }
    QMessageBox::information(this, "Settings Saved",
                             "Project settings have been saved successfully.");
  }
}

bool MainWindow::ApplySettingsDialogEdits(const ProjectConfig& config,
                                          const QMap<int, int>& class_remap)
{
  const bool remap_requested = !class_remap.isEmpty() && !project_directory_.isEmpty();
  classids::RewriteResult remap_result;
  // The open image is saved before the classes change, with its classes as they were.
  bool remap_allowed = true;
  if (remap_requested && !SaveOpenImageIfChanged())
  {
    remap_result.errors.append("The open image could not be saved, so no label file was changed: " +
                               last_save_error_);
    remap_allowed = false;
  }
  const bool saved = ApplyProjectConfigEdits(config);
  if (remap_requested && remap_allowed)
  {
    // Label files are rewritten only once the project file holds the new classes: a failed
    // save must not leave label files that no longer match the saved project.
    if (saved)
    {
      remap_result = ApplyClassRemap(class_remap);
    }
    else
    {
      remap_result.errors.append(
          "The project file could not be saved, so no label file was changed: " + last_save_error_);
      statusBar()->showMessage(remap_result.errors.first(), kSaveErrorTimeoutMs);
    }
  }
  ReportClassRemapErrors(remap_result);
  return saved;
}

bool MainWindow::ApplyProjectConfigEdits(const ProjectConfig& config)
{
  const bool raw_data_changed = config.GetRawDataConfig() != project_config_.GetRawDataConfig();
  const bool extensions_changed =
      raw_data_changed || config.GetImageExtensions() != project_config_.GetImageExtensions();
  const auto shows_raw_file = [this]()
  {
    return current_image_index_ >= 0 &&
           rawdata::IsRawFile(current_image_path_, project_config_.GetRawDataConfig());
  };
  const bool raw_file_shown = raw_data_changed && shows_raw_file();
  project_config_ = config;
  ai_plugin_manager_->OnPluginConfigChanged();
  // The image list depends on the extensions; the rescan also updates the statistics saved below.
  if (extensions_changed)
  {
    ScanProjectImages();
    QString kept_reason;
    if (ReplaceImageMissingFromList(&kept_reason))
    {
      const int found = image_list_.size();
      statusBar()->showMessage(QString("%1 image%2 found").arg(found).arg(found == 1 ? "" : "s"),
                               4000);
    }
    else
    {
      statusBar()->showMessage("Image kept: " + kept_reason, kSaveErrorTimeoutMs);
    }
    // A raw data file on screen gets the new grey range; a file shown as values before may be an
    // ordinary picture now
    if (raw_data_changed && current_image_index_ >= 0 && (raw_file_shown || shows_raw_file()))
      LoadImageAtIndex(current_image_index_);
  }
  const bool saved = !project_file_path_.isEmpty() && SaveProjectConfig();

  // Keep the current class if it still exists, otherwise select the first one, so the
  // canvas never keeps drawing with the id of a deleted class.
  const auto& classes = project_config_.GetClasses();
  if (!classes.isEmpty() && FindClassById(classes, current_class_id_) == nullptr)
  {
    OnClassSelected(0);
  }
  // Edited, moved or removed classes are drawn with their new colors right away
  ui->label->SetClassColors(BuildClassColorTable());
  ui->label->update();

  UpdateWindowTitle();
  UpdateStatusBar();
  RefreshClassGuideline();
  return saved;
}

classids::RewriteResult MainWindow::ApplyClassRemap(const QMap<int, int>& mapping)
{
  classids::RewriteResult result;
  if (mapping.isEmpty() || project_directory_.isEmpty())
    return result;
  // The rewrite reads the files: the open image must be on disk first, and the reload below
  // must not drop an edit that was never saved.
  if (!SaveOpenImageIfChanged())
  {
    result.errors.append("The open image could not be saved, so no label file was changed: " +
                         last_save_error_);
    statusBar()->showMessage(result.errors.first(), kSaveErrorTimeoutMs);
    return result;
  }
  result = classids::RewriteClassIds(Labels().LabelsDirectory(), mapping);
  spdlog::info(
      "Removed classes: {} label file(s) changed, {} polygon(s) reassigned, {} deleted, "
      "{} error(s)",
      result.files_changed, result.polygons_reassigned, result.polygons_deleted,
      result.errors.size());
  // The open image shows the rewritten file; its undo history held the old class ids.
  if (current_image_index_ >= 0 && current_image_index_ < image_list_.size())
    LoadImageAtIndex(current_image_index_);
  if (!result.errors.isEmpty())
  {
    statusBar()->showMessage(QString("%1 label file(s) could not be changed: %2")
                                 .arg(result.errors.size())
                                 .arg(result.errors.first()),
                             kSaveErrorTimeoutMs);
  }
  else
  {
    statusBar()->showMessage(QString("Removed classes: %1 polygon(s) reassigned, %2 deleted")
                                 .arg(result.polygons_reassigned)
                                 .arg(result.polygons_deleted),
                             4000);
  }
  return result;
}

void MainWindow::ReportClassRemapErrors(const classids::RewriteResult& result)
{
  if (result.errors.isEmpty())
    return;
  QMessageBox::warning(this, "Label Files Not Changed",
                       "The polygons of the removed classes stay in the files below and "
                       "are shown as \"unknown class <id>\":\n\n" +
                           result.errors.join("\n"));
}

void MainWindow::FitPolygonsToEdges(bool selected_only)
{
  PolygonCanvas* canvas = ui->label;
  if (!canvas->GetEdgeAssist().HasImage() || canvas->GetAnnotationSet() == nullptr)
  {
    QMessageBox::information(this, "Fit to Edges", "Load an image first.");
    return;
  }
  if (canvas->GetAnnotationSet()->GetInProgress() != nullptr)
  {
    QMessageBox::information(this, "Fit to Edges",
                             "Finish (Enter) or cancel (Esc) the polygon being drawn first.");
    return;
  }
  if (selected_only &&
      canvas->GetAnnotationSet()->GetSelectedSegmentId() == segcore::kInvalidSegmentId)
  {
    QMessageBox::information(this, "Fit to Edges",
                             "Select a polygon first, or use Fit All Polygons to Edges.");
    return;
  }

  QApplication::setOverrideCursor(Qt::WaitCursor);
  PolygonCanvas::FitProposal proposal = canvas->ComputeFitProposal(selected_only, false);
  QApplication::restoreOverrideCursor();
  if (proposal.IsEmpty())
  {
    QMessageBox::information(this, "Fit to Edges", "No polygons to fit.");
    return;
  }

  QString label_path;
  if (!project_directory_.isEmpty() && !current_image_path_.isEmpty())
    label_path = Labels().RelativeLabelPath(current_image_path_);

  EdgeFitPreviewDialog dialog(
      canvas->GetPixmap().toImage(),
      [canvas](const QRect& roi, float scale)
      { return canvas->GetEdgeAssist().RenderIsotherms(roi, scale); },
      proposal.before, proposal.after,
      [canvas, selected_only](bool snap_vertices)
      { return canvas->ComputeFitProposal(selected_only, snap_vertices).after; },
      label_path, this);
  dialog.resize(1000, 800);
  if (dialog.exec() != QDialog::Accepted)
  {
    statusBar()->showMessage("Fit to edges cancelled - annotations unchanged", 3000);
    canvas->update();
    return;
  }

  proposal.after = dialog.GetAfter();
  const int changed = canvas->ApplyFitProposal(proposal);
  statusBar()->showMessage(
      changed > 0 ? QString("Fitted %1 polygon(s) to edges (Ctrl+Z to undo)").arg(changed)
                  : QString("Fit to edges: no polygon changed"),
      5000);
}

void MainWindow::SimplifyPolygons(bool selected_only)
{
  const QString title = "Simplify Polygons";
  PolygonCanvas* canvas = ui->label;
  const segcore::IAnnotationSet* set = canvas->GetAnnotationSet();
  if (set != nullptr && set->GetInProgress() != nullptr)
  {
    QMessageBox::information(this, title,
                             "Finish (Enter) or cancel (Esc) the polygon being drawn first.");
    return;
  }
  constexpr double kFirstTolerance = 1.5;
  PolygonCanvas::FitProposal proposal =
      canvas->ComputeSimplifyProposal(selected_only, kFirstTolerance);
  if (proposal.IsEmpty())
  {
    QMessageBox::information(this, title,
                             selected_only ? "Select a polygon first, or use Simplify All Polygons."
                                           : "There are no polygons on this image.");
    return;
  }
  QString label_path;
  if (!project_directory_.isEmpty() && !current_image_path_.isEmpty())
    label_path = Labels().RelativeLabelPath(current_image_path_);
  EdgeFitPreviewDialog dialog(
      canvas->GetPixmap().toImage(), proposal.before, [canvas, selected_only](double tolerance)
      { return canvas->ComputeSimplifyProposal(selected_only, tolerance).after; }, kFirstTolerance,
      label_path, this);
  dialog.resize(1000, 800);
  if (dialog.exec() != QDialog::Accepted)
    return;
  proposal.after = dialog.GetAfter();
  const int changed = canvas->ApplyFitProposal(proposal);
  statusBar()->showMessage(changed > 0
                               ? QString("Simplified %1 polygon(s) (Ctrl+Z to undo)").arg(changed)
                               : QString("Simplify: no polygon changed"),
                           5000);
}

void MainWindow::ShowEdgeAssistSettings()
{
  StoreEdgeLevel();
  PolygonCanvas* canvas = ui->label;
  const EdgeAssistSettings original = canvas->GetEdgeAssist().Settings();
  const bool in_project = !project_directory_.isEmpty() && !project_file_path_.isEmpty();
  QString note;
  if (!in_project)
    note = "No project open: you are editing your defaults (used without a project, for new "
           "projects and for older projects without their own settings).";
  else if (project_config_.HasEdgeAssistSettings())
    note = "Editing this project's settings, stored in the project file: everyone working on "
           "the project gets the same Fit results. Isotherm display options and the "
           "temperature folder are always your own settings.";
  else
    note = "This project has no edge assist settings yet (older project): showing your "
           "defaults. Changing a Fit parameter stores them in the project file; isotherm "
           "display options and the temperature folder stay your own settings.";
  EdgeAssistSettingsDialog dialog(original, canvas->GetOriginalImageSize().width(), this, note,
                                  in_project);
  bool applied = false;
  connect(&dialog, &EdgeAssistSettingsDialog::Applied, this,
          [canvas, &applied](const EdgeAssistSettings& preview)
          {
            canvas->SetEdgeAssistSettings(preview);
            applied = true;
          });
  if (dialog.exec() != QDialog::Accepted)
  {
    // Cancel undoes any preview made with Apply
    if (applied) canvas->SetEdgeAssistSettings(original);
    return;
  }
  const EdgeAssistSettings settings = dialog.GetSettings();
  if (StoreEdgeAssistSettings(original, settings, dialog.SaveAsUserDefaults()))
    canvas->SetEdgeAssistSettings(settings);
  else
    canvas->SetEdgeAssistSettings(original);
}

bool MainWindow::StoreEdgeAssistSettings(const EdgeAssistSettings& original,
                                         const EdgeAssistSettings& settings, bool save_as_defaults)
{
  const bool in_project = !project_directory_.isEmpty() && !project_file_path_.isEmpty();
  const EdgeAssistStoragePlan plan = PlanEdgeAssistStorage(
      original, settings, in_project, project_config_.GetEdgeAssistSettings(), save_as_defaults);
  if (plan.write_project)
  {
    const QJsonObject previous = project_config_.GetEdgeAssistSettings();
    project_config_.SetEdgeAssistSettings(plan.project_block);
    if (!SaveProjectConfig())
    {
      project_config_.SetEdgeAssistSettings(previous);
      QMessageBox::warning(this, "Selection Assistant Settings",
                           "The project file could not be written, so the settings were not "
                           "changed.\n\n" +
                               last_save_error_);
      return false;
    }
  }
  if (plan.save_all_to_user)
    settings.Save();
  else if (plan.save_user_local)
    settings.SaveUserLocal();
  return true;
}

void MainWindow::SetupEdgeLevelBar()
{
  edge_level_bar_ = new EdgeLevelBar(this);
  edge_level_bar_->hide();
  statusBar()->addPermanentWidget(edge_level_bar_);
  PolygonCanvas* canvas = ui->label;
  const auto refresh = [this, canvas]()
  {
    const EdgeAssistSettings& settings = canvas->GetEdgeAssist().Settings();
    const double used = canvas->EdgeMapThreshold();
    edge_level_bar_->ShowThreshold(
        settings.canny_auto_thresholds && used > 0.0 ? used : settings.canny_high,
        settings.canny_auto_thresholds, settings.edge_algorithm == EdgeAssistSettings::kEdgeCanny);
    edge_level_bar_->setVisible(canvas->EdgeMapNeeded() && !canvas->pixmap().isNull());
  };
  connect(canvas, &PolygonCanvas::EdgeMapChanged, this, refresh);

  // What is stored: the settings before the first move of the slider, to go back to on failure
  const auto change = [this, canvas](EdgeAssistSettings settings)
  {
    if (!edge_level_before_)
      edge_level_before_ = canvas->GetEdgeAssist().Settings();
    canvas->SetEdgeAssistSettings(settings);
  };
  connect(edge_level_bar_, &EdgeLevelBar::ThresholdPicked, this,
          [canvas, change](double high)
          {
            EdgeAssistSettings settings = canvas->GetEdgeAssist().Settings();
            settings.canny_auto_thresholds = false;
            settings.canny_high = high;
            settings.canny_low = static_cast<double>(edgefit::kAutoLowRatio) * high;
            change(settings);
          });
  connect(edge_level_bar_, &EdgeLevelBar::AutomaticPicked, this,
          [canvas, change]()
          {
            EdgeAssistSettings settings = canvas->GetEdgeAssist().Settings();
            settings.canny_auto_thresholds = true;
            change(settings);
          });
  connect(edge_level_bar_, &EdgeLevelBar::Settled, this, &MainWindow::StoreEdgeLevel);
}

void MainWindow::StoreEdgeLevel()
{
  if (!edge_level_before_)
    return;
  const EdgeAssistSettings before = *edge_level_before_;
  edge_level_before_.reset();
  if (!StoreEdgeAssistSettings(before, ui->label->GetEdgeAssist().Settings(), false))
    ui->label->SetEdgeAssistSettings(before);
}

void MainWindow::ApplyProjectEdgeAssistSettings()
{
  edge_level_before_.reset();  // belongs to the project shown before
  ui->label->SetEdgeAssistSettings(EdgeAssistSettings::ForProject(
      project_config_.GetEdgeAssistSettings(), EdgeAssistSettings::Load()));
}

void MainWindow::UpdateTemperatureStatsCsv(const QString& label_path, bool label_written,
                                           bool has_labels)
{
  EdgeAssist& assist = ui->label->GetEdgeAssist();
  const bool enabled = assist.Settings().export_stats_csv;
  // Loading the temperature data is only needed when the CSV may be written
  const bool real_temperatures = enabled && label_written && has_labels &&
                                 assist.Source() == EdgeAssist::TemperatureSource::kFile;
  const QString csv_path = EdgeAssist::StatsCsvPathForLabel(label_path);
  const auto make_csv = [this, &assist]() -> std::optional<QString>
  {
    if (ui->label->GetAnnotationSet() == nullptr) return std::nullopt;
    const auto rows = assist.PolygonStats(ui->label->GetAnnotationSet()->GetSegments(),
                                          ClassNamesById(project_config_.GetClasses()));
    if (!rows.has_value()) return std::nullopt;
    return assist.StatsCsv(*rows);
  };
  QString error;
  if (!ApplyStatsCsvAction(csv_path,
                           DecideStatsCsvAction(label_written, has_labels, enabled,
                                                real_temperatures),
                           make_csv, &error))
    statusBar()->showMessage(csv_path + ": " + error, kSaveErrorTimeoutMs);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
  StoreEdgeLevel();
  // A training may have run for hours: closing kills it only when the user agrees
  if (ai_plugin_manager_->IsTrainingRunning() &&
      !ai_plugin_manager_->Ask({"Training Running",
                                "A training is running. Closing the window stops it and its "
                                "progress is lost.",
                                "Stop Training and Close", "Keep Window Open"}))
  {
    event->ignore();
    return;
  }
  // As on navigation: the polygon being drawn is finished (and auto-saved), and a failed
  // save is retried or decided by the user before the annotations are lost.
  ui->label->FinishCurrentPolygon();
  if (!ConfirmCurrentImageSaved())
  {
    event->ignore();
    return;
  }
  // The window is not deleted on close: no plugin may keep running behind it
  ai_plugin_manager_->StopTraining();
  ai_plugin_manager_->StopPlugins();
  if (batch_progress_ != nullptr)
  {
    batch_progress_->hide();
  }
  FlushTemperatureStatsCsv();
  closed_ = true;
  QMainWindow::closeEvent(event);
}

void MainWindow::FlushTemperatureStatsCsv()
{
  if (!pending_stats_csv_.has_value()) return;
  const PendingStatsCsv pending = *pending_stats_csv_;
  pending_stats_csv_.reset();
  UpdateTemperatureStatsCsv(pending.label_path, pending.label_written, pending.has_labels);
}

void MainWindow::ShowTemperatureStatistics()
{
  PolygonCanvas* canvas = ui->label;
  EdgeAssist& assist = canvas->GetEdgeAssist();
  const PixelValues* pixel_values = assist.ImagePixelValues();
  const QString title =
      pixel_values != nullptr ? "Pixel Value Statistics" : "Temperature Statistics";
  if (!assist.HasImage() || canvas->GetAnnotationSet() == nullptr)
  {
    QMessageBox::information(this, title, "Load an image first.");
    return;
  }
  QApplication::setOverrideCursor(Qt::WaitCursor);
  const auto computed = assist.PolygonStats(canvas->GetAnnotationSet()->GetSegments(),
                                            ClassNamesById(project_config_.GetClasses()));
  QApplication::restoreOverrideCursor();
  if (!computed.has_value())
  {
    const QString reason = assist.FallbackReason();
    QMessageBox::warning(this, title,
                         "The statistics could not be computed: no temperature data matching "
                         "the image" +
                             (reason.isEmpty() ? QString(" (see the log).") : ":\n" + reason));
    return;
  }
  const auto& rows = *computed;
  if (rows.empty())
  {
    QMessageBox::information(this, title,
                             "No polygons (with at least 3 points) in the current image.");
    return;
  }

  TemperatureStatsView view;
  view.real_temperatures = assist.Source() == EdgeAssist::TemperatureSource::kFile;
  if (pixel_values != nullptr)
    view.pixel_value_unit = pixel_values->unit;
  view.source = assist.FieldSourceDescription();
  view.fallback_reason = assist.FallbackReason();
  view.ring = assist.StatsRingDescription();
  view.selected_row =
      EdgeAssist::RowOfSegment(rows, canvas->GetAnnotationSet()->GetSelectedSegmentId());
  view.csv = assist.StatsCsv(rows);
  // Next to the label file in a project, next to the image otherwise; never the
  // auto-save export's own file, which that export may delete
  view.csv_path = EdgeAssist::ManualStatsCsvPath(
      project_directory_.isEmpty() ? current_image_path_ : Labels().LabelPath(current_image_path_),
      pixel_values != nullptr);
  TemperatureStatsDialog dialog(rows, view, this);
  dialog.exec();
}

void MainWindow::ShowProjectStatistics()
{
  QString stats = GetProjectStatistics();

  QDialog dialog(this);
  dialog.setWindowTitle("Project Statistics");
  dialog.setMinimumSize(700, 600);

  QVBoxLayout* layout = new QVBoxLayout(&dialog);

  QTextEdit* text = new QTextEdit(&dialog);
  text->setReadOnly(true);
  text->setHtml(stats);
  layout->addWidget(text);

  // Progress bar
  int total = image_list_.size();
  int labeled = Labels().CountApproved(image_list_);

  QProgressBar* progress = new QProgressBar(&dialog);
  progress->setRange(0, total);
  progress->setValue(labeled);
  progress->setFormat(QString("%v/%m (%p%) labeled"));
  layout->addWidget(progress);

  QPushButton* close_btn = new QPushButton("Close", &dialog);
  connect(close_btn, &QPushButton::clicked, &dialog, &QDialog::accept);
  layout->addWidget(close_btn);

  dialog.exec();
}

void MainWindow::UpdateStatusBar()
{
  RefreshObjectList();

  // Left: Current action (with split info if enabled)
  int polygon_count = ui->label->GetAnnotationCount();
  QString left_text;

  if (!image_list_.isEmpty() && current_image_index_ >= 0 && project_config_.IsSplitEnabled())
  {
    QString img_name = image_list_[current_image_index_];
    QString split = project_config_.GetImageSplit(img_name);
    if (!split.isEmpty())
    {
      left_text = QString("(%1) ").arg(split);
    }
  }

  if (polygon_count > 0)
  {
    left_text += QString("%1 polygon%2").arg(polygon_count).arg(polygon_count == 1 ? "" : "s");
    // Polygons whose class id no class has: drawn in the fallback color, so say why
    QMap<int, int> class_counts;
    if (const auto* set = ui->label->GetAnnotationSet(); set != nullptr)
    {
      for (const segcore::Segment& seg : set->GetSegments())
        class_counts[seg.class_id]++;
    }
    const QString unknown = UnknownClassSummary(project_config_.GetClasses(), class_counts);
    if (!unknown.isEmpty())
      left_text += " (" + unknown + ")";
  }
  else
  {
    left_text += "No polygons";
  }
  status_left_->setText(left_text);

  // Center: Image info
  if (!image_list_.isEmpty() && current_image_index_ >= 0)
  {
    QString img_name = image_list_[current_image_index_];
    QString annotated;
    switch (Labels().GetLabelState(img_name))
    {
      case LabelStore::LabelState::kUntouched:
        break;
      case LabelStore::LabelState::kReviewedEmpty:
        annotated = " - Reviewed, no objects";
        break;
      case LabelStore::LabelState::kAnnotated:
        annotated = " - Annotated";
        break;
    }
    // Persistent marker; the load warning is only a timed message
    const QString unreadable =
        unreadable_label_lines_ > 0
            ? QString(" (%1 unreadable label line(s))").arg(unreadable_label_lines_)
            : QString();
    QPixmap pixmap = ui->label->GetPixmap();
    QString blocked;
    if (IsLabelBlocked(img_name))
    {
      blocked = QString(" [labels not saved: shared name with %1]")
                    .arg(LabelStore::FindLabelStemOwner(img_name, image_list_));
    }
    status_center_->setText(QString("Image %1/%2%3 - %4 (%5x%6)%7")
                                .arg(current_image_index_ + 1)
                                .arg(image_list_.size())
                                .arg(annotated + unreadable)
                                .arg(img_name)
                                .arg(pixmap.width())
                                .arg(pixmap.height())
                                .arg(blocked));
  }
  else
  {
    status_center_->setText("No image loaded");
  }

  // Right: Class info (current_class_id_ is a class id, not a list position)
  const QString class_text = ClassPositionText(project_config_.GetClasses(), current_class_id_);
  if (!class_text.isEmpty())
  {
    status_right_->setText("Class: " + class_text);
  }
  else
  {
    status_right_->setText("Select 1-9 key to activate class");
  }
}

QString MainWindow::ClassGuidelineTooltip() const
{
  return ClassGuidelineWindow::TooltipHtml(project_config_, project_directory_, current_class_id_);
}

void MainWindow::RefreshClassGuideline()
{
  if (guideline_window_ != nullptr && guideline_window_->isVisible())
  {
    guideline_window_->ShowClass(project_config_, project_directory_, current_class_id_);
  }
}

void MainWindow::ToggleClassGuideline()
{
  if (guideline_window_ != nullptr && guideline_window_->isVisible())
  {
    guideline_window_->hide();
    return;
  }
  if (guideline_window_ == nullptr)
  {
    guideline_window_ = new ClassGuidelineWindow(this);
    guideline_window_->move(mapToGlobal(QPoint(width() - guideline_window_->width() - 20, 80)));
  }
  guideline_window_->ShowClass(project_config_, project_directory_, current_class_id_);
}

QString MainWindow::GetProjectStatistics() const
{
  QString html;
  html += "<html><body style='font-family: Arial;'>";
  html += "<h2>Project Statistics</h2>";
  html += "<hr>";

  // Image statistics
  int total_images = image_list_.size();
  // Count polygons per class and the images that use each class
  const LabelStore::Statistics label_stats = Labels().ComputeStatistics(image_list_);
  const int labeled_images = label_stats.labeled_images;
  const int unlabeled_images = label_stats.unlabeled_images;
  const int empty_images = label_stats.empty_images;
  const QMap<int, int>& class_polygon_counts = label_stats.class_polygon_counts;
  const QMap<int, QSet<QString>>& class_image_counts = label_stats.class_image_counts;
  const auto& classes = project_config_.GetClasses();

  html += "<h3>📊 Images</h3>";
  html += "<table border='0' cellpadding='4'>";
  html += QString("<tr><td><b>Total images:</b></td><td>%1</td></tr>").arg(total_images);
  html += QString("<tr><td><b>Labeled images:</b></td><td>%1 (%2%)</td></tr>")
              .arg(labeled_images)
              .arg(total_images > 0 ? QString::number(labeled_images * 100.0 / total_images, 'f', 1)
                                    : "0.0");
  html += QString("<tr><td><b>&nbsp;&nbsp;of which reviewed, no objects:</b></td><td>%1</td></tr>")
              .arg(empty_images);
  html += QString("<tr><td><b>Unlabeled images:</b></td><td>%1 (%2%)</td></tr>")
              .arg(unlabeled_images)
              .arg(total_images > 0 ? QString::number(unlabeled_images * 100.0 / total_images, 'f', 1)
                                    : "0.0");
  html += "</table>";

  // Dataset splits
  if (project_config_.IsSplitEnabled())
  {
    const SplitConfig& split_cfg = project_config_.GetSplitConfig();
    int train_count = 0;
    int val_count = 0;
    int test_count = 0;
    
    for (const QString& img : image_list_)
    {
      QString split = project_config_.GetImageSplit(img);
      if (split == "train") train_count++;
      else if (split == "val") val_count++;
      else if (split == "test") test_count++;
    }
    
    html += "<h3>🎯 Dataset Split</h3>";
    html += "<table border='0' cellpadding='4'>";
    html += QString("<tr><td><b>Train:</b></td><td>%1 images (%2% - target: %3%)</td></tr>")
                .arg(train_count)
                .arg(total_images > 0 ? QString::number(train_count * 100.0 / total_images, 'f', 1) : "0.0")
                .arg(QString::number(split_cfg.target_train_ratio * 100, 'f', 0));
    html += QString("<tr><td><b>Validation:</b></td><td>%1 images (%2% - target: %3%)</td></tr>")
                .arg(val_count)
                .arg(total_images > 0 ? QString::number(val_count * 100.0 / total_images, 'f', 1) : "0.0")
                .arg(QString::number(split_cfg.target_val_ratio * 100, 'f', 0));
    html += QString("<tr><td><b>Test:</b></td><td>%1 images (%2% - target: %3%)</td></tr>")
                .arg(test_count)
                .arg(total_images > 0 ? QString::number(test_count * 100.0 / total_images, 'f', 1) : "0.0")
                .arg(QString::number(split_cfg.target_test_ratio * 100, 'f', 0));
    html += "</table>";
  }
  else
  {
    html += "<h3>🎯 Dataset Split</h3>";
    html += "<p><i>Dataset splitting is disabled. Enable it in Project Settings → Dataset Splits.</i></p>";
  }

  // Class statistics
  html += "<h3>🏷️ Classes & Annotations</h3>";
  html += "<table border='1' cellpadding='6' cellspacing='0' style='border-collapse: collapse;'>";
  html += "<tr style='background-color: #f0f0f0;'>"
          "<th>Index</th><th>Class Name</th><th>Color</th><th>Polygons</th><th>Images Used</th></tr>";
  
  int total_polygons = 0;
  // Counts are keyed by class id; the first column is the list position (as in the status bar)
  for (int position = 0; position < classes.size(); ++position)
  {
    const ProjectClass& pc = classes[position];
    int polygon_count = class_polygon_counts.value(pc.id, 0);
    int image_count = class_image_counts.value(pc.id).size();
    total_polygons += polygon_count;
    
    QString color_box = QString("<div style='width:20px;height:20px;background-color:%1;border:1px solid #000;display:inline-block;'></div>")
                            .arg(pc.color.name());
    
    html += QString("<tr><td align='center'>%1</td><td>%2</td><td align='center'>%3</td><td align='center'>%4</td><td align='center'>%5</td></tr>")
                .arg(position + 1)
                .arg(pc.name)
                .arg(color_box)
                .arg(polygon_count)
                .arg(image_count);
  }

  // Ids in label files that no class has, e.g. left by a class removed in an older
  // version: listed so that their polygons are not silently missing from the counts.
  const QList<int> unknown_ids = UnknownClassIds(classes, class_polygon_counts);
  for (const int class_id : unknown_ids)
  {
    const int polygon_count = class_polygon_counts.value(class_id, 0);
    total_polygons += polygon_count;
    html += QString(
                "<tr><td align='center'>-</td><td><i>%1</i></td><td align='center'>-</td>"
                "<td align='center'>%2</td><td align='center'>%3</td></tr>")
                .arg(UnknownClassName(class_id))
                .arg(polygon_count)
                .arg(class_image_counts.value(class_id).size());
  }

  html += QString("<tr style='background-color: #e8e8e8; font-weight: bold;'>"
                  "<td colspan='3' align='right'>Total:</td><td align='center'>%1</td><td align='center'>%2</td></tr>")
              .arg(total_polygons)
              .arg(labeled_images - empty_images);
  html += "</table>";

  // Validation warnings
  html += "<h3>Validation</h3>";
  html += "<table border='0' cellpadding='4'>";

  if (unlabeled_images > 0)
  {
    html += QString(
                "<tr><td>Warning:</td><td><font color='orange'>%1 image%2 without "
                "annotations</font></td></tr>")
                .arg(unlabeled_images)
                .arg(unlabeled_images == 1 ? "" : "s");
  }

  if (classes.isEmpty())
  {
    html += "<tr><td>Warning:</td><td><font color='red'>No classes defined</font></td></tr>";
  }

  if (!unknown_ids.isEmpty())
  {
    html += QString(
                "<tr><td>Warning:</td><td><font color='red'>Polygons with a class id that no "
                "class has: %1</font></td></tr>")
                .arg(UnknownClassSummary(classes, class_polygon_counts).toHtmlEscaped());
  }

  if (unlabeled_images == 0 && !classes.isEmpty())
  {
    html += "<tr><td>OK:</td><td><font color='green'>All images have annotations!</font></td></tr>";
  }

  html += "</table>";
  html += "</body></html>";

  return html;
}

// ============================================================================
// Edit Operations (Undo/Redo/Copy/Paste)
// ============================================================================

void MainWindow::Undo()
{
  ui->label->Undo();
  UpdateStatusBar();
}

void MainWindow::Redo()
{
  ui->label->Redo();
  UpdateStatusBar();
}

void MainWindow::CopyPolygon()
{
  ui->label->CopySelectedPolygon();
  UpdateStatusBar();
}

void MainWindow::PastePolygon()
{
  ui->label->PastePolygon();
  AutoSaveCurrentImage();
  UpdateStatusBar();
}


// ============================================================================
// Help Menu
// ============================================================================

QString MainWindow::KeyboardShortcutsHtml() const
{
  QSet<const QAction*> customizable;
  for (const QAction* action : ShortcutActionMap())
  {
    customizable.insert(action);
  }
  QList<shortcuthelp::Section> sections = shortcuthelp::MenuSections(menuBar(), customizable);
  sections += shortcuthelp::FixedSections();
  return shortcuthelp::BuildHtml(sections);
}

void MainWindow::ShowKeyboardShortcuts()
{
  QDialog* dialog = new QDialog(this);
  dialog->setWindowTitle("Keyboard Shortcuts");
  dialog->resize(600, 500);

  QVBoxLayout* layout = new QVBoxLayout(dialog);

  QTextEdit* text = new QTextEdit();
  text->setReadOnly(true);
  text->setHtml(KeyboardShortcutsHtml());
  layout->addWidget(text);

  QPushButton* close_button = new QPushButton("Close");
  connect(close_button, &QPushButton::clicked, dialog, &QDialog::accept);
  layout->addWidget(close_button);

  dialog->exec();
}

void MainWindow::ShowAboutDialog()
{
  QMessageBox about;
  about.setWindowTitle("About PolySeg");
  about.setTextFormat(Qt::RichText);

  QString text = R"(
<h2>PolySeg</h2>
<p><b>AI-Powered Polygon Segmentation Tool</b></p>
<p>Version %1</p>
<br>
<p>A secure offline desktop application for creating polygon annotations
with universal AI plugin support.</p>
<br>
<p><b>Key Features:</b></p>
<ul>
<li>Interactive polygon drawing with multi-class support</li>
<li>Universal AI plugin system (SMP, Detectron2, custom models)</li>
<li>Train/Val/Test split management</li>
<li>Model version tracking</li>
<li>Batch detection with quality control</li>
<li>Undo/Redo system</li>
<li>Copy/Paste polygons across images</li>
</ul>
<br>
<p><b>License:</b> MIT</p>
<p><b>Author:</b> Lukasz Stachowicz</p>
<p><b>Framework:</b> Qt (LGPL v3)</p>
<br>
<p>Visit: <a href='https://gitlab.com/lustachowicz/PolySeg'>gitlab.com/lustachowicz/PolySeg</a></p>
)";
  // Set in main.cpp from the generated polyseg_version.h.
  text = text.arg(QApplication::applicationVersion().toHtmlEscaped());

  about.setText(text);
  about.setIcon(QMessageBox::Information);
  about.exec();
}

// ============================================================================
// Shortcuts Customization
// ============================================================================

void MainWindow::EditShortcuts()
{
  SettingsDialog* dialog = new SettingsDialog(project_config_, project_directory_, this);
  dialog->SetCurrentTab(dialog->GetShortcutsTabIndex());

  connect(dialog, &SettingsDialog::ShortcutsChanged, this, [this](const QMap<QString, QString>& shortcuts) {
    shortcuts_ = shortcuts;
    ApplyShortcuts();
  });

  // The dialog also shows the project tabs: apply their edits like Project Settings does,
  // otherwise class and guideline edits made here were silently lost.
  if (dialog->exec() == QDialog::Accepted)
  {
    // Without an open project there is no project file to write.
    if (!ApplySettingsDialogEdits(dialog->GetConfig(), dialog->PendingClassRemap()) &&
        !project_file_path_.isEmpty())
    {
      QMessageBox::warning(this, "Settings Not Saved",
                           "The settings apply to this session, but the project file could not "
                           "be saved:\n" +
                               last_save_error_);
    }
  }
  delete dialog;
}

void MainWindow::LoadShortcuts()
{
  // Start from the defaults so a fresh install, and actions added after the user last saved
  // shortcuts, get their keys; stored user shortcuts win.
  shortcuts_ = ShortcutsSettingsTab::DefaultShortcuts();

  QSettings settings("PolySeg", "PolySeg");
  settings.beginGroup("Shortcuts");
  for (const QString& key : settings.childKeys())
  {
    shortcuts_[key] = settings.value(key).toString();
  }
  settings.endGroup();
}

QMap<QString, QAction*> MainWindow::ShortcutActionMap() const
{
  // Keys are the action names of the shortcut settings (ShortcutsSettingsTab::DefaultShortcuts).
  QMap<QString, QAction*> action_map;
  action_map["New Project"] = ui->actionNewProject;
  action_map["Open Project"] = ui->actionOpenProject;
  action_map["Refresh Project"] = ui->actionRefreshProject;
  action_map["Save"] = ui->actionSave;
  action_map["Undo"] = ui->actionUndo;
  action_map["Redo"] = ui->actionRedo;
  action_map["Copy Polygon"] = ui->actionCopy;
  action_map["Paste Polygon"] = ui->actionPaste;
  action_map["Delete Selected"] = ui->actionDelete;
  action_map["Change Class of Selected"] = ui->actionChangeSelectedClass;
  action_map["Join With Polygon"] = ui->actionJoinPolygons;
  action_map["Split Into Polygons"] = ui->actionSplitPolygon;
  action_map["Simplify Polygon"] = ui->actionSimplifyPolygon;
  action_map["Simplify All Polygons"] = ui->actionSimplifyAllPolygons;
  action_map["Move Polygon Left"] = move_polygon_actions_.value("Move Polygon Left");
  action_map["Move Polygon Left 10 px"] = move_polygon_actions_.value("Move Polygon Left 10 px");
  action_map["Move Polygon Right"] = move_polygon_actions_.value("Move Polygon Right");
  action_map["Move Polygon Right 10 px"] = move_polygon_actions_.value("Move Polygon Right 10 px");
  action_map["Move Polygon Up"] = move_polygon_actions_.value("Move Polygon Up");
  action_map["Move Polygon Up 10 px"] = move_polygon_actions_.value("Move Polygon Up 10 px");
  action_map["Move Polygon Down"] = move_polygon_actions_.value("Move Polygon Down");
  action_map["Move Polygon Down 10 px"] = move_polygon_actions_.value("Move Polygon Down 10 px");
  action_map["Zoom In"] = ui->actionZoomIn;
  action_map["Zoom Out"] = ui->actionZoomOut;
  action_map["Reset Zoom"] = ui->actionResetZoom;
  action_map["Fit to Window"] = ui->actionFitToWindow;
  action_map["Hide Polygons"] = ui->actionHidePolygons;
  action_map["Fill Polygons"] = ui->actionFillPolygons;
  action_map["Outlines Only"] = ui->actionOutlinesOnly;
  action_map["Current Class Only"] = ui->actionCurrentClassOnly;
  action_map["Next Class"] = ui->actionNextClass;
  action_map["Previous Class"] = ui->actionPreviousClass;
  action_map["Next Image"] = ui->actionNextImage;
  action_map["Previous Image"] = ui->actionPreviousImage;
  action_map["First Image"] = ui->actionFirstImage;
  action_map["Last Image"] = ui->actionLastImage;
  action_map["Go to Image"] = go_to_image_action_;
  action_map["Next Unlabeled"] = ui->actionNextUnlabeled;
  action_map["Previous Unlabeled"] = ui->actionPreviousUnlabeled;
  action_map["Auto Detect"] = ui->actionAutoDetect;
  action_map["Click to Mask"] = ui->actionClickToMask;
  action_map["Batch Detect"] = ui->actionBatchDetect;
  action_map["Next Unreviewed"] = ui->actionNextUnreviewed;
  action_map["Approve & Save"] = ui->actionApproveAnnotations;
  action_map["Reject & Clear"] = ui->actionRejectAnnotations;
  action_map["Keyboard Shortcuts"] = ui->actionKeyboardShortcuts;
  action_map["Class Guideline"] = ui->actionShowClassGuideline;
  action_map["Show Isotherms"] = ui->actionShowIsotherms;
  action_map["Show Edges"] = ui->actionShowEdges;
  action_map["Value Wand"] = ui->actionValueWand;
  action_map["Snap to Thermal Edge"] = ui->actionGradientSnap;
  action_map["Snap to Polygons"] = ui->actionSnapToPolygons;
  action_map["Move Shared Points"] = ui->actionMoveSharedPoints;
  action_map["Livewire Edges"] = ui->actionLiveWire;
  action_map["Fit Polygon to Edges"] = ui->actionFitSelectedToEdges;
  action_map["Fit All Polygons to Edges"] = ui->actionFitAllToEdges;
  action_map["Temperature Statistics"] = ui->actionTemperatureStatistics;
  return action_map;
}

void MainWindow::ApplyShortcuts()
{
  const QMap<QString, QAction*> action_map = ShortcutActionMap();
  for (auto it = shortcuts_.begin(); it != shortcuts_.end(); ++it)
  {
    if (action_map.contains(it.key()))
    {
      QAction* action = action_map[it.key()];
      if (action)
      {
        action->setShortcut(QKeySequence(it.value()));
        // Tooltips of the form "Name (key) - description" name the key in use.
        static const QRegularExpression kKeyInTip("^([^()]+?)(?: \\(.*?\\))? - ");
        const QString key = action->shortcut().toString(QKeySequence::NativeText);
        const QRegularExpressionMatch tip = kKeyInTip.match(action->toolTip());
        if (tip.hasMatch())
        {
          action->setToolTip(tip.captured(1) + (key.isEmpty() ? "" : " (" + key + ")") + " - " +
                             action->toolTip().mid(tip.capturedLength()));
        }
      }
    }
  }
}

void MainWindow::AddToRecentProjects(const QString& projectPath)
{
  QSettings settings("PolySeg", "PolySeg");
  QStringList recentProjects = settings.value("recentProjects").toStringList();
  
  // Remove if already exists
  recentProjects.removeAll(projectPath);
  
  // Add to front
  recentProjects.prepend(projectPath);
  
  // Keep only 10 most recent
  while (recentProjects.size() > 10)
  {
    recentProjects.removeLast();
  }
  
  settings.setValue("recentProjects", recentProjects);
  settings.setValue("lastProject", projectPath);
  
  UpdateRecentProjectsMenu();
}

void MainWindow::UpdateRecentProjectsMenu()
{
  recent_projects_menu_->clear();
  
  QSettings settings("PolySeg", "PolySeg");
  QStringList recentProjects = settings.value("recentProjects").toStringList();
  
  if (recentProjects.isEmpty())
  {
    QAction* emptyAction = recent_projects_menu_->addAction("No recent projects");
    emptyAction->setEnabled(false);
    return;
  }
  
  for (int i = 0; i < recentProjects.size(); ++i)
  {
    const QString& projectPath = recentProjects[i];
    
    // Check if file still exists
    if (!QFile::exists(projectPath))
    {
      continue;
    }
    
    QFileInfo fileInfo(projectPath);
    QString projectName = fileInfo.dir().dirName();
    
    QAction* action = recent_projects_menu_->addAction(QString("%1. %2").arg(i + 1).arg(projectName));
    action->setData(projectPath);
    
    connect(action, &QAction::triggered, this, &MainWindow::OpenRecentProject);
  }
  
  if (recent_projects_menu_->actions().isEmpty())
  {
    QAction* emptyAction = recent_projects_menu_->addAction("No recent projects");
    emptyAction->setEnabled(false);
  }
}

void MainWindow::OpenRecentProject()
{
  QAction* action = qobject_cast<QAction*>(sender());
  if (!action)
  {
    return;
  }
  
  QString projectFile = action->data().toString();
  
  if (!QFile::exists(projectFile))
  {
    QMessageBox::warning(this, "Error", "Project file not found:\n" + projectFile);
    return;
  }

  OpenProjectInNewWindow(projectFile);
}

void MainWindow::LoadLastProject()
{
  QSettings settings("PolySeg", "PolySeg");
  QString lastProject = settings.value("lastProject").toString();
  
  if (lastProject.isEmpty() || !QFile::exists(lastProject))
  {
    spdlog::info("No last project to load");
    return;
  }
  
  spdlog::info("Loading last project: {}", lastProject.toStdString());

  QString error;
  if (!LoadProjectFile(lastProject, &error))
  {
    // The window stays without a project, so no later save can replace the
    // unreadable file with a default configuration. Startup is not blocked.
    spdlog::warn("Failed to load last project: {}", lastProject.toStdString());
    statusBar()->showMessage("The last project could not be opened: " + error, kSaveErrorTimeoutMs);
    return;
  }

  spdlog::info("Loaded last project: {} with {} images",
               project_config_.GetProjectName().toStdString(), image_list_.size());
}

bool MainWindow::LoadProjectFile(const QString& project_file, QString* error)
{
  // Parse into a local config first: on failure the window keeps its state
  // (normally no project) and never points at a file it could not read.
  ProjectConfig config;
  if (!config.LoadFromFile(project_file, error))
  {
    return false;
  }
  if (config.IsNewerMajorVersion())
  {
    // Opened at startup without asking: a newer project needs the warning of Open Project.
    if (error != nullptr)
    {
      *error = QString(
                   "%1 was written by a newer PolySeg (project version %2). Open it with "
                   "File > Open Project.")
                   .arg(QDir::toNativeSeparators(project_file), config.GetVersion());
    }
    return false;
  }
  ApplyLoadedProject(project_file, config);
  const QString missing = project_config_.MissingFilesWarning();
  if (!missing.isEmpty())
  {
    // Loaded at startup without asking: no dialog before the window is shown.
    spdlog::warn("{}", missing.toStdString());
    // After the window is shown: a message set before is drawn over the status labels.
    QTimer::singleShot(0, this,
                       [this]()
                       {
                         statusBar()->showMessage(
                             "Files this project refers to are missing (model or plugin script); "
                             "see File > Project Settings > AI / Model.",
                             kSaveErrorTimeoutMs);
                       });
  }
  return true;
}

void MainWindow::ApplyLoadedProject(const QString& project_file, ProjectConfig config)
{
  const QString project_dir = QFileInfo(project_file).dir().path();
  config.SetProjectDirectory(project_dir);
  config.StoreModelPathsRelative();
  project_config_ = config;
  project_directory_ = project_dir;
  display_palette_menu_->SetProjectDirectory(project_directory_);
  project_file_path_ = project_file;
  project_file_stamp_ = FileStamp::Capture(project_file);
  project_save_error_.clear();
  ApplyProjectEdgeAssistSettings();

  // Select first class if available
  const auto& classes = project_config_.GetClasses();
  if (!classes.isEmpty())
  {
    OnClassSelected(0);
  }

  ScanProjectImages();
  UpdateWindowTitle();

  // Resume at the image shown last in this project (the first one if it is gone)
  if (!image_list_.isEmpty())
  {
    LoadImageAtIndex(SkipUnreadable(
        imageresume::Restore(QSettings("PolySeg", "PolySeg"), project_file, image_list_)));
  }
}

MainWindow* MainWindow::FindProjectWindow(const QString& project_file)
{
  const QString wanted = QFileInfo(project_file).canonicalFilePath();
  if (wanted.isEmpty())
  {
    return nullptr;
  }
  for (QWidget* widget : QApplication::topLevelWidgets())
  {
    auto* window = qobject_cast<MainWindow*>(widget);
    // A closed window stays in memory with the lists and counts of that time: the project is
    // read again in a new window.
    if (window == nullptr || window->project_file_path_.isEmpty() || window->closed_)
    {
      continue;
    }
    if (QFileInfo(window->project_file_path_).canonicalFilePath() == wanted)
    {
      return window;
    }
  }
  return nullptr;
}

bool MainWindow::ActivateProjectWindow(const QString& project_file)
{
  MainWindow* window = FindProjectWindow(project_file);
  if (window == nullptr)
  {
    return false;
  }
  // One writer per project file: bring the existing window to the front.
  spdlog::info("Project already open, activating its window: {}", project_file.toStdString());
  window->setWindowState((window->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
  window->show();
  window->raise();
  window->activateWindow();
  return true;
}

void MainWindow::ImportDataAsImage()
{
  const bool has_project = !project_directory_.isEmpty();
  const QString filter = "Data Files (*.txt *.asc *.dat *.meta);;All Files (*)";
  QStringList files;
  if (has_project)
  {
    files = QFileDialog::getOpenFileNames(this, "Import Data as Image", QDir::homePath(), filter);
  }
  else
  {
    // Without a project there is no folder to collect a batch in: one file, shown directly.
    const QString file =
        QFileDialog::getOpenFileName(this, "Import Data as Image", QDir::homePath(), filter);
    if (!file.isEmpty())
    {
      files << file;
    }
  }
  if (!files.isEmpty())
  {
    ImportDataFiles(files);
  }
}

void MainWindow::ImportDataFiles(const QStringList& files)
{
  const bool has_project = !project_directory_.isEmpty();

  // The settings dialog shows the size of the first file with a readable header.
  QStringList header_errors;
  int first = 0;
  int width = 0;
  int height = 0;
  for (; first < files.size(); ++first)
  {
    MetadataImporter::ImportError error;
    if (MetadataImporter::ParseHeaderWithError(files[first], width, height, error))
    {
      break;
    }
    header_errors << error.message.simplified();
  }
  if (first == files.size())
  {
    QMessageBox::critical(
        this, "Import Failed",
        files.size() == 1 ? header_errors.first()
                          : QString("None of the %1 files has a readable header.\n\n%2: %3")
                                .arg(files.size())
                                .arg(QFileInfo(files.first()).fileName(), header_errors.first()));
    return;
  }

  MetadataImportSettingsDialog dialog(files[first], width, height, this);
  dialog.SetPaletteSources(thermalpalette::DefaultSources(project_directory_));
  dialog.ShowBatchOptions(files.size(), has_project);
  if (dialog.exec() != QDialog::Accepted)
  {
    return;
  }
  const bool same_settings = dialog.UseSettingsForAllFiles();

  datafileimport::Options options;
  options.settings = dialog.GetSettings();
  if (has_project)
  {
    options.images_dir = project_directory_ + "/images";
    if (dialog.CopySourceFiles())
    {
      options.thermal_dir = project_directory_ + "/" + kImportedTemperatureDir;
    }
    if (project_config_.IsCropEnabled())
    {
      options.project_crop = project_config_.GetCropConfig();
    }
    options.replace_existing = dialog.ReplaceExistingImages();
    options.folder_prefix = project_config_.GetImportPathConfig();
    options.refuse_label_stem_collisions = true;
  }
  else
  {
    options.images_dir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    options.replace_existing = true;  // a scratch copy, rewritten on every import
  }
  MetadataImporter::ImportSettings previous_settings = options.settings;
  datafileimport::Batch batch(options);
  for (int i = 0; i < first; ++i)
  {
    batch.AddFailure(files[i], header_errors[i]);
  }

  // Window-modal progress: setValue() runs the event loop between files (the UI stays
  // responsive and Cancel is seen) while the main window cannot change the project meanwhile.
  std::unique_ptr<QProgressDialog> progress;
  if (files.size() > 1)
  {
    progress = std::make_unique<QProgressDialog>("Importing data files...", "Cancel", 0,
                                                 files.size(), this);
    progress->setWindowTitle("Import Data as Image");
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
  }
  datafileimport::FileResult first_imported;  // shown after the import
  int next = first;
  for (; next < files.size(); ++next)
  {
    if (progress)
    {
      progress->setLabelText(QString("Importing %1 (%2 of %3)")
                                 .arg(QFileInfo(files[next]).fileName())
                                 .arg(next + 1)
                                 .arg(files.size()));
      progress->setValue(next);
      if (progress->wasCanceled())
      {
        break;
      }
    }
    if (next != first && !same_settings)
    {
      MetadataImporter::ImportError error;
      if (!MetadataImporter::ParseHeaderWithError(files[next], width, height, error))
      {
        batch.AddFailure(files[next], error.message.simplified());
        continue;
      }
      MetadataImportSettingsDialog file_dialog(files[next], width, height, this);
      file_dialog.SetPaletteSources(thermalpalette::DefaultSources(project_directory_));
      // Start from the previous file's choices instead of the defaults
      file_dialog.SetInitialSettings(previous_settings);
      if (file_dialog.exec() != QDialog::Accepted)
      {
        break;  // Cancel in the per-file dialog stops the import
      }
      previous_settings = file_dialog.GetSettings();
      batch.SetSettings(previous_settings);
    }
    datafileimport::FileResult result = batch.Import(files[next]);
    if (result.status == datafileimport::Status::kImported && first_imported.image.isNull())
    {
      first_imported = std::move(result);
    }
  }
  const int not_processed = static_cast<int>(files.size()) - next;
  progress.reset();

  const bool any_imported = !first_imported.image.isNull();
  QString warning;
  if (has_project && any_imported)
  {
    ScanProjectImages();
    if (!SaveProjectConfig())
    {
      warning = "\nWarning: project file not saved: " + last_save_error_ + "\n";
    }
    // The shown image rewritten by the batch (Replace) is reloaded in place; otherwise the
    // first imported image is shown.
    const QString shown = QFileInfo(current_image_path_).absoluteFilePath();
    const bool shown_rewritten =
        !current_image_path_.isEmpty() &&
        std::any_of(batch.Results().begin(), batch.Results().end(),
                    [&shown](const datafileimport::FileResult& result)
                    {
                      return result.status == datafileimport::Status::kImported &&
                             QFileInfo(result.image_path).absoluteFilePath() == shown;
                    });
    const int index = shown_rewritten && current_image_index_ >= 0
                          ? current_image_index_
                          : image_list_.indexOf(QFileInfo(first_imported.image_path).fileName());
    if (index >= 0)
    {
      LoadImageAtIndex(index);
    }
  }
  else if (!has_project && any_imported)
  {
    segcore::Artifact art;
    art.payload = segcore::ImageArtifact{qt_adapter::QImageToFrame(first_imported.image),
                                         first_imported.image_path.toStdString()};
    current_artifact_id_ = project_core_.AddArtifact(std::move(art));
    project_core_.SetCurrentArtifact(current_artifact_id_);
    const auto* stored_art = project_core_.GetArtifact(current_artifact_id_);
    ui->label->LoadArtifact(*stored_art);  // the canvas sizes itself for the current zoom
    ui->label->SetAnnotationSet(&project_core_.GetAnnotations(current_artifact_id_));
    ui->label->SetClassColors(BuildClassColorTable());
    current_image_path_ = first_imported.image_path;
    current_image_index_ = -1;
    UpdateReviewActions();
    UpdateWindowTitle();
    UpdateStatusBar();
  }

  const int imported = batch.Count(datafileimport::Status::kImported);
  statusBar()->showMessage(QString("Data files imported: %1 of %2").arg(imported).arg(files.size()),
                           5000);
  if (files.size() == 1)
  {
    const datafileimport::FileResult& result =
        any_imported ? first_imported : batch.Results().first();
    if (result.status == datafileimport::Status::kFailed)
    {
      QMessageBox::critical(this, "Import Failed", result.reason);
      return;
    }
    const QString text =
        result.status == datafileimport::Status::kSkipped
            ? QString(
                  "Not imported: %1.%2\n\nTurn on \"Replace images already in the project\" "
                  "to render it again.")
                  .arg(result.reason,
                       result.note.isEmpty() ? QString() : QString("\nNote: %1.").arg(result.note))
            : QString("Imported as %1 (%2 x %3).\n%4")
                  .arg(QFileInfo(result.image_path).fileName())
                  .arg(result.image.width())
                  .arg(result.image.height())
                  .arg(!has_project ? "No project loaded - image loaded directly."
                       : result.temperature_path.isEmpty()
                           ? "Added to project images."
                           : "Added to project images; temperatures copied to " +
                                 QString(kImportedTemperatureDir) + "/.");
    QMessageBox::information(this, "Import Complete", text + warning);
    return;
  }

  QMessageBox box(imported == 0 ? QMessageBox::Warning : QMessageBox::Information,
                  "Import Complete", batch.Summary(not_processed) + warning, QMessageBox::Ok, this);
  const QString details = batch.Details();
  if (!details.isEmpty())
  {
    box.setInformativeText("Files that were not imported are listed under Show Details.");
    box.setDetailedText(details);
  }
  box.exec();
}
