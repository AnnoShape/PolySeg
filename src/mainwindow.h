#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <segcore/annotation_set.h>
#include <segcore/normalized_format_serializer.h>
#include <segcore/project.h>

#include <QMainWindow>
#include <QSet>

#include <optional>

#include "classidrewrite.h"
#include "edgeassist.h"
#include "filestamp.h"
#include "labelstore.h"
#include "projectconfig.h"
#include "qtadapter.h"

QT_BEGIN_NAMESPACE
namespace Ui
{
class MainWindow;
}
class QLabel;
class QProgressDialog;
QT_END_NAMESPACE

class AIPluginManager;
struct BatchDetectSummary;
struct ImportedDataset;
class ClassGuidelineWindow;
class DisplayPaletteMenu;
class EdgeLevelBar;
class ImageListDock;
class ObjectListDock;
class ObjectListModel;
class ImageListModel;

class MainWindow : public QMainWindow
{
  Q_OBJECT

 public:
  // `load_last_project` false: the window is opened for a specific project
  // (New/Open/Recent Project), which the caller assigns after construction.
  // Loading the last project first would leave its images and canvas in the
  // window while the paths point at the other project.
  explicit MainWindow(QWidget* parent = nullptr, bool load_last_project = true);
  ~MainWindow();

  // Read-only view of the open project (tests, diagnostics).
  const QString& ProjectDirectory() const { return project_directory_; }
  const QString& ProjectFilePath() const { return project_file_path_; }
  const ProjectConfig& Config() const { return project_config_; }
  const QStringList& ImageList() const { return image_list_; }
  const QString& CurrentImagePath() const { return current_image_path_; }
  // Position of the shown image in ImageList(); -1 when none of them is shown.
  int CurrentImageIndex() const { return current_image_index_; }
  const AIPluginManager* PluginManager() const { return ai_plugin_manager_; }
  const ClassGuidelineWindow* GuidelineWindow() const { return guideline_window_; }
  int CurrentClassId() const { return current_class_id_; }
  // Canvas color table, indexed by class id (see classlookup.h).
  QVector<QColor> BuildClassColorTable() const;
  // Rich text guideline of the current class (status bar class field tooltip).
  QString ClassGuidelineTooltip() const;
  // Page of Help > Keyboard Shortcuts, built from the menus and their current shortcuts.
  QString KeyboardShortcutsHtml() const;

 public slots:
  void Save();
  void ExportDataset();
  // File > Import Labels: ask for the files, then ImportLabelDataset().
  void ImportCocoLabels();
  void ImportYoloLabels();
  void ImportLabelMeLabels();
  // Asks for the class mapping, adds new classes to the project, writes the label files and
  // reports the result.
  void ImportLabelDataset(const ImportedDataset& dataset);

  void Increase();
  void Decrease();
  void ResetZoom();
  void ChangeFillOpacity();
  void UpdateViewFilterIndicator();

  void OnClassSelected(int index);
  void NextClass();
  void PreviousClass();
  void SelectClassByNumber(int number);
  // Re-classification of the selected polygon (one undo step, auto-saved). Ctrl+1-9 picks class
  // `number` (1-based list position) for drawing and moves the selection to it; without a
  // selection it only selects the class, like 1-9.
  void ChangeSelectedClassByNumber(int number);
  // "Change Class of Selected" action: moves the selected polygon to the current class.
  void ChangeSelectedClassToCurrent();
  void AddImagesToProject();
  // Copies `files` into the project (folder prefix, crop), rescans and reports the result.
  // AddImagesToProject without the file dialog.
  void AddImageFiles(const QStringList& files);
  void ImportDataAsImage();
  // Renders data files (thermal TXT) into the project with one settings dialog, a progress
  // dialog and one summary. ImportDataAsImage without the file dialog.
  void ImportDataFiles(const QStringList& files);

