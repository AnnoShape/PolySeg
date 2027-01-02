// Smoke tests for settings tabs, dialogs and plugin wizard pages.
//
// The tests run on the offscreen platform and never start a process, open a
// network connection or show a blocking modal dialog. Code paths that would do
// so (Python detection on the welcome page, real model downloads, validation
// failures reported through QMessageBox) are deliberately not exercised.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>

#include <cstring>
#include <new>
#include <ostream>
#include <stdexcept>

#include "aimodelsettingstab.h"
#include "aipluginmanager.h"
#include "edgeassistdialogs.h"
#include "edgelevelbar.h"
#include "importexportsettingstab.h"
#include "mainwindow.h"
#include "metadataimportsettingsdialog.h"
#include "modelcomparisondialog.h"
#include "modelregistrationdialog.h"
#include "plugincommand.h"
#include "pluginrunner.h"
#include "pluginwizard.h"
#include "polygoncanvas.h"
#include "projectconfig.h"
#include "projectsettingstab.h"
#include "pythonenvironmentmanager.h"
#include "settingsdialog.h"
#include "shortcuteditdialog.h"
#include "shortcuthelp.h"
#include "shortcutssettingstab.h"
#include "wizardpages/configurationpage.h"
#include "wizardpages/customconfigurationpage.h"
#include "wizardpages/custompluginpage.h"
#include "wizardpages/downloadpage.h"
#include "wizardpages/modelselectionpage.h"
#include "wizardpages/modelselectionpage_detectron2.h"
#include "wizardpages/modelselectionpage_smp.h"
#include "wizardpages/pluginselectionpage.h"
#include "wizardpages/pretrainedmodelpage.h"
#include "wizardpages/pretrainedmodelpage_detectron2.h"
#include "wizardpages/pretrainedmodelpage_smp.h"
#include "wizardpages/summarypage.h"
#include "wizardpages/welcomepage.h"

// Readable failure output for configuration comparisons.
void PrintTo(const QJsonObject& json, std::ostream* os)
{
  *os << QJsonDocument(json).toJson(QJsonDocument::Compact).toStdString();
}

namespace
{

// Looks up a named child widget; a missing widget means the .ui file and the
// test disagree, which is reported as a test failure (gtest catches the throw).
template <typename T>
T* Child(const QObject* parent, const char* name)
{
  T* child = parent->findChild<T*>(QString::fromLatin1(name));
  if (child == nullptr)
  {
    throw std::runtime_error(std::string("missing child widget: ") + name);
  }
  return child;
}

// Serialized form of a configuration without the volatile "modified" stamp.
QJsonObject ConfigJson(ProjectConfig& config)
{
  QTemporaryDir dir;
  const QString path = dir.filePath("project.json");
  if (!config.SaveToFile(path))
  {
    throw std::runtime_error("cannot save project config");
  }
  QFile file(path);
  file.open(QIODevice::ReadOnly);
  QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();
  json.remove("modified");
  return json;
}

// A configuration where every field a settings tab edits differs from the
// defaults, so a tab that drops or rewrites a value fails the round trip.
ProjectConfig MakeNonDefaultConfig()
{
  ProjectConfig config;
  config.SetProjectName("Thermal study");
  config.SetAnnotationType(AnnotationType::BoundingBox);
  config.AddClass("leg", QColor(10, 20, 30));
  config.AddClass("foot", QColor(200, 100, 50));

  PluginConfig plugin;
  plugin.enabled = true;
  plugin.name = "Detector";
  plugin.env_setup = "source venv/bin/activate";
  plugin.command = "python3";
  plugin.script_path = "plugins/detector.py";
  plugin.detect_args = "detect --image {image}";
  plugin.train_args = "train --data {dataset}";
  plugin.serve_args = "serve --conf {confidence}";
  plugin.startup_timeout_s = 300;
  plugin.image_timeout_s = 10;
  plugin.settings["confidence"] = "0.4";
  plugin.settings["device"] = "cpu";
  plugin.plugin_id = "smp";
  plugin.architecture = "Unet";
  plugin.backbone = "resnet34";
  config.SetPluginConfig(plugin);

  SplitConfig split;
  split.enabled = true;
  // Ratios the UI can produce (whole percent) that are not exact in binary.
  split.target_train_ratio = 0.57;
  split.target_val_ratio = 0.29;
  split.target_test_ratio = 0.14;
  split.hash_salt = "fixed-salt";
  config.SetSplitConfig(split);

  CropConfig crop;
  crop.enabled = true;
  crop.x = 12;
  crop.y = 34;
  crop.width = 320;
  crop.height = 240;
  config.SetCropConfig(crop);

  ImportPathConfig import_path;
  import_path.base_path = "/data/images";
  import_path.skip_folders = {"BMP", "raw"};
  config.SetImportPathConfig(import_path);
  config.SetImageExtensions({"png", "tiff"});

  ModelVersion model;
  model.name = "model_v1";
  model.path = "models/v1.pt";
  model.timestamp = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5));
  model.training_images_count = 42;
  model.notes = "baseline";
  config.AddModelVersion(model);
  model.name = "model_v2";
  model.path = "models/v2.pt";
  config.AddModelVersion(model);

  config.SetImageSplit("a.png", "train");
  config.SetImageSplit("b.png", "test");
  return config;
}

// Loads `config` into the tab, saves it back into the same object and checks
// that nothing changed. The tab is bound to `config`, as in SettingsDialog.
void ExpectRoundTrip(BaseSettingsTab& tab, ProjectConfig& config)
{
  const QJsonObject before = ConfigJson(config);
  tab.LoadFromConfig(config);
  tab.SaveToConfig(config);
  EXPECT_EQ(ConfigJson(config), before);
}

// Action names that MainWindow::ApplyShortcuts maps to QActions, read from
// the source so that a new action without a default shortcut fails the test.
QStringList MainWindowShortcutActions()
{
  QFile file(QStringLiteral(POLYSEG_SOURCE_DIR "/src/mainwindow.cpp"));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    throw std::runtime_error("cannot read src/mainwindow.cpp");
  }
  const QString source = QString::fromUtf8(file.readAll());
  static const QRegularExpression kEntry(R"re(action_map\["([^"]+)"\]\s*=)re");
  QStringList names;
  for (auto it = kEntry.globalMatch(source); it.hasNext();)
  {
    names.append(it.next().captured(1));
  }
  return names;
}

}  // namespace

// ---------------------------------------------------------------------------
// Settings tabs

TEST(ProjectSettingsTabTest, RoundTripKeepsConfig)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ProjectSettingsTab tab(config, "/tmp/project");
  ExpectRoundTrip(tab, config);
}

TEST(ProjectSettingsTabTest, LoadShowsConfigValues)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ProjectSettingsTab tab(config, "/tmp/project");
  tab.LoadFromConfig(config);

  EXPECT_EQ(Child<QLineEdit>(&tab, "project_name_edit_")->text(), "Thermal study");
  // The annotation type is not shown: drawing is always polygons.
  EXPECT_EQ(tab.findChild<QComboBox*>("annotation_type_combo_"), nullptr);
  auto* table = Child<QTableWidget>(&tab, "classes_table_");
  ASSERT_EQ(table->rowCount(), 2);
  EXPECT_EQ(table->item(0, 1)->text(), "leg");
  EXPECT_EQ(table->item(1, 1)->text(), "foot");
  EXPECT_EQ(table->item(1, 2)->background().color(), QColor(200, 100, 50));
}

TEST(ProjectSettingsTabTest, SaveWritesEditedValues)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ProjectSettingsTab tab(config, "/tmp/project");
  tab.LoadFromConfig(config);
  Child<QLineEdit>(&tab, "project_name_edit_")->setText("Renamed");
  tab.SaveToConfig(config);

  EXPECT_EQ(config.GetProjectName(), "Renamed");
  // Kept as loaded from the project file.
  EXPECT_EQ(config.GetAnnotationType(), AnnotationType::BoundingBox);
}

// Labels are saved after every edit; the auto-save group was never read or written.
TEST(ProjectSettingsTabTest, HasNoAutoSaveSettings)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ProjectSettingsTab tab(config, "/tmp/project");
  EXPECT_EQ(tab.findChild<QWidget*>("auto_save_group_"), nullptr);
  EXPECT_EQ(tab.findChild<QCheckBox*>("auto_save_checkbox_"), nullptr);
  EXPECT_EQ(tab.findChild<QSpinBox*>("auto_save_interval_spinbox_"), nullptr);
}

// The images/ and labels/ folders are fixed (MainWindow, LabelStore); the editable custom
// paths were never saved.
TEST(ProjectSettingsTabTest, HasNoCustomFolderPaths)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ProjectSettingsTab tab(config, "/tmp/project");
  EXPECT_EQ(tab.findChild<QWidget*>("paths_group_"), nullptr);
  EXPECT_EQ(tab.findChild<QLineEdit*>("images_folder_edit_"), nullptr);
  EXPECT_EQ(tab.findChild<QLineEdit*>("labels_folder_edit_"), nullptr);
}

TEST(AIModelSettingsTabTest, RoundTripKeepsConfig)
{
  ProjectConfig config = MakeNonDefaultConfig();
  AIModelSettingsTab tab(config, "/tmp/project");
  ExpectRoundTrip(tab, config);
}

TEST(AIModelSettingsTabTest, RoundTripKeepsDefaultConfig)
{
  ProjectConfig config;
  AIModelSettingsTab tab(config, "/tmp/project");
  ExpectRoundTrip(tab, config);
}

TEST(AIModelSettingsTabTest, LoadShowsConfigValues)
{
  ProjectConfig config = MakeNonDefaultConfig();
  AIModelSettingsTab tab(config, "/tmp/project");
  tab.LoadFromConfig(config);

  EXPECT_TRUE(Child<QCheckBox>(&tab, "plugin_enabled_checkbox_")->isChecked());
  EXPECT_EQ(Child<QLineEdit>(&tab, "plugin_command_edit_")->text(), "python3");
  EXPECT_EQ(Child<QLineEdit>(&tab, "plugin_serve_args_edit_")->text(), "serve --conf {confidence}");
  EXPECT_EQ(Child<QSpinBox>(&tab, "plugin_startup_timeout_spin_")->value(), 300);
  EXPECT_EQ(Child<QSpinBox>(&tab, "plugin_image_timeout_spin_")->value(), 10);
  EXPECT_EQ(Child<QTableWidget>(&tab, "plugin_settings_table_")->rowCount(), 2);
  EXPECT_EQ(Child<QTableWidget>(&tab, "model_versions_table_")->rowCount(), 2);
  EXPECT_EQ(Child<QSlider>(&tab, "train_ratio_slider_")->value(), 57);
  EXPECT_EQ(Child<QSlider>(&tab, "val_ratio_slider_")->value(), 29);
  EXPECT_EQ(Child<QSlider>(&tab, "test_ratio_slider_")->value(), 14);
}

