#ifndef PROJECTCONFIG_H
#define PROJECTCONFIG_H

#include <QColor>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

#include "datasetexportoptions.h"

struct ProjectClass
{
  int id;
  int index;
  QString name;
  QColor color;
  // Annotation guideline (optional). Both fields are written to the project
  // file only when set, so projects without guidelines keep their format.
  QString description;
  // Example images, relative to the project directory (guidelines/class_<id>/...).
  QStringList example_images;
  // Keys of the class entry this version does not know (a newer PolySeg or
  // another tool wrote them); written back unchanged.
  QJsonObject unknown_keys;

  QJsonObject ToJson() const;
  static ProjectClass FromJson(const QJsonObject& json);
};

// Plugin configuration structure
struct PluginConfig
{
  bool enabled;
  QString name;         // Plugin display name (e.g., "AI Detector")
  QString interpreter;  // Program that runs the script (e.g., "venv/bin/python"); replaces the
                        // first word of `command` when set. See plugincommand.h.
  QString env_setup;    // Legacy shell snippet, no longer executed. Holds only a value that
                        // could not be migrated to `interpreter` on load (shown as a warning).
  QString command;      // Command to execute (e.g., "python3")
  QString script_path;  // Path to plugin script (e.g., "./plugins/detector_plugin.py")
  QString detect_args;  // Arguments for detection (e.g., "detect --model {model} --image {image}
                        // --conf {confidence}")
  QString train_args;   // Arguments for training (e.g., "train --data {dataset} --epochs {epochs}")
  // Arguments for serve mode (docs/plugins.md), same placeholders as detect_args except
  // {image}; empty: the plugin has no serve mode and detection runs one process per image.
  QString serve_args;
  int startup_timeout_s;  // Serve mode: start until the plugin is ready (model load).
  int image_timeout_s;    // One image until its result (serve and one-shot batch).
  static constexpr int kMaxTimeoutS = 3600;  // Both timeouts are at most one hour.
  QMap<QString, QString> settings;  // Custom plugin settings (model_path, confidence, etc.)

  // Wizard-configured fields
  QString plugin_id;           // "detectron2", "smp", or "custom"
  QString architecture;        // "mask_rcnn", "UnetPlusPlus", etc.
  QString backbone;            // "R_50_FPN", "efficientnet-b3", etc.
  QString pretrained_model_id; // "coco_mask_rcnn_R_50_FPN_3x", etc.
  QString model_source;        // "downloaded", "existing", "scratch", "trained"
  bool use_project_venv;       // Whether to use project-specific virtual environment

  PluginConfig();
  QJsonObject ToJson() const;
  static PluginConfig FromJson(const QJsonObject& json);
};

// Image crop configuration (for preprocessing during import)
struct CropConfig
{
  bool enabled;
  int x;       // Top-left X coordinate
  int y;       // Top-left Y coordinate
  int width;   // Crop width (0 = use full image width)
  int height;  // Crop height (0 = use full image height)

  CropConfig();
  QJsonObject ToJson() const;
  static CropConfig FromJson(const QJsonObject& json);
};

// Data files (thermal TXT, numeric TIFF, 16-bit PNG, NumPy, FLIR JPEG) of images/ that are
// annotated in place, see rawdata.h
struct RawDataConfig
{
  // Lower-case, without a dot; empty = raw files are not listed. New projects have npy as well
  // (projectcreator.cpp); others may keep arrays in images/ that are not images.
  QStringList extensions{"txt", "tif", "tiff"};
  // Grey levels: from the 1st to the 99th percentile of each file, or range_min (black) to
  // range_max (white) for all files.
  bool auto_range = true;
  double range_min = 10.0;
  double range_max = 40.0;
  // Numeric TIFF, 16-bit PNG and NumPy files only: value = stored value * scale + offset, in `unit`
  // (free text). The range above applies to these values, not to the stored ones.
  double scale = 1.0;
  double offset = 0.0;
  QString unit;
  // Stored value that means "no data"; nullopt = the one a file declares (TIFF and PNG).
  std::optional<double> nodata;
  double isoline_step = 0.0;  // in `unit`; 0 = from the display range of each file
  // Show FLIR JPEG files as the temperatures they contain instead of the camera's picture. Off
  // for projects saved without the setting: their labels may belong to a cropped picture.
  bool flir_jpeg = false;
  // Show 16-bit greyscale PNG files as the values they contain instead of as a picture. Off for
  // projects saved without the setting.
  bool png16 = false;