  // Project Management
  void CreateNewProject();
  // Asks for a project folder (Open Project) or a project file (Open Project
  // File) and opens it with OpenProjectPath().
  void OpenProject();
  void OpenProjectFile();
  // Opens the project at `path`: a *.polyseg file, or a folder with one (of any
  // name; the user picks when there are several). The project opens in a new
  // window, or its window is raised when it is open already. Load errors are
  // shown with their reason; a project of a newer major version opens only
  // after the user confirms a warning.
  void OpenProjectPath(const QString& path);
  void OpenRecentProject();
  void SaveProject();
  // File > Refresh Project (F5): saves pending edits of the current image (a failed
  // save asks as on navigation, see ConfirmCurrentImageSaved), then re-reads the project file,
  // rescans the images and reloads the current image's labels from disk. The current image stays
  // shown while it exists; one removed on disk is replaced by the first image of the list.
  void RefreshProject();
  // Moves the shown image and its label, .meta and statistics files to the
  // project trash (imageremoval.h) after a confirmation, drops its split
  // assignment, saves the project file and shows the next image.
  void RemoveCurrentImageFromProject();

  // Image Navigation
  // Keeps the shown image when its unsaved annotations are not saved or discarded
  // (ConfirmCurrentImageSaved) or when the new image cannot be read.
  void LoadImageAtIndex(int index);
  // Writes the current image's labels; false (status bar message) on failure.
  // Without polygons it only empties an existing label file (see the writing
  // rule in labelstore.h).
  bool AutoSaveCurrentImage();
  void NextImage();
  void PreviousImage();
  void FirstImage();
  void LastImage();
  void NextUnlabeledImage();
  void PreviousUnlabeledImage();
  // Shows the image at `index` through the normal navigation path: the polygon being drawn is
  // finished and auto-saved first. Nothing happens when it is already shown.
  void NavigateToImage(int index);
  // Go to Image: asks for a 1-based number or a file name (see ImageNavigator::Find).
  void GoToImage();
  // Go to Image without the dialog; false when `input` matches no image.
  bool GoToImageInput(const QString& input);

  // AI Plugin Interface
  void RunAutoDetect();
  void RunBatchDetect();
  // Non-modal batch progress with Cancel; the UI stays usable meanwhile.
  void ShowBatchProgress(int done, int total, const QString& image_path);
  // The end of the batch: its report in the progress window, or hides it.
  void ShowBatchReport(const BatchDetectSummary& summary);
  void RunTrainModel();
  // Asks, then stops the training that runs in the background.
  void StopTraining();
  void ShowPluginWizard();

  // Meta file review
  void ApproveCurrentAnnotations();
  void RejectCurrentAnnotations();
  void NextUnreviewedImage();
  // Polygons for the images between annotated ones (labelinterpolation.h), as detections to
  // review.
  void InterpolateBetweenImages();

  // Settings
  void ShowProjectSettings();
  // Applies an accepted settings dialog: saves the open image, then the project file
  // (ApplyProjectConfigEdits), and only when that save succeeded rewrites the label files of
  // removed classes (ApplyClassRemap). Errors of the label files are shown in a message box.
  // Returns whether the project file was saved.
  bool ApplySettingsDialogEdits(const ProjectConfig& config, const QMap<int, int>& class_remap);
  // Takes edits from a settings dialog: saves the project file (false when there is none or
  // the write failed), keeps the current class only if it still exists, refreshes the UI.
  bool ApplyProjectConfigEdits(const ProjectConfig& config);
  // Applies the label file changes of removed classes (SettingsDialog::PendingClassRemap):
  // saves the open image if needed, rewrites every label file, reloads the open
  // image. When the open image cannot be saved no file is changed. Returns the outcome;
  // errors are also shown in the status bar.
  classids::RewriteResult ApplyClassRemap(const QMap<int, int>& mapping);
  void PromptModelRegistration();
  void RegisterModelManually();

  // Statistics
  void ShowProjectStatistics();