TEST(AIModelSettingsTabTest, LoadShowsGivenConfigNotBoundOne)
{
  ProjectConfig bound;
  AIModelSettingsTab tab(bound, "/tmp/project");
  tab.LoadFromConfig(MakeNonDefaultConfig());

  auto* settings = Child<QTableWidget>(&tab, "plugin_settings_table_");
  ASSERT_EQ(settings->rowCount(), 2);
  EXPECT_EQ(settings->item(0, 0)->text(), "confidence");
  auto* models = Child<QTableWidget>(&tab, "model_versions_table_");
  ASSERT_EQ(models->rowCount(), 2);
  EXPECT_EQ(models->item(1, 0)->text(), "model_v2");
}

TEST(AIModelSettingsTabTest, SaveWritesEditedValues)
{
  ProjectConfig config = MakeNonDefaultConfig();
  AIModelSettingsTab tab(config, "/tmp/project");
  tab.LoadFromConfig(config);
  Child<QLineEdit>(&tab, "plugin_name_edit_")->setText("Other");
  Child<QLineEdit>(&tab, "plugin_serve_args_edit_")->setText(" serve --model {model} ");
  Child<QSpinBox>(&tab, "plugin_startup_timeout_spin_")->setValue(60);
  Child<QSpinBox>(&tab, "plugin_image_timeout_spin_")->setValue(5);
  Child<QSlider>(&tab, "val_ratio_slider_")->setValue(30);
  tab.SaveToConfig(config);

  EXPECT_EQ(config.GetPluginConfig().name, "Other");
  EXPECT_EQ(config.GetPluginConfig().serve_args, "serve --model {model}");
  EXPECT_EQ(config.GetPluginConfig().startup_timeout_s, 60);
  EXPECT_EQ(config.GetPluginConfig().image_timeout_s, 5);
  EXPECT_DOUBLE_EQ(config.GetSplitConfig().target_val_ratio, 0.30);
}

// ModelComparisonDialog only shows a placeholder instead of running detection.
TEST(AIModelSettingsTabTest, CompareModelsIsDisabledWithReason)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ASSERT_GE(config.GetModelVersions().size(), 2);
  AIModelSettingsTab tab(config, "/tmp/project");
  tab.LoadFromConfig(config);
  auto* button = Child<QPushButton>(&tab, "compare_models_button_");
  EXPECT_FALSE(button->isEnabled());
  EXPECT_TRUE(button->toolTip().contains("Not available yet"));
}

TEST(ImportExportSettingsTabTest, RoundTripKeepsConfig)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ImportExportSettingsTab tab(config);
  ExpectRoundTrip(tab, config);
}

TEST(ImportExportSettingsTabTest, ExportFormatsRoundTrip)
{
  for (const DatasetExportFormat format :
       {DatasetExportFormat::kSegmentation, DatasetExportFormat::kBoundingBox,
        DatasetExportFormat::kCocoJson, DatasetExportFormat::kMaskPng})
  {
    ProjectConfig config;
    DatasetExportOptions options;
    options.format = format;
    config.SetExportOptions(options);
    ImportExportSettingsTab tab(config);
    ExpectRoundTrip(tab, config);
    // Only the normalized text formats have a precision
    EXPECT_EQ(Child<QSpinBox>(&tab, "coord_precision_spinbox_")->isEnabled(),
              format == DatasetExportFormat::kSegmentation ||
                  format == DatasetExportFormat::kBoundingBox);
  }
}

TEST(ImportExportSettingsTabTest, LoadShowsConfigValues)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ImportExportSettingsTab tab(config);
  tab.LoadFromConfig(config);

  EXPECT_TRUE(Child<QCheckBox>(&tab, "crop_enabled_checkbox_")->isChecked());
  EXPECT_EQ(Child<QSpinBox>(&tab, "crop_x_spinbox_")->value(), 12);
  EXPECT_EQ(Child<QSpinBox>(&tab, "crop_height_spinbox_")->value(), 240);
  EXPECT_EQ(Child<QLineEdit>(&tab, "import_base_path_edit_")->text(), "/data/images");
  EXPECT_EQ(Child<QListWidget>(&tab, "skip_folders_list_")->count(), 2);
  EXPECT_EQ(Child<QLineEdit>(&tab, "image_extensions_edit_")->text(), "png, tiff");
}

TEST(ImportExportSettingsTabTest, SaveParsesImageExtensions)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ImportExportSettingsTab tab(config);
  tab.LoadFromConfig(config);
  auto* edit = Child<QLineEdit>(&tab, "image_extensions_edit_");
  edit->setText(" *.TIF, .webp, png, ?? ");
  tab.SaveToConfig(config);
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"tif", "webp", "png"}));

  edit->clear();
  tab.SaveToConfig(config);
  EXPECT_EQ(config.GetImageExtensions(), (QStringList{"jpg", "jpeg", "png", "bmp"}));
}

// Invalid entries are dropped on save; the dialog shows SaveWarning() so they do not vanish
// silently.
TEST(ImportExportSettingsTabTest, SaveWarningListsRejectedExtensions)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ImportExportSettingsTab tab(config);
  tab.LoadFromConfig(config);
  EXPECT_EQ(tab.SaveWarning(), "");

  auto* edit = Child<QLineEdit>(&tab, "image_extensions_edit_");
  edit->setText("png, ??, j-pg");
  EXPECT_TRUE(tab.SaveWarning().endsWith(": ??, j-pg.")) << tab.SaveWarning().toStdString();
  tab.SaveToConfig(config);
  EXPECT_EQ(config.GetImageExtensions(), QStringList{"png"});
}

TEST(ImportExportSettingsTabTest, NumericTiffFields)
{
  ProjectConfig config;
  RawDataConfig raw;
  raw.auto_range = false;
  raw.range_min = -0.036512;  // the range of an index needs more than two decimals
  raw.range_max = 0.893;
  raw.scale = 0.00341802;
  raw.offset = 149.0;
  raw.unit = "K";
  raw.nodata = 0.0;
  raw.isoline_step = 0.25;
  raw.flir_jpeg = true;
  raw.png16 = true;
  config.SetRawDataConfig(raw);
  ImportExportSettingsTab tab(config);
  tab.LoadFromConfig(config);
  const auto field = [&tab](const char* name) { return tab.findChild<QLineEdit*>(name); };
  auto* scale = field("raw_scale_edit_");
  auto* offset = field("raw_offset_edit_");
  auto* unit = field("raw_unit_edit_");
  auto* nodata = field("raw_nodata_edit_");
  auto* step = field("raw_isoline_step_edit_");
  for (const auto* edit : {scale, offset, unit, nodata, step})
    ASSERT_NE(edit, nullptr);
  EXPECT_EQ(scale->text(), "0.00341802");
  EXPECT_EQ(nodata->text(), "0");  // a set 0 is not the same as an empty field
  tab.SaveToConfig(config);
  EXPECT_EQ(config.GetRawDataConfig(), raw);
  EXPECT_TRUE(tab.SaveWarning().isEmpty()) << tab.SaveWarning().toStdString();

  // Texts that are not usable numbers keep the stored values and are reported
  scale->setText("0");
  offset->setText("abc");
  nodata->setText("none");
  step->setText("-1");
  EXPECT_EQ(tab.SaveWarning().split('\n').size(), 4) << tab.SaveWarning().toStdString();
  tab.SaveToConfig(config);
  EXPECT_EQ(config.GetRawDataConfig(), raw);

  // A decimal comma is accepted; empty fields are the defaults
  scale->setText("0,5");
  offset->clear();
  nodata->clear();
  step->clear();
  unit->setText("mm");
  tab.SaveToConfig(config);
  EXPECT_EQ(config.GetRawDataConfig().scale, 0.5);
  EXPECT_EQ(config.GetRawDataConfig().offset, 0.0);
  EXPECT_FALSE(config.GetRawDataConfig().nodata.has_value());
  EXPECT_EQ(config.GetRawDataConfig().isoline_step, 0.0);
  EXPECT_EQ(config.GetRawDataConfig().unit, "mm");
}

TEST(ImportExportSettingsTabTest, ImageExtensionsTooltipNamesQtPlugins)
{
  ProjectConfig config;
  ImportExportSettingsTab tab(config);
  EXPECT_TRUE(Child<QLineEdit>(&tab, "image_extensions_edit_")
                  ->toolTip()
                  .contains("installed Qt image plugins"));
}

TEST(ShortcutsSettingsTabTest, ProjectConfigRoundTripIsNoOp)
{
  ProjectConfig config = MakeNonDefaultConfig();
  ShortcutsSettingsTab tab;
  ExpectRoundTrip(tab, config);
}

TEST(ShortcutsSettingsTabTest, DefaultExistsForEveryMainWindowAction)
{
  const QStringList actions = MainWindowShortcutActions();
  ASSERT_FALSE(actions.isEmpty()) << "no action_map entries found in mainwindow.cpp";

  ShortcutsSettingsTab tab;
  const QMap<QString, QString> defaults = tab.GetShortcuts();
  for (const QString& action : actions)
  {
    EXPECT_TRUE(defaults.contains(action)) << "no default shortcut for " << action.toStdString();
  }
  for (auto it = defaults.begin(); it != defaults.end(); ++it)
  {
    EXPECT_TRUE(actions.contains(it.key()))
        << "default shortcut for unknown action " << it.key().toStdString();
  }
}

TEST(ShortcutsSettingsTabTest, DefaultsAreValidAndUnique)
{
  ShortcutsSettingsTab tab;
  const QMap<QString, QString> defaults = tab.GetShortcuts();
  QMap<QString, QString> owner;
  for (auto it = defaults.begin(); it != defaults.end(); ++it)
  {
    // An empty default means the action is unbound until the user assigns a key.
    if (it.value().isEmpty()) continue;
    EXPECT_FALSE(QKeySequence(it.value()).isEmpty()) << it.key().toStdString();
    EXPECT_FALSE(owner.contains(it.value()))
        << it.value().toStdString() << " used by " << owner.value(it.value()).toStdString()
        << " and " << it.key().toStdString();
    owner[it.value()] = it.key();
  }
}

TEST(ShortcutsSettingsTabTest, SaveAndLoadRoundTripThroughSettings)
{
  QSettings("PolySeg", "PolySeg").remove("Shortcuts");

  ShortcutsSettingsTab first;
  first.LoadShortcuts();
  auto* table = Child<QTableWidget>(&first, "table_");
  EXPECT_EQ(table->rowCount(), first.GetShortcuts().size());

  QSignalSpy spy(&first, &ShortcutsSettingsTab::shortcutsChanged);
  first.SaveShortcuts();
  ASSERT_EQ(spy.count(), 1);

  // A customized value survives, a missing one falls back to its default.
  {
    QSettings settings("PolySeg", "PolySeg");
    settings.setValue("Shortcuts/Save", "Ctrl+Shift+S");
    settings.remove("Shortcuts/Undo");
  }
  ShortcutsSettingsTab second;
  second.LoadShortcuts();
  EXPECT_EQ(second.GetShortcuts().value("Save"), "Ctrl+Shift+S");
  EXPECT_EQ(second.GetShortcuts().value("Undo"), "Ctrl+Z");
  EXPECT_EQ(second.GetShortcuts().size(), first.GetShortcuts().size());

  QSettings("PolySeg", "PolySeg").remove("Shortcuts");
}