  bool operator==(const RawDataConfig& other) const
  {
    return extensions == other.extensions && auto_range == other.auto_range &&
           range_min == other.range_min && range_max == other.range_max && scale == other.scale &&
           offset == other.offset && unit == other.unit && nodata == other.nodata &&
           isoline_step == other.isoline_step && flir_jpeg == other.flir_jpeg &&
           png16 == other.png16;
  }
  bool operator!=(const RawDataConfig& other) const { return !(*this == other); }
  QJsonObject ToJson() const;
  static RawDataConfig FromJson(const QJsonObject& json);
};

// Import path configuration for generating file prefixes
struct ImportPathConfig
{
  QString base_path;           // Base path to strip (e.g., "/home/user/Images")
  QStringList skip_folders;    // Folders to skip in remaining path (e.g., ["BMP", "Dane_Surowe"])
  
  ImportPathConfig();
  QJsonObject ToJson() const;
  static ImportPathConfig FromJson(const QJsonObject& json);

  // Prefix that Add Images and Import Data as Image put in front of the file name of
  // `source_path`: FolderPathPrefix() when base_path is set, else empty (without a base path
  // every name would start with the whole absolute folder path).
  QString FilePrefix(const QString& source_path) const;
  // The folders of the absolute path of `source_path` below base_path (all of them when
  // base_path is empty or not a parent), without skip_folders, joined with '_' and ending in
  // '_' (empty when no folder is left). Add Images used it also without a base path in old
  // versions; it still recognises images added that way.
  QString FolderPathPrefix(const QString& source_path) const;
};

// Train/Val/Test split configuration
struct SplitConfig
{
  bool enabled;
  double target_train_ratio;
  double target_val_ratio;
  double target_test_ratio;
  QString hash_salt;  // UUID for deterministic assignment

  SplitConfig();
  QJsonObject ToJson() const;
  static SplitConfig FromJson(const QJsonObject& json);
};

// Model version tracking
struct ModelVersion
{
  QString name;
  QString path;
  QDateTime timestamp;
  int training_images_count;
  QString notes;
  QJsonObject unknown_keys;  // Keys this version does not know, written back unchanged

  ModelVersion();
  QJsonObject ToJson() const;
  static ModelVersion FromJson(const QJsonObject& json);
};

// Value of the project file's "annotation_type". Not used by the application
// (the canvas always draws polygons) and not editable in the settings; it is
// read and written back unchanged so older project files keep their content.
// Dataset export to bounding boxes is chosen in DatasetExportOptions instead.
enum class AnnotationType
{
  Polygon,
  BoundingBox
};

class ProjectConfig
{
 public:
  // Major "version" of the project file format this build writes and fully
  // understands. A file with a higher major version was written by a newer
  // PolySeg: it still loads (unknown keys are kept, the version is written back
  // unchanged), but callers ask the user first (see IsNewerMajorVersion()).
  static constexpr int kSupportedMajorVersion = 1;

  ProjectConfig();

  // Project files a user may mean by `path`: the file itself when it is a
  // *.polyseg file, or the *.polyseg files directly inside a folder (any name;
  // "<folder name>.polyseg" first, then by name). Empty when there is none.
  static QStringList FindProjectFiles(const QString& path);
  // Major number of a "version" value ("1.0" -> 1, "2" -> 2); 0 when it does
  // not start with a number.
  static int MajorVersion(const QString& version);

  // Returns false and leaves the config unchanged when the file cannot be read
  // or is not a JSON object; `error` then receives a message for the user
  // (file path, and line, column and offset for invalid JSON).
  bool LoadFromFile(const QString& filepath, QString* error = nullptr);
  // Writes the project file atomically (see atomicfile.h). Returns false on
  // failure, keeping the previous file; `error` receives the reason.
  bool SaveToFile(const QString& filepath, QString* error = nullptr);
  // Creates a new project on disk: `directory` with images/, labels/ and
  // models/, and the project file `<directory>/<name>.polyseg` written from
  // this config (name, directory and statistics are set first). On failure
  // the folders that are still empty are removed again, so a retry with the
  // same name does not find a half-created project, and `error` receives the
  // reason. Callers should work on a copy and keep it only on success.
  bool CreateProject(const QString& directory, const QString& name,
                     QString* project_file_path, QString* error = nullptr);

  void AddClass(const QString& name, const QColor& color, int index = -1);
  void RemoveClass(int class_id);
  void UpdateClass(int class_id, const QString& name, const QColor& color, int index = -1);
  void MoveClass(int class_id, int direction);  // -1 for up, +1 for down
  void ReindexClasses();                        // Auto-update indices based on current order
  void ReorderClasses(const QVector<ProjectClass>& new_order);  // Replace with new order
  ProjectClass* GetClass(int class_id);
  const QVector<ProjectClass>& GetClasses() const { return classes_; }