  // Edge assist (thermal edges)
  void FitPolygonsToEdges(bool selected_only);
  void SimplifyPolygons(bool selected_only);
  void ShowEdgeAssistSettings();
  // Writes changed settings to the project file and the user settings; false, with a message and
  // nothing stored, when the project file cannot be written.
  bool StoreEdgeAssistSettings(const EdgeAssistSettings& original,
                               const EdgeAssistSettings& settings, bool save_as_defaults);
  // Slider for the edge level in the status bar, shown while the edge map is in use
  void SetupEdgeLevelBar();
  void StoreEdgeLevel();
  void ShowTemperatureStatistics();

  // Edit operations
  void Undo();
  void Redo();
  void CopyPolygon();
  void PastePolygon();

  // Class guideline window (F2): shows/hides the guideline of the current class
  void ToggleClassGuideline();

  // Help
  void ShowKeyboardShortcuts();
  void ShowAboutDialog();
  void EditShortcuts();

 protected:
  void keyPressEvent(QKeyEvent* event) override;
  void closeEvent(QCloseEvent* event) override;
  bool eventFilter(QObject* obj, QEvent* event) override;

 private:
  // Shared start of every image navigation command: warns and returns false without images,
  // otherwise finishes the polygon being drawn (its auto-save runs before the switch).
  bool BeginImageNavigation();
  // Loads the nearest image without a label file after (step > 0) or before the current one
  void GoToUnlabeledImage(int step);
  QAction* NavigationActionFor(const QKeyEvent* key) const;
  // Moves the selected polygon to the class at list position `index`; reports it in the status
  // bar. False if there is no selection or the class is unchanged.
  bool ChangeSelectedClassTo(int index);
  // Writes the project file; false (status bar message) on failure.
  bool SaveProjectConfig();
  // Writes the current image's labels; false (status bar message) on failure.
  // kExplicit (Save, Approve) writes an empty label file when there are no
  // polygons, which marks the image as reviewed with no objects; kAutoSave
  // follows the auto-save rule in labelstore.h.
  bool SaveCurrentImageLabels(LabelStore::SaveKind kind);
  // The label file of the shown image changed on disk since it was loaded or last
  // written here. Asks the user: Reload from Disk writes `mine` (the
  // editor's label text) to a .bak file and reloads the image once the current
  // event returns; Keep Mine copies the version on disk to a .bak file. True when
  // the caller may write `mine`; false (reason in last_save_error_) otherwise.
  bool KeepMyLabelsOverExternalChange(const LabelStore& labels, const std::string& mine);
  // The project file on disk differs from the one loaded or last written here.
  // True when the user chose Overwrite and the version on disk was copied to a
  // .bak file; false (reason in last_save_error_) when nothing may be written.
  bool ConfirmOverwriteOfChangedProjectFile();
  // Shows `reason` (what is only in memory) and asks Discard Changes / Cancel. True on Discard.
  bool ConfirmDiscardBeforeRefresh(const QString& reason);
  // Called before the shown image (and its in-memory annotations) goes away or is reloaded
  // (navigation, Refresh Project, close). When the last save of the current image failed it
  // retries; if that fails too it asks Retry / Discard / Cancel. True: saved or discarded (or
  // backed up by Reload from Disk), the caller may go on; false: keep the image.
  bool ConfirmCurrentImageSaved();
  // Edge assist parameters of the project (the user's QSettings for older projects) -> canvas
  void ApplyProjectEdgeAssistSettings();
  // Writes or removes <label>.stats.csv after an auto-save (see DecideStatsCsvAction)
  void UpdateTemperatureStatsCsv(const QString& label_path, bool label_written, bool has_labels);
  // Runs the UpdateTemperatureStatsCsv left pending by the last auto-save
  void FlushTemperatureStatsCsv();
  void UpdateWindowTitle();
  // Counts the labeled images again and shows the number in the window title.
  void UpdateLabeledCount();
  void ScanProjectImages();
  // `index`, or the next index in direction `step` (cyclic) whose image can be read, so that
  // navigation never stops at a broken file; `index` itself when there is none.
  int SkipUnreadable(int index, int step = 1) const;
  // Recomputes label_blocked_images_ from image_list_ (also for the AI manager and the canvas);
  // a warning box lists the groups whenever they differ from the last warning (also on open).
  void UpdateLabelStemCollisions();
  // True for an image (file name or path) in label_blocked_images_.
  bool IsLabelBlocked(const QString& image) const;
  // Reason shown when the labels of `image` are not saved because of a stem collision.
  QString LabelStemCollisionSaveError(const QString& image) const;
  // After a rescan that dropped the shown image from image_list_ (a changed extension list):
  // shows the first image of the list, or clears the canvas when the list is empty, so an
  // image is never on screen without a valid current_image_index_. False when the image was
  // kept (index -1): its unsaved annotations were neither saved nor discarded, or the first
  // image could not be read. Then `kept_reason`, if given, receives the reason.
  bool ReplaceImageMissingFromList(QString* kept_reason = nullptr);
  // Removes the shown image and its annotations from the canvas (labels stay on disk).
  // Does nothing and returns false when ConfirmCurrentImageSaved() keeps the image.
  bool ClearShownImage();
  // Draws the shown data file in the colours chosen in View > Colours.
  void UpdateDisplayColours();
  void UpdateStatusBar();
  // Reject & Clear applies only to AI detections under review: enabled when the current image
  // has a .meta file.
  void UpdateReviewActions();
  void LoadShortcuts();
  void ApplyShortcuts();
  // Actions whose keys are customizable, by their name in the shortcut settings.
  QMap<QString, QAction*> ShortcutActionMap() const;
  void AddToRecentProjects(const QString& projectPath);
  void UpdateRecentProjectsMenu();
  void LoadLastProject();
  // Loads `project_file` into this window. The project paths and config are
  // assigned only after the file was parsed; false leaves the window as it was
  // and `error` receives the reason. A project of a newer major version is
  // refused here (it needs the confirmation of OpenProjectPath()).
  bool LoadProjectFile(const QString& project_file, QString* error = nullptr);
  // Shows the parsed `config` of `project_file` in this window.
  void ApplyLoadedProject(const QString& project_file, ProjectConfig config);
  // The *.polyseg file at `path` (see ProjectConfig::FindProjectFiles); asks
  // the user when there are several. Empty (after a warning) when there is
  // none, or when the user cancelled.
  QString ChooseProjectFile(const QString& path);
  // Loads `project_file` into a new window (asking first for a newer major
  // version) or raises its window. Returns the new window, or nullptr.
  MainWindow* OpenProjectInNewWindow(const QString& project_file);
  // Warns that `config` was written by a newer PolySeg; true when the user
  // chooses to open it anyway.
  bool ConfirmNewerProjectVersion(const QString& project_file, const ProjectConfig& config);
  // Window of this process that has `project_file` open (canonical paths), or nullptr.
  static MainWindow* FindProjectWindow(const QString& project_file);
  // Raises the window that already has `project_file` open; false if there is none.
  static bool ActivateProjectWindow(const QString& project_file);
  QString GetProjectStatistics() const;
  // Commits the polygon being drawn and saves the open image when its label file
  // would change. False when that save failed.
  bool SaveOpenImageIfChanged();
  // Shows the errors of ApplyClassRemap() in a message box, if any.
  void ReportClassRemapErrors(const classids::RewriteResult& result);
  // Label files of the open project. Built on demand from project_directory_
  // so that it can never point at a stale project.
  LabelStore Labels() const { return LabelStore(project_directory_); }
  // Shows the current class in the guideline window when it is open. Called when the
  // class or the project config changes (not on every status bar update).
  void RefreshClassGuideline();
  // Image list dock and Go to Image action; called once by the constructor.
  void SetupImageListDock();
  void SetupObjectListDock();
  // Shows the polygons, selection and hidden polygons of the canvas in the object list.
  void RefreshObjectList();
  void SetupMovePolygonMenu();
  // After an image was shown: marks it in the image list and stores it as the project's last
  // image (see imageresume.h).
  void OnImageShown();