TEST(MainWindowShortcutsTest, FreshSettingsApplyEveryDefault)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);

  QStringList bound;
  for (const QAction* action : window.findChildren<QAction*>())
  {
    bound << action->shortcut().toString();
  }
  const QMap<QString, QString> defaults = ShortcutsSettingsTab::DefaultShortcuts();
  for (auto it = defaults.begin(); it != defaults.end(); ++it)
  {
    if (it.value().isEmpty()) continue;
    EXPECT_TRUE(bound.contains(QKeySequence(it.value()).toString()))
        << it.key().toStdString() << " lacks its default " << it.value().toStdString();
  }
}

TEST(MainWindowShortcutsTest, StoredShortcutsWinOverDefaults)
{
  QSettings("PolySeg", "PolySeg").clear();
  QSettings("PolySeg", "PolySeg").setValue("Shortcuts/Save", "Ctrl+Shift+S");
  MainWindow window(nullptr, false);

  auto* save = Child<QAction>(&window, "actionSave");
  EXPECT_EQ(save->shortcut(), QKeySequence("Ctrl+Shift+S"));
  // Actions without a stored value still get their default.
  auto* open = Child<QAction>(&window, "actionOpenProject");
  EXPECT_EQ(open->shortcut(),
            QKeySequence(ShortcutsSettingsTab::DefaultShortcuts().value("Open Project")));

  QSettings("PolySeg", "PolySeg").clear();
}

TEST(MainWindowShortcutsTest, ShowEdgesSitsNextToShowIsotherms)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);

  auto* isotherms = Child<QAction>(&window, "actionShowIsotherms");
  auto* edges = Child<QAction>(&window, "actionShowEdges");
  EXPECT_TRUE(edges->isCheckable());
  EXPECT_FALSE(edges->isChecked());
  EXPECT_EQ(edges->shortcut(), QKeySequence("Ctrl+Shift+I"));
  const QMenu* menu = nullptr;
  for (QObject* o : isotherms->associatedObjects())
    if (auto* m = qobject_cast<QMenu*>(o))
      menu = m;
  ASSERT_NE(menu, nullptr);
  const QList<QAction*> actions = menu->actions();
  const qsizetype at = actions.indexOf(isotherms);
  ASSERT_GE(at, 0);
  ASSERT_LT(at + 1, actions.size());
  EXPECT_EQ(actions[at + 1], edges);
  EXPECT_TRUE(window.KeyboardShortcutsHtml().contains("Show Edges"));
}

TEST(MainWindowShortcutsTest, ValueWandActionFollowsTheCanvas)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);
  auto* wand = Child<QAction>(&window, "actionValueWand");
  auto* canvas = window.findChild<PolygonCanvas*>();
  ASSERT_NE(canvas, nullptr);
  EXPECT_EQ(wand->shortcut(), QKeySequence("W"));
  wand->trigger();
  EXPECT_TRUE(canvas->IsValueWand());
  canvas->SetClickToMask(true);
  EXPECT_FALSE(wand->isChecked());
  EXPECT_TRUE(Child<QAction>(&window, "actionClickToMask")->isChecked());
  EXPECT_TRUE(window.KeyboardShortcutsHtml().contains("Value Wand"));
}

// Help > Keyboard Shortcuts used to be a fixed table that ignored keys changed by the user;
// it is generated from the actions now.
TEST(MainWindowShortcutsTest, HelpShowsCurrentShortcuts)
{
  QSettings("PolySeg", "PolySeg").clear();
  QSettings("PolySeg", "PolySeg").setValue("Shortcuts/Save", "Ctrl+Alt+K");
  MainWindow window(nullptr, false);

  const auto row = [](const QKeySequence& keys, const QString& description)
  { return "<b>" + keys.toString(QKeySequence::NativeText) + "</b></td><td>" + description; };
  QString html = window.KeyboardShortcutsHtml();
  EXPECT_TRUE(html.contains(row(QKeySequence("Ctrl+Alt+K"), "Save"))) << html.toStdString();
  EXPECT_FALSE(html.contains(row(QKeySequence("Ctrl+S"), "Save")));
  EXPECT_TRUE(
      html.contains(row(Child<QAction>(&window, "actionOpenProject")->shortcut(), "Open Project")));
  // A menu action outside the shortcut map, and a map entry without a default key.
  EXPECT_TRUE(html.contains(row(QKeySequence("Ctrl+E"), "Snap to Shown Edges")));
  EXPECT_TRUE(html.contains("<b>(unassigned)</b></td><td>Fit All Polygons to Edges"));
  // Keys that no action carries.
  EXPECT_TRUE(html.contains("<b>Ctrl+Shift+Click</b>"));

  // A key changed while the window is open shows up the next time the page is built.
  Child<QAction>(&window, "actionUndo")->setShortcut(QKeySequence("Alt+U"));
  html = window.KeyboardShortcutsHtml();
  EXPECT_TRUE(html.contains(row(QKeySequence("Alt+U"), "Undo"))) << html.toStdString();

  QSettings("PolySeg", "PolySeg").clear();
}

TEST(ShortcutHelpTest, CleanTextDropsMnemonicsAndEllipsis)
{
  EXPECT_EQ(shortcuthelp::CleanText("&Open Project..."), "Open Project");
  EXPECT_EQ(shortcuthelp::CleanText("Approve && Save"), "Approve & Save");
  EXPECT_EQ(shortcuthelp::CleanText(QString("Export") + QChar(0x2026)), "Export");
  EXPECT_EQ(shortcuthelp::CleanText("Plain"), "Plain");
}

TEST(ShortcutHelpTest, MenuSectionsListKeyedAndCustomizableActionsOnce)
{
  QMenuBar bar;
  QMenu* file = bar.addMenu("&File");
  QAction* save = file->addAction("&Save");
  save->setShortcut(QKeySequence("Ctrl+S"));
  file->addSeparator();
  file->addAction("No key");  // neither a key nor customizable: not listed
  QAction* unassigned = file->addAction("Statistics...");
  QAction* hidden = file->addAction("Hidden");
  hidden->setShortcut(QKeySequence("Ctrl+H"));
  hidden->setVisible(false);
  QMenu* review = file->addMenu("Review");
  QAction* approve = review->addAction("Approve");
  approve->setShortcut(QKeySequence("Ctrl+Return"));
  QMenu* edit = bar.addMenu("Edit");
  edit->addAction(save);  // already listed under File
  edit->addMenu("Empty");

  const QList<shortcuthelp::Section> sections = shortcuthelp::MenuSections(&bar, {unassigned});
  ASSERT_EQ(sections.size(), 2);
  EXPECT_EQ(sections[0].title, "File");
  ASSERT_EQ(sections[0].rows.size(), 2);
  EXPECT_EQ(sections[0].rows[0].keys, QKeySequence("Ctrl+S").toString(QKeySequence::NativeText));
  EXPECT_EQ(sections[0].rows[0].description, "Save");
  EXPECT_EQ(sections[0].rows[1].keys, "");
  EXPECT_EQ(sections[0].rows[1].description, "Statistics");
  EXPECT_EQ(sections[1].title, "File > Review");
  ASSERT_EQ(sections[1].rows.size(), 1);
  EXPECT_EQ(sections[1].rows[0].description, "Approve");
}

TEST(ShortcutHelpTest, BuildHtmlEscapesAndMarksUnassigned)
{
  const QString html =
      shortcuthelp::BuildHtml({{"Edit <b>", {{"Ctrl+<", "Approve & Save"}, {"", "Fit"}}}});
  EXPECT_TRUE(html.contains("<h3>Edit &lt;b&gt;</h3>"));
  EXPECT_TRUE(html.contains("<b>Ctrl+&lt;</b></td><td>Approve &amp; Save"));
  EXPECT_TRUE(html.contains("<b>(unassigned)</b></td><td>Fit"));
}

TEST(ShortcutHelpTest, FixedSectionsHaveKeysAndDescriptions)
{
  const QList<shortcuthelp::Section> sections = shortcuthelp::FixedSections();
  ASSERT_FALSE(sections.isEmpty());
  for (const shortcuthelp::Section& section : sections)
  {
    EXPECT_FALSE(section.rows.isEmpty()) << section.title.toStdString();
    for (const shortcuthelp::Row& row : section.rows)
    {
      EXPECT_FALSE(row.keys.isEmpty());
      EXPECT_FALSE(row.description.isEmpty());
    }
  }
}

// An action defined in mainwindow.ui but added to no menu, toolbar or widget can never be
// triggered (actionLoad, actionAddClass, ... were such leftovers).
TEST(MainWindowActionsTest, EveryUiActionIsReachable)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);

  int checked = 0;
  for (const QAction* action : window.findChildren<QAction*>())
  {
    if (!action->objectName().startsWith("action"))
      continue;
    ++checked;
    EXPECT_FALSE(action->associatedObjects().isEmpty())
        << action->objectName().toStdString() << " is in no menu, toolbar or widget";
  }
  EXPECT_GT(checked, 20);
}

TEST(EdgeLevelBarTest, LevelsAndThresholdsMatch)
{
  EXPECT_DOUBLE_EQ(EdgeLevelBar::ThresholdForLevel(0), 1.0);
  EXPECT_NEAR(EdgeLevelBar::ThresholdForLevel(EdgeLevelBar::kMaxLevel), 0.01, 1e-12);
  for (int level = 0; level <= EdgeLevelBar::kMaxLevel; ++level)
    EXPECT_EQ(EdgeLevelBar::LevelForThreshold(EdgeLevelBar::ThresholdForLevel(level)), level);
  EXPECT_EQ(EdgeLevelBar::LevelForThreshold(0.0), EdgeLevelBar::kMaxLevel);
}

TEST(EdgeLevelBarTest, SliderChangesTheEdgesOfTheShownImage)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);
  auto* canvas = window.findChild<PolygonCanvas*>();
  ASSERT_NE(canvas, nullptr);
  auto* bar = Child<QWidget>(&window, "edge_level_bar");
  auto* slider = Child<QSlider>(&window, "edge_level_slider");
  auto* automatic = Child<QToolButton>(&window, "edge_level_automatic");

  // A strong step at x = 20 and a weak one at x = 40
  QImage image(60, 40, QImage::Format_Grayscale8);
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      image.scanLine(y)[x] = static_cast<uchar>(x < 20 ? 0 : (x < 40 ? 200 : 220));
  canvas->setPixmap(QPixmap::fromImage(image));
  EXPECT_TRUE(bar->isHidden());

  Child<QAction>(&window, "actionSnapToEdges")->setChecked(true);
  EXPECT_FALSE(bar->isHidden());
  EXPECT_TRUE(automatic->isChecked());
  EXPECT_EQ(slider->value(), EdgeLevelBar::LevelForThreshold(canvas->EdgeMapThreshold()));

  const auto edges = [canvas]() { return canvas->GetEdgeAssist().Settings(); };
  slider->setValue(10);
  EXPECT_FALSE(automatic->isChecked());
  EXPECT_FALSE(edges().canny_auto_thresholds);
  EXPECT_NEAR(canvas->EdgeMapThreshold(), EdgeLevelBar::ThresholdForLevel(10), 1e-6);
  EXPECT_NEAR(edges().canny_low, 0.4 * edges().canny_high, 1e-6);
  slider->setValue(90);
  EXPECT_NEAR(canvas->EdgeMapThreshold(), EdgeLevelBar::ThresholdForLevel(90), 1e-6);

  automatic->click();
  EXPECT_TRUE(edges().canny_auto_thresholds);
  EXPECT_TRUE(EdgeAssistSettings::Load().canny_auto_thresholds);

  Child<QAction>(&window, "actionSnapToEdges")->setChecked(false);
  EXPECT_TRUE(bar->isHidden());
}