  QString GetProjectName() const { return project_name_; }
  void SetProjectName(const QString& name) { project_name_ = name; }

  AnnotationType GetAnnotationType() const { return annotation_type_; }
  void SetAnnotationType(AnnotationType type) { annotation_type_ = type; }

  QString GetVersion() const { return version_; }
  // True when the loaded file was written by a newer major format version.
  bool IsNewerMajorVersion() const { return MajorVersion(version_) > kSupportedMajorVersion; }

  // Project directory management
  QString GetProjectDirectory() const { return project_directory_; }
  void SetProjectDirectory(const QString& dir) { project_directory_ = dir; }

  // Plugin management
  PluginConfig& GetPluginConfig() { return plugin_config_; }
  const PluginConfig& GetPluginConfig() const { return plugin_config_; }
  void SetPluginConfig(const PluginConfig& config) { plugin_config_ = config; }
  bool IsPluginEnabled() const { return plugin_config_.enabled; }

  // Statistics
  int GetTotalImages() const { return total_images_; }
  int GetLabeledImages() const { return labeled_images_; }
  int GetTotalPolygons() const { return total_polygons_; }
  void SetTotalImages(int count) { total_images_ = count; }
  void IncrementLabeledImages() { labeled_images_++; }
  void UpdateStatistics(int total, int labeled, int polygons)
  {
    total_images_ = total;
    labeled_images_ = labeled;
    total_polygons_ = polygons;
  }

  // Train/Val/Test Split Management
  SplitConfig& GetSplitConfig() { return split_config_; }
  const SplitConfig& GetSplitConfig() const { return split_config_; }
  void SetSplitConfig(const SplitConfig& config) { split_config_ = config; }
  bool IsSplitEnabled() const { return split_config_.enabled; }

  // Image Crop Management
  CropConfig& GetCropConfig() { return crop_config_; }
  const CropConfig& GetCropConfig() const { return crop_config_; }
  void SetCropConfig(const CropConfig& config) { crop_config_ = config; }
  bool IsCropEnabled() const { return crop_config_.enabled; }

  // Import Path Management
  ImportPathConfig& GetImportPathConfig() { return import_path_config_; }
  const ImportPathConfig& GetImportPathConfig() const { return import_path_config_; }
  void SetImportPathConfig(const ImportPathConfig& config) { import_path_config_ = config; }

  // Image file extensions listed from images/ and offered by Add Images (see
  // imageextensions.h), lower-case and without dots. Stored as
  // "image_extensions" only when it differs from the defaults, so project
  // files without the key load and save unchanged.
  const QStringList& GetImageExtensions() const { return image_extensions_; }
  // Normalized with imageextensions::Parse(); an empty list means the defaults.
  void SetImageExtensions(const QStringList& extensions);

  // Raw data files listed as images; saved as "raw_data" only when it differs from the
  // defaults. Extensions are normalized; a range without extent keeps the defaults.
  const RawDataConfig& GetRawDataConfig() const { return raw_data_config_; }
  void SetRawDataConfig(const RawDataConfig& config);

  // Name of the palette data files are shown in (displaypalette.h); empty = as the user chose in
  // View > Colours. Saved as "display_palette" only when set.
  const QString& GetDisplayPalette() const { return display_palette_; }
  void SetDisplayPalette(const QString& name) { display_palette_ = name; }

  // Dataset export options (Import/Export Settings). The precision is clamped
  // by segcore::ClampNormalizedPrecision(). They only affect
  // File > Export Dataset; the project's labels/*.txt always use six decimals.
  const DatasetExportOptions& GetExportOptions() const { return export_options_; }
  void SetExportOptions(const DatasetExportOptions& options);

  const QMap<QString, QString>& GetImageSplits() const { return image_splits_; }
  QString GetImageSplit(const QString& filename) const;
  void SetImageSplit(const QString& filename, const QString& split);
  // Drops the split assignment of `filename`; false when it had none.
  bool RemoveImageSplit(const QString& filename);
  void ClearImageSplits() { image_splits_.clear(); }
  void ResetAllSplits();
  QStringList GetImageFiles() const;