  Ui::MainWindow* ui;
  QLabel* cursor_temperature_label_ = nullptr;  // owned by the status bar
  QLabel* view_filter_label_ = nullptr;         // owned by the status bar
  QString current_image_path_;
  QString project_file_path_;
  QString project_directory_;
  // Reason of the last failed label or project file write (for message boxes).
  QString last_save_error_;
  // Last auto-save of the current image, for the deferred statistics CSV
  struct PendingStatsCsv
  {
    QString label_path;
    bool label_written = false;
    bool has_labels = false;
  };
  std::optional<PendingStatsCsv> pending_stats_csv_;
  // Lines of the current image's label file the parser could not read exactly.
  // While non-zero, the status bar shows a marker and the first write
  // copies the file to LabelStore::NextBackupPath() so those lines are not lost.
  int unreadable_label_lines_ = 0;
  // Label file of the shown image and project file as this window loaded or
  // last wrote them; a write first checks that they are unchanged.
  FileStamp label_stamp_;
  FileStamp project_file_stamp_;
  bool closed_ = false;  // by closeEvent(); a closed window is not shown again
  // Reload from Disk was chosen; saves are refused until the image is reloaded. A refused
  // save does not set label_edits_unsaved_ (the editor's polygons are in a backup).
  bool label_reload_pending_ = false;
  // Set when the last label write of the shown image failed (its edits exist only in memory):
  // the kind of that write, which the retry uses. Reset by a successful write, an explicit
  // Discard, Reload from Disk, loading an image (ConfirmCurrentImageSaved) and removing the
  // image from the project.
  std::optional<LabelStore::SaveKind> label_edits_unsaved_;
  // Why the last write of the project file failed or was cancelled; empty after a successful
  // write or a (re)load. While set, project_config_ may hold settings only in memory.
  QString project_save_error_;
  // Save errors stay visible longer than the usual 3 s status messages.
  static constexpr int kSaveErrorTimeoutMs = 10000;
  QStringList image_list_;
  // Images of image_list_ that share a label file with another image (exact stem):
  // read-only in the canvas, labels never saved. Filled by ScanProjectImages, which warns when the
  // (case-insensitive) groups change.
  QSet<QString> label_blocked_images_;
  // Images (file names) that cannot be read: raw data files with an invalid header, found by
  // ScanProjectImages, and files that failed to load. Marked in the image list.
  QSet<QString> unreadable_images_;
  QList<QStringList> warned_label_stem_collisions_;
  int current_image_index_;
  ProjectConfig project_config_;
  int current_class_id_;