TEST(EdgeLevelBarTest, LevelIsStoredWhenTheSliderRests)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);
  auto* canvas = window.findChild<PolygonCanvas*>();
  QPixmap pixmap(40, 40);
  pixmap.fill(Qt::gray);
  canvas->setPixmap(pixmap);
  Child<QAction>(&window, "actionShowEdges")->setChecked(true);
  Child<QSlider>(&window, "edge_level_slider")->setValue(30);
  const double high = EdgeLevelBar::ThresholdForLevel(30);
  EXPECT_TRUE(QTest::qWaitFor(
      [high]() { return std::abs(EdgeAssistSettings::Load().canny_high - high) < 1e-6; }));
  EXPECT_FALSE(EdgeAssistSettings::Load().canny_auto_thresholds);
  QSettings("PolySeg", "PolySeg").clear();
}

// What is shown, what places an outline and what moves between images are menus of their own.
TEST(MainWindowActionsTest, EveryActionIsInOneMenu)
{
  QSettings("PolySeg", "PolySeg").clear();
  MainWindow window(nullptr, false);

  const auto menus_of = [](const QAction* action)
  {
    QStringList names;
    for (QObject* object : action->associatedObjects())
      if (qobject_cast<QMenu*>(object) != nullptr)
        names << object->objectName();
    return names;
  };
  for (const QAction* action : window.findChildren<QAction*>())
    EXPECT_LE(menus_of(action).size(), 1) << action->text().toStdString();

  const QList<std::pair<const char*, const char*>> expected = {
      {"actionShowIsotherms", "menuView"},  {"actionShowEdges", "menuView"},
      {"actionEdgeMapOnly", "menuView"},    {"actionSnapToEdges", "menuEdgeAssist"},
      {"actionLiveWire", "menuEdgeAssist"}, {"actionClickToMask", "menuEdgeAssist"},
      {"actionNextImage", "menuGo"},        {"actionGoToImage", "menuGo"},
      {"actionNextUnlabeled", "menuGo"},    {"actionNextClass", "menuEdit"},
  };
  for (const auto& [action, menu] : expected)
    EXPECT_EQ(menus_of(Child<QAction>(&window, action)), QStringList{menu}) << action;
}

// ---------------------------------------------------------------------------
// Dialogs

TEST(SettingsDialogTest, ConstructionDoesNotChangeConfig)
{
  ProjectConfig config = MakeNonDefaultConfig();
  const QJsonObject before = ConfigJson(config);
  SettingsDialog dialog(config, "/tmp/project");

  EXPECT_EQ(Child<QTabWidget>(&dialog, "tab_widget_")->count(), 4);
  EXPECT_EQ(dialog.GetShortcutsTabIndex(), 3);
  ProjectConfig result = dialog.GetConfig();
  EXPECT_EQ(ConfigJson(result), before);
}

TEST(SettingsDialogTest, SaveWithoutEditsKeepsConfig)
{
  QSettings("PolySeg", "PolySeg").remove("Shortcuts");
  ProjectConfig config = MakeNonDefaultConfig();
  const QJsonObject before = ConfigJson(config);
  SettingsDialog dialog(config, "/tmp/project");
  QSignalSpy shortcuts_spy(&dialog, &SettingsDialog::ShortcutsChanged);

  Child<QPushButton>(&dialog, "save_button_")->click();

  EXPECT_EQ(dialog.result(), QDialog::Accepted);
  EXPECT_EQ(shortcuts_spy.count(), 1);
  ProjectConfig result = dialog.GetConfig();
  EXPECT_EQ(ConfigJson(result), before);
  QSettings("PolySeg", "PolySeg").remove("Shortcuts");
}