  QString DeterministicSplitForImage(const QString& filename) const;
  // Assigns a split to each image of `all_images` that has none (splits
  // enabled only). Existing assignments never change.
  void UpdateImageSplits(const QStringList& all_images);
  // Images per file written by GenerateSplitFiles().
  struct SplitCounts
  {
    int train = 0;
    int val = 0;
    int test = 0;
  };
  // Removes the assignments of images that no longer exist in `images_dir`
  // (deleted or renamed); the others are kept. Nothing is removed when
  // `images_dir` itself does not exist (e.g. on an unmounted drive).
  void PruneImageSplits(const QString& images_dir);
  // Writes splits/{train,val,test}.txt atomically, listing only
  // `labeled_images` (file names in <project_dir>/images). Splits enabled: each
  // image goes to its assigned split (DeterministicSplitForImage() when it has
  // none). Splits disabled: all images go to train.txt; val.txt and test.txt
  // are empty (trainingdataset::DataYaml() then points val at train.txt). The number of images per
  // file goes to `counts`. Returns false (and the reason in `error`) when a file cannot be written.
  bool GenerateSplitFiles(const QString& project_dir, const QStringList& labeled_images,
                          SplitCounts* counts = nullptr, QString* error = nullptr);

  int GetTrainCount() const;
  int GetValCount() const;
  int GetTestCount() const;

  // Paths referenced by a project (model files, plugin script) are stored
  // relative to the project directory when they are inside it, so a copy of
  // the project folder at another path or disk keeps working. Paths outside
  // the project stay absolute.
  //
  // `path` as it is stored: relative ('/' separated) when it is inside
  // `project_dir` (a relative path is taken relative to `project_dir`),
  // otherwise absolute. Empty `path` or `project_dir`: `path` unchanged.
  static QString StoredPath(const QString& path, const QString& project_dir);
  // True when `path` (relative to `project_dir` when relative) is not inside
  // `project_dir`.
  static bool IsOutsideProject(const QString& path, const QString& project_dir);
  // `path` for display: native separators, with " (outside the project)" added
  // when IsOutsideProject().
  static QString ShownPath(const QString& path, const QString& project_dir);

  // Model Version Management. Add and Update store the path with StoredPath()
  // when the project directory is set.
  const QList<ModelVersion>& GetModelVersions() const { return model_versions_; }
  void AddModelVersion(const ModelVersion& model);
  void RemoveModelVersion(int index);
  void UpdateModelVersion(int index, const ModelVersion& model);
  // Absolute path of a model version's file in the project directory.
  QString ModelFilePath(const ModelVersion& model) const;
  // Rewrites the model paths with StoredPath() for the project directory:
  // absolute paths inside the project (projects saved by old versions) become
  // relative, relative paths that lead outside ("../") become absolute. Each
  // path keeps pointing at the same file. Called after loading a project.
  void StoreModelPathsRelative();
  // One message listing the files the project refers to that do not exist
  // (model versions, plugin script, the plugin's "model" setting when it is a
  // path), each file once, e.g. after a restore without them; empty when all
  // exist.
  QString MissingFilesWarning() const;

  // Edge assist parameters (EdgeAssistSettings::MergeIntoProjectBlock, stored as
  // "edge_assist"). Empty when the project file has none (projects created before
  // the parameters moved into the project): callers then fall back to the user's
  // QSettings, and the project file is written without the block, unchanged.
  bool HasEdgeAssistSettings() const { return !edge_assist_settings_.isEmpty(); }
  const QJsonObject& GetEdgeAssistSettings() const { return edge_assist_settings_; }
  void SetEdgeAssistSettings(const QJsonObject& json) { edge_assist_settings_ = json; }

 private:
  QString version_;
  QString project_name_;
  QString project_directory_;
  AnnotationType annotation_type_;
  QVector<ProjectClass> classes_;
  int next_class_id_;
  PluginConfig plugin_config_;

  // Statistics
  int total_images_;
  int labeled_images_;
  int total_polygons_;

  // Image Crop Configuration
  CropConfig crop_config_;

  QStringList image_extensions_;
  RawDataConfig raw_data_config_;
  QString display_palette_;

  // Import Path Configuration
  ImportPathConfig import_path_config_;

  // Dataset Export Options
  DatasetExportOptions export_options_;

  // Train/Val/Test Splits
  SplitConfig split_config_;
  QMap<QString, QString> image_splits_;  // filename → "train"/"val"/"test"

  // Model Versions
  QList<ModelVersion> model_versions_;

  // Edge assist parameters (opaque here; owned by EdgeAssistSettings)
  QJsonObject edge_assist_settings_;

  // Keys of the loaded file this version does not know: top level, and per
  // section object ("plugin", "crop_config", ...). Written back unchanged on
  // save, so a newer PolySeg or another tool does not lose its data.
  QJsonObject unknown_keys_;
  QMap<QString, QJsonObject> unknown_section_keys_;

  QJsonObject ToJson() const;
  void FromJson(const QJsonObject& json);
};

#endif  // PROJECTCONFIG_H