  // Status bar labels
  QLabel* status_left_;
  QLabel* status_center_;
  QLabel* status_right_;

  // Keyboard shortcuts
  QMap<QString, QString> shortcuts_;
  
  // Recent projects
  QMenu* recent_projects_menu_;

  // AI Plugin Manager
  AIPluginManager* ai_plugin_manager_;

  // Non-modal batch detection progress, created on first use
  QProgressDialog* batch_progress_ = nullptr;
  // Status bar indicator with Cancel, visible while a serve auto-detect runs
  QWidget* auto_detect_indicator_ = nullptr;
  // Status bar indicator with Stop, visible while a training runs
  QWidget* training_indicator_ = nullptr;

  // Non-modal guideline window, created on first use
  ClassGuidelineWindow* guideline_window_ = nullptr;

  // Image list dock: image_list_ with cached states, refreshed after every scan and
  // label write
  ImageListModel* image_list_model_ = nullptr;
  ImageListDock* image_list_dock_ = nullptr;
  ObjectListModel* object_list_model_ = nullptr;
  ObjectListDock* object_list_dock_ = nullptr;
  QMap<QString, QAction*> move_polygon_actions_;  // by shortcut name
  EdgeLevelBar* edge_level_bar_ = nullptr;
  std::optional<EdgeAssistSettings> edge_level_before_;  // not stored yet, see StoreEdgeLevel()
  QAction* go_to_image_action_ = nullptr;
  DisplayPaletteMenu* display_palette_menu_ = nullptr;

  segcore::Project project_core_;
  segcore::ArtifactId current_artifact_id_ = segcore::kInvalidArtifactId;
};
#endif  // MAINWINDOW_H