// Regression: scrolling a tab changed the value that came under the cursor.
TEST(SettingsDialogTest, WheelDoesNotChangeUnfocusedValues)
{
  ProjectConfig config = MakeNonDefaultConfig();
  SettingsDialog dialog(config, "/tmp/project");

  int checked = 0;
  const auto wheel = [&checked](QWidget* widget, auto value)
  {
    const auto old_value = value();
    for (int delta : {120, -120})
    {
      QWheelEvent event(QPointF(2, 2), widget->mapToGlobal(QPointF(2, 2)), QPoint(),
                        QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
      QApplication::sendEvent(widget, &event);
      EXPECT_EQ(value(), old_value) << widget->objectName().toStdString();
    }
    ++checked;
  };
  for (auto* box : dialog.findChildren<QComboBox*>())
  {
    wheel(box, [box]() { return box->currentIndex(); });
  }
  for (auto* box : dialog.findChildren<QSpinBox*>())
  {
    wheel(box, [box]() { return box->value(); });
  }
  for (auto* box : dialog.findChildren<QDoubleSpinBox*>())
  {
    wheel(box, [box]() { return box->value(); });
  }

  EXPECT_GT(checked, 5);
}

TEST(SettingsDialogTest, SetCurrentTabIgnoresInvalidIndex)
{
  ProjectConfig config;
  SettingsDialog dialog(config, "/tmp/project");
  auto* tabs = Child<QTabWidget>(&dialog, "tab_widget_");
  dialog.SetCurrentTab(dialog.GetShortcutsTabIndex());
  EXPECT_EQ(tabs->currentIndex(), 3);
  dialog.SetCurrentTab(99);
  dialog.SetCurrentTab(-1);
  EXPECT_EQ(tabs->currentIndex(), 3);
  dialog.RefreshModelList();
}

TEST(ShortcutEditDialogTest, ShowsAndClearsCurrentShortcut)
{
  ShortcutEditDialog dialog("Save", "Ctrl+S");
  EXPECT_EQ(dialog.GetKeySequence(), "Ctrl+S");
  EXPECT_TRUE(dialog.windowTitle().contains("Save"));
  Child<QPushButton>(&dialog, "clear_button_")->click();
  EXPECT_TRUE(dialog.GetKeySequence().isEmpty());
}

TEST(ModelRegistrationDialogTest, InitialValues)
{
  ModelRegistrationDialog dialog("/tmp/project", 3, 120);
  EXPECT_EQ(dialog.GetModelName(), "model_v3_120imgs");
  EXPECT_EQ(dialog.GetModelPath(), "models/best.pt");
  EXPECT_EQ(dialog.GetTrainingCount(), 120);
  EXPECT_TRUE(dialog.GetNotes().isEmpty());
}

TEST(ModelRegistrationDialogTest, FilledValuesAreTrimmedAndEmptyPathFallsBack)
{
  ModelRegistrationDialog dialog("/tmp/project", 1, 10);
  Child<QLineEdit>(&dialog, "name_edit_")->setText("  custom  ");
  Child<QLineEdit>(&dialog, "path_edit_")->setText("   ");
  Child<QLineEdit>(&dialog, "count_edit_")->setText("77");
  Child<QTextEdit>(&dialog, "notes_edit_")->setPlainText(" note ");
  EXPECT_EQ(dialog.GetModelName(), "custom");
  EXPECT_EQ(dialog.GetModelPath(), "models/best.pt");
  EXPECT_EQ(dialog.GetTrainingCount(), 77);
  EXPECT_EQ(dialog.GetNotes(), "note");
}

TEST(MetadataImportSettingsDialogTest, InitialStateCoversWholeFile)
{
  MetadataImportSettingsDialog dialog("/data/frame.txt", 320, 240);
  EXPECT_FALSE(Child<QSpinBox>(&dialog, "crop_start_x_spinbox_")->isEnabled());

  const MetadataImporter::ImportSettings settings = dialog.GetSettings();
  EXPECT_DOUBLE_EQ(settings.range_min, 0.0);
  EXPECT_DOUBLE_EQ(settings.range_max, 100.0);
  EXPECT_EQ(settings.out_of_range_handling, MetadataImporter::ImportSettings::CLAMP_TO_BOUNDS);
  EXPECT_FALSE(settings.enable_cropping);
  EXPECT_EQ(settings.crop_end_x, 320);
  EXPECT_EQ(settings.crop_end_y, 240);
}

TEST(MetadataImportSettingsDialogTest, ValidCropIsAccepted)
{
  MetadataImportSettingsDialog dialog("/data/frame.txt", 320, 240);
  Child<QCheckBox>(&dialog, "crop_enabled_checkbox_")->setChecked(true);
  EXPECT_TRUE(Child<QSpinBox>(&dialog, "crop_start_x_spinbox_")->isEnabled());
  Child<QSpinBox>(&dialog, "crop_start_x_spinbox_")->setValue(10);
  Child<QSpinBox>(&dialog, "crop_start_y_spinbox_")->setValue(20);
  Child<QSpinBox>(&dialog, "crop_end_x_spinbox_")->setValue(110);
  Child<QSpinBox>(&dialog, "crop_end_y_spinbox_")->setValue(220);
  Child<QRadioButton>(&dialog, "zero_radio_")->setChecked(true);

  // Valid input: accept() is reached without a warning box.
  Child<QPushButton>(&dialog, "import_button_")->click();
  EXPECT_EQ(dialog.result(), QDialog::Accepted);

  const MetadataImporter::ImportSettings settings = dialog.GetSettings();
  EXPECT_TRUE(settings.enable_cropping);
  EXPECT_EQ(settings.crop_start_x, 10);
  EXPECT_EQ(settings.crop_end_y, 220);
  EXPECT_EQ(settings.out_of_range_handling, MetadataImporter::ImportSettings::SET_TO_ZERO);
  // Invalid ranges and crops report through QMessageBox::warning (modal), so
  // those branches are not exercised here.
}

TEST(MetadataImportSettingsDialogTest, PaletteChoiceRoundTripAndIsRemembered)
{
  QSettings("PolySeg", "PolySeg").remove(MetadataImportSettingsDialog::kLastPaletteKey);
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QDir().mkpath(dir.filePath("palettes"));
  QFile bad(dir.filePath("palettes/bad.json"));
  ASSERT_TRUE(bad.open(QIODevice::WriteOnly));
  bad.write("{\"name\": 1}");
  bad.close();
  const QList<thermalpalette::Source> sources{{":/palettes", "built-in"},
                                              {dir.filePath("palettes"), "project"}};

  MetadataImportSettingsDialog dialog("/data/frame.txt", 320, 240);
  dialog.SetPaletteSources(sources);
  auto* combo = Child<QComboBox>(&dialog, "palette_combo_");
  EXPECT_EQ(combo->currentIndex(), 0);  // None (greyscale)
  EXPECT_FALSE(dialog.GetSettings().palette.has_value());
  EXPECT_TRUE(Child<QLabel>(&dialog, "palette_errors_")->text().contains("bad.json: name:"));

  // An absolute palette ignores the data range: its controls are disabled
  combo->setCurrentIndex(combo->findText("Body (built-in)"));
  EXPECT_FALSE(Child<QDoubleSpinBox>(&dialog, "range_min_spinbox_")->isEnabled());
  EXPECT_FALSE(Child<QRadioButton>(&dialog, "clamp_radio_")->isEnabled());
  // A relative one uses it, with the automatic range on request
  combo->setCurrentIndex(combo->findText("Iron (built-in)"));
  EXPECT_TRUE(Child<QDoubleSpinBox>(&dialog, "range_min_spinbox_")->isEnabled());
  Child<QCheckBox>(&dialog, "auto_range_checkbox_")->setChecked(true);
  EXPECT_FALSE(Child<QDoubleSpinBox>(&dialog, "range_min_spinbox_")->isEnabled());
  EXPECT_FALSE(Child<QLabel>(&dialog, "palette_preview_")->pixmap().isNull());

  Child<QPushButton>(&dialog, "import_button_")->click();
  ASSERT_EQ(dialog.result(), QDialog::Accepted);
  const MetadataImporter::ImportSettings settings = dialog.GetSettings();
  ASSERT_TRUE(settings.palette.has_value());
  EXPECT_EQ(settings.palette->name, "Iron");
  EXPECT_TRUE(settings.auto_range);

  // The next dialog starts with the last palette
  MetadataImportSettingsDialog next("/data/frame.txt", 320, 240);
  next.SetPaletteSources(sources);
  ASSERT_TRUE(next.GetSettings().palette.has_value());
  EXPECT_EQ(next.GetSettings().palette->name, "Iron");
  QSettings("PolySeg", "PolySeg").remove(MetadataImportSettingsDialog::kLastPaletteKey);
}

// The per-file dialog of a batch (same settings off) starts from the previous file's choices
TEST(MetadataImportSettingsDialogTest, InitialSettingsComeFromThePreviousFile)
{
  QSettings("PolySeg", "PolySeg").remove(MetadataImportSettingsDialog::kLastPaletteKey);
  MetadataImporter::ImportSettings previous;
  previous.range_min = 25.5;
  previous.range_max = 39.0;
  previous.out_of_range_handling = MetadataImporter::ImportSettings::SET_TO_MAX;
  previous.auto_range = true;
  previous.enable_cropping = true;
  previous.crop_start_x = 10;
  previous.crop_start_y = 20;
  previous.crop_end_x = 300;
  previous.crop_end_y = 200;
  const thermalpalette::Library library =
      thermalpalette::LoadPalettes({{":/palettes", "built-in"}});
  ASSERT_NE(library.Find("Rainbow"), nullptr);
  previous.palette = *library.Find("Rainbow");

  MetadataImportSettingsDialog dialog("/data/frame2.txt", 320, 240);
  dialog.SetPaletteSources({{":/palettes", "built-in"}});
  dialog.SetInitialSettings(previous);
  const MetadataImporter::ImportSettings settings = dialog.GetSettings();
  EXPECT_DOUBLE_EQ(settings.range_min, 25.5);
  EXPECT_DOUBLE_EQ(settings.range_max, 39.0);
  EXPECT_EQ(settings.out_of_range_handling, MetadataImporter::ImportSettings::SET_TO_MAX);
  EXPECT_TRUE(settings.auto_range);
  ASSERT_TRUE(settings.palette.has_value());
  EXPECT_EQ(settings.palette->name, "Rainbow");
  EXPECT_FALSE(Child<QDoubleSpinBox>(&dialog, "range_min_spinbox_")->isEnabled());
  EXPECT_TRUE(settings.enable_cropping);
  EXPECT_EQ(settings.crop_start_x, 10);
  EXPECT_EQ(settings.crop_end_y, 200);

  // A crop that does not fit a smaller file is dropped; no palette selects None
  previous.palette.reset();
  MetadataImportSettingsDialog small("/data/frame3.txt", 100, 100);
  small.SetPaletteSources({{":/palettes", "built-in"}});
  small.SetInitialSettings(previous);
  EXPECT_FALSE(small.GetSettings().enable_cropping);
  EXPECT_EQ(small.GetSettings().crop_end_x, 100);
  EXPECT_FALSE(small.GetSettings().palette.has_value());
}

TEST(MetadataImportSettingsDialogTest, BatchOptionsDefaults)
{
  MetadataImportSettingsDialog single("/data/frame.txt", 320, 240);
  single.ShowBatchOptions(1, false);
  EXPECT_EQ(single.findChild<QWidget*>("batch_group_"), nullptr);
  EXPECT_TRUE(single.UseSettingsForAllFiles());
  EXPECT_TRUE(single.CopySourceFiles());
  EXPECT_FALSE(single.ReplaceExistingImages());

  MetadataImportSettingsDialog batch("/data/frame.txt", 320, 240);
  batch.ShowBatchOptions(5, true);
  EXPECT_NE(batch.findChild<QWidget*>("batch_group_"), nullptr);
  EXPECT_TRUE(batch.UseSettingsForAllFiles());
  EXPECT_TRUE(batch.CopySourceFiles());
  Child<QCheckBox>(&batch, "same_settings_checkbox_")->setChecked(false);
  Child<QCheckBox>(&batch, "copy_source_checkbox_")->setChecked(false);
  Child<QCheckBox>(&batch, "replace_existing_checkbox_")->setChecked(true);
  EXPECT_FALSE(batch.UseSettingsForAllFiles());
  EXPECT_FALSE(batch.CopySourceFiles());
  EXPECT_TRUE(batch.ReplaceExistingImages());
}

TEST(ModelComparisonDialogTest, ConstructsWithModelsAndTestImages)
{
  QTemporaryDir project_dir;
  ProjectConfig config = MakeNonDefaultConfig();
  ModelComparisonDialog dialog(config, project_dir.path());

  EXPECT_EQ(Child<QComboBox>(&dialog, "model_a_combo_")->count(), 2);
  EXPECT_EQ(Child<QComboBox>(&dialog, "model_b_combo_")->currentIndex(), 1);
  EXPECT_EQ(Child<QComboBox>(&dialog, "image_combo_")->count(), 1);
  EXPECT_TRUE(Child<QPushButton>(&dialog, "compare_button_")->isEnabled());
  // Without test images the constructor shows a modal warning; not exercised.
}

TEST(EdgeAssistSettingsDialogTest, ReturnsTheSettingsItWasGiven)
{
  EdgeAssistSettings in;
  in.isotherm_step = 0.25;
  in.bold_every = 5;
  in.opacity = 0.4;
  in.smoothing_sigma = 1.5;
  in.gray_t_min = 20.0;
  in.gray_t_max = 40.0;
  in.temperature_dir = "/data/temps";
  in.snap_radius = 6.5;
  in.livewire_epsilon = 0.125;
  in.livewire_length_penalty = 0.075;
  in.livewire_margin = 12.0;
  in.simplify_tolerance = 0.75;
  in.fit_max_offset = 8.5;
  in.scale_with_image = false;
  in.reference_width = 640;
  in.edge_algorithm = EdgeAssistSettings::kEdgeLoG;
  in.canny_sigma = 2.5;
  in.wand_offset = -2.25;
  in.canny_auto_thresholds = false;
  in.canny_low = 0.15;
  in.canny_high = 0.45;
  in.edges_on_temperature = false;

  EdgeAssistSettingsDialog dialog(in, 640);
  const EdgeAssistSettings out = dialog.GetSettings();
  EXPECT_DOUBLE_EQ(out.isotherm_step, in.isotherm_step);
  EXPECT_EQ(out.bold_every, in.bold_every);
  EXPECT_DOUBLE_EQ(out.opacity, in.opacity);
  EXPECT_DOUBLE_EQ(out.smoothing_sigma, in.smoothing_sigma);
  EXPECT_DOUBLE_EQ(out.gray_t_min, in.gray_t_min);
  EXPECT_DOUBLE_EQ(out.gray_t_max, in.gray_t_max);
  EXPECT_EQ(out.temperature_dir, in.temperature_dir);
  EXPECT_DOUBLE_EQ(out.snap_radius, in.snap_radius);
  EXPECT_DOUBLE_EQ(out.livewire_epsilon, in.livewire_epsilon);
  EXPECT_DOUBLE_EQ(out.livewire_length_penalty, in.livewire_length_penalty);
  EXPECT_DOUBLE_EQ(out.livewire_margin, in.livewire_margin);
  EXPECT_DOUBLE_EQ(out.simplify_tolerance, in.simplify_tolerance);
  EXPECT_DOUBLE_EQ(out.fit_max_offset, in.fit_max_offset);
  EXPECT_EQ(out.scale_with_image, in.scale_with_image);
  EXPECT_EQ(out.reference_width, in.reference_width);
  EXPECT_EQ(out.edge_algorithm, in.edge_algorithm);
  EXPECT_DOUBLE_EQ(out.canny_sigma, in.canny_sigma);
  EXPECT_DOUBLE_EQ(out.wand_offset, in.wand_offset);
  EXPECT_EQ(out.canny_auto_thresholds, in.canny_auto_thresholds);
  EXPECT_DOUBLE_EQ(out.canny_low, in.canny_low);
  EXPECT_DOUBLE_EQ(out.canny_high, in.canny_high);
  EXPECT_EQ(out.edges_on_temperature, in.edges_on_temperature);
  // LoG has no Canny parameters
  EXPECT_FALSE(Child<QDoubleSpinBox>(&dialog, "canny_sigma")->isEnabled());
  EXPECT_FALSE(Child<QCheckBox>(&dialog, "edges_on_temperature")->isEnabled());
}

TEST(EdgeAssistSettingsDialogTest, CannyControlsFollowAlgorithmAndThresholdMode)
{
  EdgeAssistSettingsDialog dialog(EdgeAssistSettings(), 0);
  auto* algorithm = Child<QComboBox>(&dialog, "edge_algorithm");
  auto* automatic = Child<QCheckBox>(&dialog, "canny_auto");
  auto* low = Child<QDoubleSpinBox>(&dialog, "canny_low");
  auto* high = Child<QDoubleSpinBox>(&dialog, "canny_high");
  // Defaults: Canny with automatic thresholds
  EXPECT_EQ(algorithm->currentData().toInt(), EdgeAssistSettings::kEdgeCanny);
  EXPECT_TRUE(automatic->isEnabled());
  EXPECT_FALSE(low->isEnabled());
  automatic->setChecked(false);
  EXPECT_TRUE(low->isEnabled());
  EXPECT_TRUE(high->isEnabled());

  // Low and high keep low <= high
  high->setValue(0.5);
  low->setValue(0.7);
  EXPECT_DOUBLE_EQ(high->value(), 0.7);
  high->setValue(0.2);
  EXPECT_DOUBLE_EQ(low->value(), 0.2);

  algorithm->setCurrentIndex(algorithm->findData(EdgeAssistSettings::kEdgeLoG));
  EXPECT_FALSE(automatic->isEnabled());
  EXPECT_FALSE(low->isEnabled());
  EXPECT_EQ(dialog.GetSettings().edge_algorithm, EdgeAssistSettings::kEdgeLoG);
}

TEST(EdgeAssistSettingsDialogTest, RestoreDefaultsResetsNumericValues)
{
  EdgeAssistSettings in;
  in.snap_radius = 20.0;
  in.reference_width = 1024;
  in.scale_with_image = false;
  EdgeAssistSettingsDialog dialog(in, 0);

  auto* buttons = dialog.findChild<QDialogButtonBox*>();
  ASSERT_NE(buttons, nullptr);
  buttons->button(QDialogButtonBox::RestoreDefaults)->click();

  const EdgeAssistSettings defaults;
  const EdgeAssistSettings out = dialog.GetSettings();
  EXPECT_DOUBLE_EQ(out.snap_radius, defaults.snap_radius);
  EXPECT_EQ(out.reference_width, defaults.reference_width);
  EXPECT_EQ(out.scale_with_image, defaults.scale_with_image);
}

TEST(EdgeFitPreviewDialogTest, RecomputesWhenSnapOptionChanges)
{
  QImage image(64, 48, QImage::Format_Grayscale8);
  image.fill(128);
  const EdgeFitPreviewDialog::Polygons before = {{{10, 10}, {30, 10}, {30, 30}, {10, 30}}};
  const EdgeFitPreviewDialog::Polygons after = {{{11, 11}, {29, 11}, {29, 29}, {11, 29}}};

  int calls = 0;
  bool last_snap = true;
  const EdgeFitPreviewDialog::Polygons snapped = {{{12, 12}, {28, 12}, {28, 28}, {12, 28}}};
  auto recompute = [&](bool snap)
  {
    ++calls;
    last_snap = snap;
    return snap ? snapped : after;
  };
  int isotherm_calls = 0;
  auto isotherms = [&](const QRect& roi, float scale)
  {
    ++isotherm_calls;
    QImage overlay(static_cast<int>(roi.width() * scale), static_cast<int>(roi.height() * scale),
                   QImage::Format_ARGB32);
    overlay.fill(Qt::transparent);
    return overlay;
  };

  // The caller passes the snap-off proposal, so opening does not run the fit again.
  EdgeFitPreviewDialog dialog(image, isotherms, before, after, recompute, "labels/a.txt");
  EXPECT_EQ(calls, 0);
  EXPECT_EQ(isotherm_calls, 1);
  EXPECT_EQ(dialog.GetAfter(), after);

  QCheckBox* snap = nullptr;
  for (QCheckBox* box : dialog.findChildren<QCheckBox*>())
  {
    if (box->text().startsWith("Snap"))
    {
      snap = box;
    }
  }
  ASSERT_NE(snap, nullptr);
  snap->setChecked(true);
  EXPECT_EQ(calls, 1);
  EXPECT_TRUE(last_snap);
  // The recomputed proposal replaces the initial one.
  EXPECT_EQ(dialog.GetAfter(), snapped);
}

TEST(EdgeFitPreviewDialogTest, SimplifySliderChangesTheProposal)
{
  QImage image(64, 48, QImage::Format_Grayscale8);
  image.fill(128);
  const EdgeFitPreviewDialog::Polygons before = {{{10, 10}, {20, 9}, {30, 10}, {30, 30}, {10, 30}}};
  const EdgeFitPreviewDialog::Polygons square = {{{10, 10}, {30, 10}, {30, 30}, {10, 30}}};
  const auto simplify = [&](double tolerance) { return tolerance < 1.0 ? before : square; };
  EdgeFitPreviewDialog dialog(image, before, simplify, 1.5, "labels/a.txt");
  EXPECT_EQ(dialog.GetAfter(), square);
  auto* slider = Child<QSlider>(&dialog, "simplify_tolerance");
  EXPECT_EQ(slider->value(), 15);
  slider->setValue(5);
  EXPECT_EQ(dialog.GetAfter(), before);
}

TEST(EdgeFitPreviewDialogTest, WithoutCallbacksAfterEqualsBefore)
{
  QImage image(32, 32, QImage::Format_Grayscale8);
  image.fill(0);
  const EdgeFitPreviewDialog::Polygons before = {{{2, 2}, {20, 2}, {20, 20}}};
  EdgeFitPreviewDialog dialog(image, nullptr, before, before, nullptr, QString());
  EXPECT_EQ(dialog.GetAfter(), before);
}

// ---------------------------------------------------------------------------
// Plugin wizard

namespace
{

// Starts the wizard at the plugin selection page: initializing the welcome
// page would start python3 processes to detect the environment.
void StartAfterWelcome(PluginWizard& wizard)
{
  wizard.setStartId(Page_PluginSelection);
  wizard.restart();
}

}  // namespace

TEST(PluginWizardTest, ConstructsAllPagesWithoutInitializingThem)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  EXPECT_EQ(wizard.pageIds().size(), 10);
  EXPECT_EQ(wizard.startId(), Page_Welcome);
  EXPECT_EQ(wizard.GetContext(), WizardContext::ExistingProject);
  EXPECT_EQ(wizard.GetProjectDir(), "/tmp/project");
  EXPECT_TRUE(wizard.page(Page_Welcome)->validatePage());
}

namespace
{

// Default-initializes T in memory filled with 0xFF, so a member without an initializer keeps
// garbage instead of the zero a fresh heap page would give it.
template <typename T, typename Check>
void CheckDefaultsOnDirtyMemory(Check check)
{
  alignas(T) unsigned char buffer[sizeof(T)];
  std::memset(buffer, 0xFF, sizeof(buffer));
  T* value = new (buffer) T;
  check(*value);
  value->~T();
}

}  // namespace

TEST(PluginWizardTest, DataStructsInitializeFlagsAndCounts)
{
  CheckDefaultsOnDirtyMemory<PluginInfo>(
      [](const PluginInfo& v)
      {
        EXPECT_FALSE(v.gpu_recommended);
        EXPECT_FALSE(v.is_custom);
      });
  CheckDefaultsOnDirtyMemory<CustomPluginConfig>(
      [](const CustomPluginConfig& v) { EXPECT_FALSE(v.use_project_venv); });
  CheckDefaultsOnDirtyMemory<PretrainedModel>(
      [](const PretrainedModel& v)
      {
        EXPECT_EQ(v.size_bytes, 0);
        EXPECT_EQ(v.num_classes, 0);
      });
  CheckDefaultsOnDirtyMemory<PluginWizard::PythonInfo>(
      [](const PluginWizard::PythonInfo& v)
      {
        EXPECT_FALSE(v.has_venv);
        EXPECT_FALSE(v.has_pip);
        EXPECT_FALSE(v.has_cuda);
        EXPECT_FALSE(v.has_mps);
      });
}

TEST(PluginWizardTest, FreshWizardHasNoVenvOrGpu)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  EXPECT_FALSE(wizard.GetCustomPluginConfig().use_project_venv);
  const PluginWizard::PythonInfo info = wizard.GetPythonInfo();
  EXPECT_FALSE(info.has_venv);
  EXPECT_FALSE(info.has_pip);
  EXPECT_FALSE(info.has_cuda);
  EXPECT_FALSE(info.has_mps);

  wizard.SetSelectedPluginId("smp");
  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_FALSE(config.use_project_venv);
  EXPECT_TRUE(config.env_setup.isEmpty());
}

TEST(PluginWizardTest, CustomPluginPath)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  StartAfterWelcome(wizard);
  ASSERT_EQ(wizard.currentId(), Page_PluginSelection);
  EXPECT_TRUE(wizard.currentPage()->isComplete());

  Child<QRadioButton>(wizard.currentPage(), "custom_radio_")->click();
  EXPECT_EQ(wizard.GetSelectedPluginId(), "custom");
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_CustomPlugin);

  QWizardPage* page = wizard.currentPage();
  EXPECT_FALSE(page->isComplete());
  Child<QLineEdit>(page, "command_edit_")->setText("  ./my_plugin --flag  ");
  EXPECT_TRUE(page->isComplete());
  Child<QCheckBox>(page, "use_venv_checkbox_")->setChecked(true);
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_CustomConfiguration);
  EXPECT_EQ(wizard.GetCustomPluginConfig().command, "./my_plugin --flag");
  EXPECT_EQ(wizard.GetCustomPluginConfig().name, "Custom Plugin");

  page = wizard.currentPage();
  auto* table = Child<QTableWidget>(page, "settings_table_");
  EXPECT_EQ(table->rowCount(), 3);  // default model/confidence/device rows
  Child<QLineEdit>(page, "detect_args_edit_")->setText(" detect {image} ");
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Summary);
  EXPECT_EQ(wizard.GetDetectArgs(), "detect {image}");
  EXPECT_EQ(wizard.GetCustomSettings().value("device"), "cuda");
  EXPECT_TRUE(
      Child<QTextEdit>(wizard.currentPage(), "summary_text_")->toPlainText().contains("Custom"));

  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_EQ(config.plugin_id, "custom");
  EXPECT_EQ(config.command, "./my_plugin --flag");
  EXPECT_EQ(config.detect_args, "detect {image}");
  EXPECT_TRUE(config.use_project_venv);
  EXPECT_EQ(config.model_source, "scratch");
}

namespace
{

bool IsAvailableInProject(const PluginConfig& plugin, const QString& project_dir)
{
  ProjectConfig project;
  project.SetPluginConfig(plugin);
  AIPluginManager manager;
  manager.SetProjectConfig(&project);
  manager.SetProjectDirectory(project_dir);
  return manager.IsPluginAvailable();
}

}  // namespace

TEST(PluginWizardTest, CustomPluginScriptMakesAnAvailablePlugin)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  QFile script(project.filePath("my_plugin.py"));
  ASSERT_TRUE(script.open(QIODevice::WriteOnly));
  script.close();

  PluginWizard wizard(nullptr, project.path());
  StartAfterWelcome(wizard);
  Child<QRadioButton>(wizard.currentPage(), "custom_radio_")->click();
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_CustomPlugin);
  Child<QLineEdit>(wizard.currentPage(), "command_edit_")->setText("python3");
  Child<QLineEdit>(wizard.currentPage(), "script_edit_")->setText(" my_plugin.py ");
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_CustomConfiguration);
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Summary);

  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_EQ(config.script_path, "my_plugin.py");
  EXPECT_TRUE(IsAvailableInProject(config, project.path()));
}

TEST(PluginWizardTest, CustomPluginWithoutScriptIsAvailable)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetSelectedPluginId("custom");
  CustomPluginConfig custom;
  custom.command = "docker run --rm detector";
  wizard.SetCustomPluginConfig(custom);

  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_TRUE(config.script_path.isEmpty());
  EXPECT_TRUE(IsAvailableInProject(config, "/tmp/project"));
}

TEST(PluginWizardTest, SmpPathNeedsNoDownload)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  StartAfterWelcome(wizard);
  Child<QRadioButton>(wizard.currentPage(), "smp_radio_")->click();
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_ModelSelection);
  EXPECT_FALSE(wizard.GetSelectedArchitecture().isEmpty());
  EXPECT_FALSE(wizard.GetSelectedBackbone().isEmpty());

  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_PretrainedModel);
  EXPECT_EQ(wizard.GetSelectedModelId(), "imagenet_pretrained");
  EXPECT_TRUE(wizard.currentPage()->isComplete());

  // The download page is shown, but SMP weights need no URL: no network use.
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Download);
  EXPECT_TRUE(wizard.currentPage()->isComplete());

  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Configuration);
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Environment);
  EXPECT_FALSE(wizard.currentPage()->isComplete());  // Set up or skip first
  Child<QCheckBox>(wizard.currentPage(), "skip_checkbox_")->setChecked(true);
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Summary);

  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_EQ(config.plugin_id, "smp");
  EXPECT_EQ(config.model_source, "imagenet");
  EXPECT_EQ(config.settings.value("confidence"), "0.50");
  EXPECT_TRUE(config.settings.contains("image_size"));
}

TEST(PluginWizardTest, Detectron2ScratchPathSkipsDownload)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  StartAfterWelcome(wizard);
  wizard.next();  // Detectron2 is the default selection
  ASSERT_EQ(wizard.currentId(), Page_ModelSelection);
  EXPECT_EQ(wizard.GetSelectedArchitecture(), "mask_rcnn");

  wizard.next();  // validatePage stores the backbone shown in the combo box
  ASSERT_EQ(wizard.currentId(), Page_PretrainedModel);
  EXPECT_EQ(wizard.GetSelectedBackbone(), "R_50_FPN");
  EXPECT_EQ(wizard.GetSelectedModelId(), "coco_mask_rcnn_R_50_FPN");
  EXPECT_TRUE(wizard.currentPage()->isComplete());

  // Selecting a COCO model would download it; choose scratch instead.
  Child<QRadioButton>(wizard.currentPage(), "scratch_radio_")->click();
  EXPECT_EQ(wizard.GetSelectedModelId(), "scratch");
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Configuration);

  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_EQ(config.name, "Detectron2");
  EXPECT_EQ(config.model_source, "scratch");
  EXPECT_TRUE(config.detect_args.contains("--conf {confidence}"));
  EXPECT_EQ(config.settings.value("confidence"), "0.50");
  EXPECT_EQ(config.settings.value("model"), "models/detectron2/model_final.pth");
  EXPECT_FALSE(config.train_args.isEmpty());
}

TEST(PluginWizardTest, Detectron2CascadeNeedsTheR50Backbone)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  StartAfterWelcome(wizard);
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_ModelSelection);
  for (QRadioButton* radio : wizard.currentPage()->findChildren<QRadioButton*>())
  {
    if (radio->text().startsWith("Cascade"))
    {
      radio->click();
    }
  }
  EXPECT_EQ(wizard.GetSelectedArchitecture(), "cascade_mask_rcnn");
  auto* backbone = wizard.currentPage()->findChild<QComboBox*>();
  ASSERT_NE(backbone, nullptr);
  backbone->setCurrentIndex(backbone->findData("R_101_FPN"));

  // The page refuses with a message box; close it as soon as it opens.
  bool warned = false;
  QTimer::singleShot(
      0,
      [&warned]()
      {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
          warned = true;
          box->close();
        }
      });
  wizard.next();
  EXPECT_TRUE(warned);
  EXPECT_EQ(wizard.currentId(), Page_ModelSelection);

  backbone->setCurrentIndex(backbone->findData("R_50_FPN"));
  wizard.next();
  EXPECT_EQ(wizard.currentId(), Page_PretrainedModel);
  EXPECT_EQ(wizard.GetSelectedArchitecture(), "cascade_mask_rcnn");
}

TEST(PluginWizardTest, AcceptCopiesTheBuiltinPluginIntoTheProject)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  PluginWizard wizard(nullptr, project.path());
  wizard.SetSelectedPluginId("smp");
  wizard.SetClassCount(4);
  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_EQ(config.script_path, "plugin/smp_plugin.py");
  EXPECT_EQ(config.settings.value("classes"), "4");
  EXPECT_FALSE(IsAvailableInProject(config, project.path()));

  wizard.accept();
  EXPECT_EQ(wizard.result(), QDialog::Accepted);
  EXPECT_TRUE(IsAvailableInProject(config, project.path()));
  EXPECT_TRUE(QFile::exists(project.filePath("plugin/requirements/smp.txt")));
}

TEST(PluginWizardTest, AcceptKeepsAnEditedScriptAndSaysSo)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  const QString script = project.filePath("plugin/smp_plugin.py");
  ASSERT_TRUE(QDir().mkpath(project.filePath("plugin")));
  {
    QFile file(script);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("# edited by the user\n");
  }

  PluginWizard wizard(nullptr, project.path());
  wizard.SetSelectedPluginId("smp");
  QString message;
  QTimer::singleShot(
      0,
      [&message]()
      {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
          message = box->text();
          box->close();
        }
      });
  wizard.accept();
  EXPECT_EQ(wizard.result(), QDialog::Accepted);
  EXPECT_TRUE(message.contains(QDir::toNativeSeparators(script + ".bak"))) << message.toStdString();
  QFile backup(script + ".bak");
  ASSERT_TRUE(backup.open(QIODevice::ReadOnly));
  EXPECT_EQ(backup.readAll(), QByteArray("# edited by the user\n"));
}

namespace
{

// Walks a built-in plugin to the environment page; the fake interpreter replaces python3.
void ShowEnvironmentPage(PluginWizard& wizard, const char* plugin_radio)
{
  PluginWizard::PythonInfo python;
  python.path = FAKE_PYTHON;
  wizard.SetPythonInfo(python);
  StartAfterWelcome(wizard);
  Child<QRadioButton>(wizard.currentPage(), plugin_radio)->click();
  wizard.next();  // Model selection
  wizard.next();  // Pretrained model
  if (wizard.currentId() == Page_PretrainedModel && plugin_radio != std::string("smp_radio_"))
  {
    Child<QRadioButton>(wizard.currentPage(), "scratch_radio_")->click();
  }
  while (wizard.currentId() != Page_Environment && wizard.currentId() != -1)
  {
    const int before = wizard.currentId();
    wizard.next();
    ASSERT_NE(wizard.currentId(), before);
  }
}

}  // namespace

TEST(PluginWizardTest, EnvironmentPageInstallsAndVerifiesTheEnvironment)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  PluginWizard wizard(nullptr, project.path());
  ShowEnvironmentPage(wizard, "detectron2_radio_");
  ASSERT_EQ(wizard.currentId(), Page_Environment);
  QWizardPage* page = wizard.currentPage();
  EXPECT_FALSE(page->isComplete());
  for (const char* name : {"venv_checkbox_", "deps_checkbox_", "verify_checkbox_"})
  {
    EXPECT_FALSE(Child<QCheckBox>(page, name)->isChecked()) << name;
  }
  // Set Up writes into the project before the wizard is accepted; the page says so.
  const QString info = Child<QLabel>(page, "info_label_")->text();
  EXPECT_TRUE(info.contains(QDir::toNativeSeparators(project.filePath("plugin"))))
      << info.toStdString();
  EXPECT_TRUE(info.contains("cancel")) << info.toStdString();

  Child<QPushButton>(page, "setup_button_")->click();
  EXPECT_FALSE(page->isComplete());
  EXPECT_TRUE(Child<QPushButton>(page, "cancel_button_")->isEnabled());
  ASSERT_TRUE(QTest::qWaitFor([page]() { return page->isComplete(); }, 10000));
  for (const char* name : {"venv_checkbox_", "deps_checkbox_", "verify_checkbox_"})
  {
    EXPECT_TRUE(Child<QCheckBox>(page, name)->isChecked()) << name;
  }

  // torch first (the Detectron2 build imports it), then the requirements without isolation.
  const QString python = PythonEnvironmentManager::GetVenvPythonPath(project.filePath(".venv"));
  QFile log(QFileInfo(python).dir().filePath("calls.log"));
  ASSERT_TRUE(log.open(QIODevice::ReadOnly));
  const QStringList calls = QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts);
  ASSERT_EQ(calls.size(), 2);
  EXPECT_TRUE(calls[0].contains("torch>=1.13.0")) << calls[0].toStdString();
  EXPECT_TRUE(calls[1].contains("-r " + project.filePath("plugin/requirements/detectron2.txt") +
                                " --no-build-isolation"))
      << calls[1].toStdString();

  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_Summary);
  const PluginConfig config = wizard.BuildPluginConfig();
  EXPECT_TRUE(config.use_project_venv);
  EXPECT_EQ(project.filePath(config.interpreter), python);
}

TEST(PluginWizardTest, EnvironmentPageShowsTheFailure)
{
  QTemporaryDir project(QDir::tempPath() + "/fail-XXXXXX");
  ASSERT_TRUE(project.isValid());
  PluginWizard wizard(nullptr, project.path());
  ShowEnvironmentPage(wizard, "smp_radio_");
  ASSERT_EQ(wizard.currentId(), Page_Environment);
  QWizardPage* page = wizard.currentPage();

  Child<QPushButton>(page, "setup_button_")->click();
  auto* status = Child<QLabel>(page, "status_label_");
  ASSERT_TRUE(QTest::qWaitFor([status]() { return status->text().contains("failed"); }, 10000));
  EXPECT_TRUE(status->text().contains("ensurepip")) << status->text().toStdString();
  EXPECT_TRUE(Child<QPlainTextEdit>(page, "log_")->toPlainText().contains("ensurepip"));
  EXPECT_FALSE(Child<QCheckBox>(page, "venv_checkbox_")->isChecked());
  EXPECT_FALSE(page->isComplete());

  // Skipping lets the user go on without an environment.
  Child<QCheckBox>(page, "skip_checkbox_")->setChecked(true);
  EXPECT_TRUE(page->isComplete());
  wizard.next();
  EXPECT_FALSE(wizard.BuildPluginConfig().use_project_venv);
}

TEST(PluginWizardTest, EnvironmentPageCancelStopsTheSetup)
{
  QTemporaryDir project(QDir::tempPath() + "/hang-XXXXXX");
  ASSERT_TRUE(project.isValid());
  PluginWizard wizard(nullptr, project.path());
  ShowEnvironmentPage(wizard, "smp_radio_");
  ASSERT_EQ(wizard.currentId(), Page_Environment);
  QWizardPage* page = wizard.currentPage();

  Child<QPushButton>(page, "setup_button_")->click();
  const QString venv = project.filePath(".venv");
  ASSERT_TRUE(QTest::qWaitFor([&venv]() { return QFileInfo::exists(venv); }, 10000));
  Child<QPushButton>(page, "cancel_button_")->click();

  EXPECT_FALSE(Child<QPushButton>(page, "cancel_button_")->isEnabled());
  EXPECT_TRUE(Child<QPushButton>(page, "setup_button_")->isEnabled());
  EXPECT_FALSE(page->isComplete());
  EXPECT_FALSE(Child<QCheckBox>(page, "venv_checkbox_")->isChecked());
  // The half-created environment is removed.
  EXPECT_FALSE(QFileInfo::exists(venv));
}

TEST(PluginWizardTest, BackFromPretrainedRebuildsModelSelection)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  StartAfterWelcome(wizard);
  wizard.next();
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_PretrainedModel);
  wizard.back();
  wizard.back();
  ASSERT_EQ(wizard.currentId(), Page_PluginSelection);
  Child<QRadioButton>(wizard.currentPage(), "smp_radio_")->click();
  wizard.next();
  ASSERT_EQ(wizard.currentId(), Page_ModelSelection);
  wizard.next();
  EXPECT_EQ(wizard.GetSelectedModelId(), "imagenet_pretrained");
}

TEST(PretrainedModelPageTest, ExistingModeNeedsAnExistingFile)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetSelectedPluginId("detectron2");
  auto* page = wizard.page(Page_PretrainedModel);
  page->initializePage();

  Child<QRadioButton>(page, "existing_radio_")->click();
  EXPECT_EQ(wizard.GetSelectedModelId(), "existing");
  EXPECT_FALSE(page->isComplete());

  QTemporaryFile model;
  ASSERT_TRUE(model.open());
  Child<QLineEdit>(page, "existing_model_edit_")->setText(model.fileName());
  EXPECT_TRUE(page->isComplete());
  EXPECT_TRUE(page->validatePage());
  EXPECT_EQ(wizard.GetModelPath(), model.fileName());
}

TEST(ConfigurationPageTest, DisablesDevicesThatWereNotDetected)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  auto* page = wizard.page(Page_Configuration);
  EXPECT_FALSE(Child<QRadioButton>(page, "device_gpu_radio_")->isEnabled());
  EXPECT_FALSE(Child<QRadioButton>(page, "device_mps_radio_")->isEnabled());
  EXPECT_TRUE(Child<QRadioButton>(page, "device_cpu_radio_")->isEnabled());
}

TEST(ConfigurationPageTest, RestoresAndStoresValues)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetConfidenceThreshold(0.29);
  wizard.SetNmsIouThreshold(0.57);
  wizard.SetDeviceMode("cpu");
  auto* page = wizard.page(Page_Configuration);

  page->initializePage();
  EXPECT_EQ(Child<QSlider>(page, "confidence_slider_")->value(), 29);
  EXPECT_EQ(Child<QSlider>(page, "nms_slider_")->value(), 57);
  EXPECT_TRUE(Child<QRadioButton>(page, "device_cpu_radio_")->isChecked());

  Child<QSpinBox>(page, "image_size_spin_")->setValue(512);
  EXPECT_TRUE(page->validatePage());
  EXPECT_DOUBLE_EQ(wizard.GetConfidenceThreshold(), 0.29);
  EXPECT_DOUBLE_EQ(wizard.GetNmsIouThreshold(), 0.57);
  EXPECT_EQ(wizard.GetCustomSettings().value("image_size"), "512");
}

TEST(DownloadPageTest, IncompleteUntilInitializedWithoutDownload)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  auto* page = wizard.page(Page_Download);
  EXPECT_FALSE(page->isComplete());

  wizard.SetSelectedPluginId("detectron2");
  wizard.SetSelectedModelId("existing");
  page->initializePage();
  EXPECT_TRUE(page->isComplete());
  EXPECT_TRUE(page->validatePage());
  EXPECT_FALSE(Child<QPushButton>(page, "cancel_button_")->isEnabled());
}

TEST(DownloadPageTest, SaysThatLvisFallsBackToCocoWeights)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetSelectedPluginId("detectron2");
  wizard.SetSelectedArchitecture("mask_rcnn");
  wizard.SetSelectedBackbone("R_50_FPN");
  wizard.SetSelectedModelId("lvis_mask_rcnn_R_50_FPN");
  auto* page = wizard.page(Page_Download);
  page->initializePage();
  EXPECT_TRUE(page->isComplete());
  const QString text = Child<QLabel>(page, "progress_label_")->text();
  EXPECT_TRUE(text.contains("LVIS")) << text.toStdString();
  EXPECT_TRUE(text.contains("COCO")) << text.toStdString();
}

TEST(CustomConfigurationPageTest, RestoresSettingsFromWizard)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetSelectedPluginId("custom");
  wizard.SetDetectArgs("detect");
  wizard.SetTrainArgs("train");
  wizard.SetCustomSettings({{"alpha", "1"}});
  auto* page = wizard.page(Page_CustomConfiguration);
  page->initializePage();

  EXPECT_EQ(Child<QLineEdit>(page, "train_args_edit_")->text(), "train");
  auto* table = Child<QTableWidget>(page, "settings_table_");
  ASSERT_EQ(table->rowCount(), 1);
  Child<QPushButton>(page, "add_setting_button_")->click();
  EXPECT_EQ(table->rowCount(), 2);
  EXPECT_TRUE(page->validatePage());
  // The empty row is dropped, the restored one is kept.
  const QMap<QString, QString> expected = {{"alpha", "1"}};
  EXPECT_EQ(wizard.GetCustomSettings(), expected);

  // Without a command the test button reports an error instead of running.
  Child<QPushButton>(page, "test_button_")->click();
  EXPECT_TRUE(Child<QPlainTextEdit>(page, "test_output_")->toPlainText().contains("Error"));
}

namespace
{

class RecordingPluginRunner : public IPluginRunner
{
 public:
  // Called on the page's worker thread; read only after the test finished.
  PluginRunResult Run(const PluginRunRequest& request) override
  {
    requests.append(request);
    PluginRunResult result;
    result.started = true;
    result.output = "usage: plugin [--help]";
    result.standard_error = "warning: cpu only";
    return result;
  }

  QList<PluginRunRequest> requests;
};

}  // namespace

TEST(CustomConfigurationPageTest, TestButtonRunsTheDetectInvocationWithHelp)
{
  QTemporaryDir project;
  ASSERT_TRUE(project.isValid());
  PluginWizard wizard(nullptr, project.path());
  wizard.SetSelectedPluginId("custom");
  CustomPluginConfig custom;
  custom.command = "python3 -u";
  custom.interpreter = "envs/bin/python";
  custom.script_path = "my plugin.py";
  wizard.SetCustomPluginConfig(custom);

  auto* page = qobject_cast<CustomConfigurationPage*>(wizard.page(Page_CustomConfiguration));
  ASSERT_NE(page, nullptr);
  auto runner = std::make_shared<RecordingPluginRunner>();
  page->SetPluginRunner(runner);
  page->initializePage();

  auto* button = Child<QPushButton>(page, "test_button_");
  button->click();
  EXPECT_FALSE(button->isEnabled());  // runs in the background
  ASSERT_TRUE(QTest::qWaitFor([button]() { return button->isEnabled(); }, 5000));

  const plugincommand::Invocation expected = plugincommand::Build(
      wizard.BuildPluginConfig(), QStringLiteral("--help"), {}, project.path());
  ASSERT_TRUE(expected.IsValid());
  ASSERT_EQ(runner->requests.size(), 1);
  EXPECT_EQ(runner->requests.first().program, expected.program);
  EXPECT_EQ(runner->requests.first().arguments, expected.arguments);
  EXPECT_EQ(runner->requests.first().arguments.last(), "--help");
  EXPECT_EQ(runner->requests.first().working_directory, project.path());

  const QString output = Child<QPlainTextEdit>(page, "test_output_")->toPlainText();
  EXPECT_TRUE(output.contains("Standard output:\nusage: plugin")) << output.toStdString();
  EXPECT_TRUE(output.contains("Standard error:\nwarning: cpu only")) << output.toStdString();
  EXPECT_TRUE(output.contains("completed successfully"));
}

TEST(SummaryPageTest, ListsSelectedPlugin)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetSelectedPluginId("detectron2");
  wizard.SetSelectedArchitecture("mask_rcnn");
  auto* page = wizard.page(Page_Summary);
  page->initializePage();
  EXPECT_TRUE(Child<QTextEdit>(page, "summary_text_")->toPlainText().contains("Detectron2"));
  EXPECT_TRUE(page->validatePage());
  // The "Run test detection" checkbox was ignored and is gone.
  EXPECT_EQ(page->findChild<QCheckBox*>("test_detection_checkbox_"), nullptr);
}

// The *_Detectron2 / *_SMP pages are compiled but not added to the wizard.

TEST(StandaloneWizardPagesTest, ModelSelectionDetectron2DefaultsAndRestore)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  ModelSelectionPage_Detectron2 page(&wizard);
  page.initializePage();
  EXPECT_EQ(wizard.GetSelectedArchitecture(), "mask_rcnn");
  EXPECT_EQ(wizard.GetSelectedBackbone(), "R_50_FPN");

  wizard.SetSelectedArchitecture("cascade_mask_rcnn");
  wizard.SetSelectedBackbone("R_101_FPN");
  page.initializePage();
  EXPECT_TRUE(page.validatePage());
  EXPECT_EQ(wizard.GetSelectedArchitecture(), "cascade_mask_rcnn");
  EXPECT_EQ(wizard.GetSelectedBackbone(), "R_101_FPN");
}

TEST(StandaloneWizardPagesTest, ModelSelectionSmpStoresSelection)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  ModelSelectionPage_SMP page(&wizard);
  page.initializePage();
  EXPECT_TRUE(page.validatePage());
  EXPECT_FALSE(wizard.GetSelectedArchitecture().isEmpty());
  EXPECT_FALSE(wizard.GetSelectedBackbone().isEmpty());
}

TEST(StandaloneWizardPagesTest, PretrainedDetectron2Modes)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  wizard.SetSelectedArchitecture("mask_rcnn");
  wizard.SetSelectedBackbone("R_50_FPN");
  PretrainedModelPage_Detectron2 page(&wizard);
  page.initializePage();
  EXPECT_EQ(wizard.GetSelectedModelId(), "coco_mask_rcnn_R_50_FPN");

  Child<QRadioButton>(&page, "scratchRadio")->click();
  EXPECT_TRUE(page.isComplete());
  EXPECT_TRUE(page.validatePage());
  EXPECT_EQ(wizard.GetSelectedModelId(), "scratch");

  Child<QRadioButton>(&page, "existingRadio")->click();
  EXPECT_FALSE(page.isComplete());
  QTemporaryFile model;
  ASSERT_TRUE(model.open());
  Child<QLineEdit>(&page, "existingModelEdit")->setText(model.fileName());
  EXPECT_TRUE(page.isComplete());
  EXPECT_TRUE(page.validatePage());
  EXPECT_EQ(wizard.GetModelPath(), model.fileName());
}

TEST(StandaloneWizardPagesTest, PretrainedSmpModes)
{
  PluginWizard wizard(nullptr, "/tmp/project");
  PretrainedModelPage_SMP page(&wizard);
  page.initializePage();
  EXPECT_EQ(wizard.GetSelectedModelId(), "imagenet_pretrained");
  EXPECT_TRUE(page.isComplete());

  Child<QRadioButton>(&page, "scratchRadio")->click();
  EXPECT_EQ(wizard.GetSelectedModelId(), "scratch");
  EXPECT_TRUE(page.validatePage());

  Child<QRadioButton>(&page, "existingRadio")->click();
  EXPECT_FALSE(page.isComplete());
  Child<QLineEdit>(&page, "existingModelEdit")->setText("model.pt");
  EXPECT_TRUE(page.isComplete());
}

int main(int argc, char** argv)
{
  // Keep QSettings (shortcuts) away from the user's real configuration.
  QTemporaryDir config_home;
  qputenv("XDG_CONFIG_HOME", config_home.path().toLocal8Bit());

  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
