#include "projectconfig.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <cmath>

#include "atomicfile.h"
#include "imageextensions.h"
#include "logger.h"
#include "plugincommand.h"
#include "rawdata.h"

namespace
{

#ifdef Q_OS_WIN
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseInsensitive;
#else
constexpr Qt::CaseSensitivity kPathCase = Qt::CaseSensitive;
#endif

QJsonObject ExportOptionsToJson(const DatasetExportOptions& options)
{
  QJsonObject obj;
  obj["format"] = DatasetExportFormatToString(options.format);
  obj["precision"] = options.precision;
  return obj;
}

// Missing keys give the defaults; an unknown format is logged and replaced by
// the default. The caller clamps the precision.
DatasetExportOptions ExportOptionsFromJson(const QJsonObject& json)
{
  DatasetExportOptions options;
  const QString format = json["format"].toString();
  if (!format.isEmpty())
  {
    if (auto parsed = DatasetExportFormatFromString(format))
    {
      options.format = *parsed;
    }
    else
    {
      spdlog::warn("Unknown export format '{}' in project file, using segmentation",
                   format.toStdString());
    }
  }
  options.precision = json["precision"].toInt(segcore::kDefaultNormalizedPrecision);
  return options;
}

// A timeout in seconds as read from JSON: below one second (or not a number) `default_s`, longer
// than PluginConfig::kMaxTimeoutS cut to it. Read as double, so 1e10 is cut, not refused.
int NormalizeTimeoutS(const QJsonValue& value, int default_s)
{
  const double seconds = value.toDouble(0.0);
  if (!(seconds >= 1.0))
  {
    return default_s;
  }
  return static_cast<int>(std::min(seconds, static_cast<double>(PluginConfig::kMaxTimeoutS)));
}

// Longest unit of pixel values: it is part of status bar and table texts.
constexpr int kMaxUnitLength = 32;

// Keys written by ToJson() (also those written only when set) per object. A
// loaded key that is not listed is kept as unknown and written back unchanged,
// so a key listed here that a later save omits is really removed.
const QStringList kProjectKeys = {
    "version",        "name",           "annotation_type", "modified",           "classes",
    "plugin",         "statistics",     "crop_config",     "import_path_config", "image_extensions",
    "export_options", "split_config",   "image_splits",    "model_versions",     "edge_assist",
    "raw_data",       "display_palette"};
const QStringList kClassKeys = {"id", "index", "name", "color", "description", "example_images"};
const QStringList kModelVersionKeys = {"name", "path", "timestamp", "training_images_count",
                                       "notes"};
// Section objects of the project file whose unknown keys are kept.
const QMap<QString, QStringList> kSectionKeys = {
    {"plugin",
     {"enabled", "name", "interpreter", "env_setup", "command", "script_path", "detect_args",
      "train_args", "serve_args", "startup_timeout_s", "image_timeout_s", "settings", "plugin_id",
      "architecture", "backbone", "pretrained_model_id", "model_source", "use_project_venv"}},
    {"statistics", {"total_images", "labeled_images", "total_polygons"}},
    {"crop_config", {"enabled", "x", "y", "width", "height"}},
    {"import_path_config", {"base_path", "skip_folders"}},
    {"raw_data",
     {"extensions", "auto_range", "range_min", "range_max", "scale", "offset", "unit", "nodata",
      "isoline_step", "flir_jpeg", "png16"}},
    {"export_options", {"format", "precision"}},
    {"split_config",
     {"enabled", "target_train_ratio", "target_val_ratio", "target_test_ratio", "hash_salt"}},
};

// The keys of `json` that are not in `known`.
QJsonObject UnknownKeys(const QJsonObject& json, const QStringList& known)
{
  QJsonObject unknown;
  for (auto it = json.begin(); it != json.end(); ++it)
  {
    if (!known.contains(it.key()))
      unknown.insert(it.key(), it.value());
  }
  return unknown;
}

// Adds the `unknown` keys to `obj`; a key `obj` already has keeps its value.
void AddUnknownKeys(QJsonObject* obj, const QJsonObject& unknown)
{
  for (auto it = unknown.begin(); it != unknown.end(); ++it)
  {
    if (!obj->contains(it.key()))
      obj->insert(it.key(), it.value());
  }
}

}  // namespace

PluginConfig::PluginConfig()
    : enabled(false),
      name("AI Plugin"),
      interpreter(""),
      env_setup(""),
      command(plugincommand::PythonCommands().first()),
      script_path(""),
      detect_args(""),
      train_args(""),
      startup_timeout_s(120),
      image_timeout_s(30),
      plugin_id(""),
      architecture(""),
      backbone(""),
      pretrained_model_id(""),
      model_source(""),
      use_project_venv(false)
{
}

QJsonObject PluginConfig::ToJson() const
{
  QJsonObject obj;
  obj["enabled"] = enabled;
  obj["name"] = name;
  obj["interpreter"] = interpreter;
  // env_setup is written only while it holds a legacy value that could not be
  // migrated, so the user does not lose it before replacing it.
  if (!env_setup.isEmpty())
  {
    obj["env_setup"] = env_setup;
  }
  obj["command"] = command;
  obj["script_path"] = script_path;
  obj["detect_args"] = detect_args;
  obj["train_args"] = train_args;
  // Serve mode fields are written only when set, so projects without serve mode
  // are saved exactly as before.
  const PluginConfig defaults;
  if (!serve_args.isEmpty())
  {
    obj["serve_args"] = serve_args;
  }
  if (startup_timeout_s != defaults.startup_timeout_s)
  {
    obj["startup_timeout_s"] = startup_timeout_s;
  }
  if (image_timeout_s != defaults.image_timeout_s)
  {
    obj["image_timeout_s"] = image_timeout_s;
  }

  QJsonObject settings_obj;
  for (auto it = settings.begin(); it != settings.end(); ++it)
  {
    settings_obj[it.key()] = it.value();
  }
  obj["settings"] = settings_obj;

  // Wizard-configured fields
  obj["plugin_id"] = plugin_id;
  obj["architecture"] = architecture;
  obj["backbone"] = backbone;
  obj["pretrained_model_id"] = pretrained_model_id;
  obj["model_source"] = model_source;
  obj["use_project_venv"] = use_project_venv;

  return obj;
}

PluginConfig PluginConfig::FromJson(const QJsonObject& json)
{
  PluginConfig pc;
  pc.enabled = json["enabled"].toBool(false);
  pc.name = json["name"].toString("AI Plugin");
  pc.interpreter = json["interpreter"].toString("");
  pc.env_setup = json["env_setup"].toString("").trimmed();
  if (!pc.env_setup.isEmpty() && pc.interpreter.isEmpty())
  {
    // Projects written before plugins ran without a shell: "source X/bin/activate"
    // becomes the interpreter X/bin/python.
    const QString migrated = plugincommand::InterpreterFromEnvSetup(pc.env_setup);
    if (!migrated.isEmpty())
    {
      spdlog::info("Plugin env_setup \"{}\" migrated to interpreter \"{}\"",
                   pc.env_setup.toStdString(), migrated.toStdString());
      pc.interpreter = migrated;
      pc.env_setup.clear();
    }
  }
  if (!pc.env_setup.isEmpty())
  {
    spdlog::warn("{}", plugincommand::IgnoredEnvSetupNotice(pc.env_setup).toStdString());
  }
  pc.command = json["command"].toString("python3");
  pc.script_path = json["script_path"].toString("");
  pc.detect_args = json["detect_args"].toString("");
  pc.train_args = json["train_args"].toString("");
  pc.serve_args = json["serve_args"].toString("");
  // Timeouts below one second would fail every run: such values fall back to the defaults.
  // Longer ones are cut to the maximum (the settings tab allows no more, and milliseconds must
  // fit an int).
  const PluginConfig defaults;
  pc.startup_timeout_s = NormalizeTimeoutS(json["startup_timeout_s"], defaults.startup_timeout_s);
  pc.image_timeout_s = NormalizeTimeoutS(json["image_timeout_s"], defaults.image_timeout_s);

  QJsonObject settings_obj = json["settings"].toObject();
  for (auto it = settings_obj.begin(); it != settings_obj.end(); ++it)
  {
    pc.settings[it.key()] = it.value().toString();
  }

  // Set defaults if not present
  if (!pc.settings.contains("base_model"))
  {
    pc.settings["base_model"] = "";
  }
  if (!pc.settings.contains("model"))
  {
    pc.settings["model"] = "";
  }

  // Wizard-configured fields
  pc.plugin_id = json["plugin_id"].toString("");
  pc.architecture = json["architecture"].toString("");
  pc.backbone = json["backbone"].toString("");
  pc.pretrained_model_id = json["pretrained_model_id"].toString("");
  pc.model_source = json["model_source"].toString("");
  pc.use_project_venv = json["use_project_venv"].toBool(false);

  return pc;
}

// CropConfig implementation
CropConfig::CropConfig()
    : enabled(false),
      x(0),
      y(0),
      width(0),
      height(0)
{
}

QJsonObject CropConfig::ToJson() const
{
  QJsonObject obj;
  obj["enabled"] = enabled;
  obj["x"] = x;
  obj["y"] = y;
  obj["width"] = width;
  obj["height"] = height;
  return obj;
}

CropConfig CropConfig::FromJson(const QJsonObject& json)
{
  CropConfig cc;
  cc.enabled = json["enabled"].toBool(false);
  cc.x = json["x"].toInt(0);
  cc.y = json["y"].toInt(0);
  cc.width = json["width"].toInt(0);
  cc.height = json["height"].toInt(0);
  return cc;
}

// ImportPathConfig implementation
ImportPathConfig::ImportPathConfig()
    : base_path(""),
      skip_folders(QStringList() << "BMP" << "Dane_Surowe")
{
}

QJsonObject ImportPathConfig::ToJson() const
{
  QJsonObject obj;
  obj["base_path"] = base_path;
  QJsonArray arr;
  for (const QString& folder : skip_folders)
  {
    arr.append(folder);
  }
  obj["skip_folders"] = arr;
  return obj;
}

QString ImportPathConfig::FilePrefix(const QString& source_path) const
{
  return base_path.isEmpty() ? QString() : FolderPathPrefix(source_path);
}

QString ImportPathConfig::FolderPathPrefix(const QString& source_path) const
{
  const QString dir_path = QFileInfo(source_path).absolutePath();
  QString remaining_path = dir_path;
  if (!base_path.isEmpty() && dir_path.startsWith(QDir::fromNativeSeparators(base_path), kPathCase))
  {
    remaining_path = dir_path.mid(base_path.length());
  }
#ifdef Q_OS_WIN
  remaining_path.remove(':');  // of the drive; the prefix becomes part of a file name
#endif
  QStringList parts;
  for (const QString& part : remaining_path.split("/", Qt::SkipEmptyParts))
  {
    if (!skip_folders.contains(part))
    {
      parts.append(part);
    }
  }
  return parts.isEmpty() ? QString() : parts.join("_") + "_";
}

ImportPathConfig ImportPathConfig::FromJson(const QJsonObject& json)
{
  ImportPathConfig ipc;
  ipc.base_path = json["base_path"].toString("");
  
  QJsonArray arr = json["skip_folders"].toArray();
  ipc.skip_folders.clear();
  for (const QJsonValue& val : arr)
  {
    ipc.skip_folders.append(val.toString());
  }
  
  // If no skip_folders in JSON, use defaults
  if (ipc.skip_folders.isEmpty())
  {
    ipc.skip_folders << "BMP" << "Dane_Surowe";
  }
  
  return ipc;
}

// SplitConfig implementation
SplitConfig::SplitConfig()
    : enabled(false),
      target_train_ratio(0.7),
      target_val_ratio(0.2),
      target_test_ratio(0.1),
      hash_salt(QUuid::createUuid().toString())
{
}

QJsonObject SplitConfig::ToJson() const
{
  QJsonObject obj;
  obj["enabled"] = enabled;
  obj["target_train_ratio"] = target_train_ratio;
  obj["target_val_ratio"] = target_val_ratio;
  obj["target_test_ratio"] = target_test_ratio;
  obj["hash_salt"] = hash_salt;
  return obj;
}

SplitConfig SplitConfig::FromJson(const QJsonObject& json)
{
  SplitConfig sc;
  sc.enabled = json["enabled"].toBool(false);
  sc.target_train_ratio = json["target_train_ratio"].toDouble(0.7);
  sc.target_val_ratio = json["target_val_ratio"].toDouble(0.2);
  sc.target_test_ratio = json["target_test_ratio"].toDouble(0.1);
  sc.hash_salt = json["hash_salt"].toString(QUuid::createUuid().toString());
  return sc;
}

// ModelVersion implementation
ModelVersion::ModelVersion()
    : name(""),
      path(""),
      timestamp(QDateTime::currentDateTime()),
      training_images_count(0),
      notes("")
{
}

QJsonObject ModelVersion::ToJson() const
{
  QJsonObject obj;
  obj["name"] = name;
  obj["path"] = path;
  obj["timestamp"] = timestamp.toString(Qt::ISODate);
  obj["training_images_count"] = training_images_count;
  obj["notes"] = notes;
  AddUnknownKeys(&obj, unknown_keys);
  return obj;
}

ModelVersion ModelVersion::FromJson(const QJsonObject& json)
{
  ModelVersion mv;
  mv.name = json["name"].toString();
  mv.path = json["path"].toString();
  mv.timestamp = QDateTime::fromString(json["timestamp"].toString(), Qt::ISODate);
  mv.training_images_count = json["training_images_count"].toInt(0);
  mv.notes = json["notes"].toString();
  mv.unknown_keys = UnknownKeys(json, kModelVersionKeys);
  return mv;
}

QJsonObject ProjectClass::ToJson() const
{
  QJsonObject obj;
  obj["id"] = id;
  obj["index"] = index;
  obj["name"] = name;
  obj["color"] = color.name();
  if (!description.isEmpty())
    obj["description"] = description;
  if (!example_images.isEmpty())
    obj["example_images"] = QJsonArray::fromStringList(example_images);
  AddUnknownKeys(&obj, unknown_keys);
  return obj;
}

ProjectClass ProjectClass::FromJson(const QJsonObject& json)
{
  ProjectClass pc;
  pc.id = json["id"].toInt();
  pc.index = json["index"].toInt(0);
  pc.name = json["name"].toString();
  pc.color = QColor(json["color"].toString());
  pc.description = json["description"].toString();
  for (const auto& image : json["example_images"].toArray())
  {
    if (image.isString())
      pc.example_images.append(image.toString());
  }
  pc.unknown_keys = UnknownKeys(json, kClassKeys);
  return pc;
}

ProjectConfig::ProjectConfig()
    : version_("1.0"),
      project_name_("Untitled Project"),
      project_directory_(""),
      annotation_type_(AnnotationType::Polygon),
      next_class_id_(0),
      total_images_(0),
      labeled_images_(0),
      total_polygons_(0),
      image_extensions_(imageextensions::DefaultExtensions())
{
}

void ProjectConfig::SetImageExtensions(const QStringList& extensions)
{
  image_extensions_ = imageextensions::Parse(extensions.join(','));
}

void ProjectConfig::SetRawDataConfig(const RawDataConfig& config)
{
  raw_data_config_ = config;
  raw_data_config_.extensions = imageextensions::ParseList(config.extensions.join(','));
  if (!(config.range_min < config.range_max))  // also NaN
  {
    raw_data_config_.range_min = RawDataConfig().range_min;
    raw_data_config_.range_max = RawDataConfig().range_max;
  }
  // A scale of 0 would erase the data
  if (!std::isfinite(config.scale) || config.scale == 0.0)
    raw_data_config_.scale = RawDataConfig().scale;
  if (!std::isfinite(config.offset))
    raw_data_config_.offset = RawDataConfig().offset;
  if (config.nodata.has_value() && !std::isfinite(*config.nodata))
    raw_data_config_.nodata.reset();  // NaN is always NoData
  if (!std::isfinite(config.isoline_step) || config.isoline_step < 0.0)
    raw_data_config_.isoline_step = RawDataConfig().isoline_step;
  raw_data_config_.unit = config.unit.simplified().left(kMaxUnitLength);
}

QJsonObject RawDataConfig::ToJson() const
{
  QJsonObject json{{"extensions", QJsonArray::fromStringList(extensions)},
                   {"auto_range", auto_range},
                   {"range_min", range_min},
                   {"range_max", range_max}};
  // Only what is set, so projects without numeric TIFF files keep their content
  const RawDataConfig defaults;
  if (scale != defaults.scale)
    json["scale"] = scale;
  if (offset != defaults.offset)
    json["offset"] = offset;
  if (!unit.isEmpty())
    json["unit"] = unit;
  if (nodata.has_value())
    json["nodata"] = *nodata;
  if (isoline_step != defaults.isoline_step)
    json["isoline_step"] = isoline_step;
  if (flir_jpeg != defaults.flir_jpeg)
    json["flir_jpeg"] = flir_jpeg;
  if (png16 != defaults.png16)
    json["png16"] = png16;
  return json;
}

RawDataConfig RawDataConfig::FromJson(const QJsonObject& json)
{
  RawDataConfig config;
  if (json["extensions"].isArray())
  {
    config.extensions.clear();
    for (const QJsonValue& value : json["extensions"].toArray())
      config.extensions.append(value.toString());
  }
  config.auto_range = json["auto_range"].toBool(config.auto_range);
  config.range_min = json["range_min"].toDouble(config.range_min);
  config.range_max = json["range_max"].toDouble(config.range_max);
  config.scale = json["scale"].toDouble(config.scale);
  config.offset = json["offset"].toDouble(config.offset);
  config.unit = json["unit"].toString();
  if (json["nodata"].isDouble())
    config.nodata = json["nodata"].toDouble();
  config.isoline_step = json["isoline_step"].toDouble(config.isoline_step);
  config.flir_jpeg = json["flir_jpeg"].toBool(config.flir_jpeg);
  config.png16 = json["png16"].toBool(config.png16);
  return config;
}

QStringList ProjectConfig::FindProjectFiles(const QString& path)
{
  const QFileInfo info(path);
  if (info.isFile())
  {
    if (info.suffix().compare("polyseg", Qt::CaseInsensitive) == 0)
      return {path};
    return {};
  }
  if (!info.isDir())
    return {};

  const QDir dir(path);
  QStringList files;
  const QString conventional = dir.dirName() + ".polyseg";
  for (const QString& name : dir.entryList({"*.polyseg"}, QDir::Files, QDir::Name))
  {
    if (name == conventional)
      files.prepend(dir.filePath(name));
    else
      files.append(dir.filePath(name));
  }
  return files;
}

int ProjectConfig::MajorVersion(const QString& version)
{
  bool ok = false;
  const int major = version.trimmed().section('.', 0, 0).toInt(&ok);
  return (ok && major > 0) ? major : 0;
}

bool ProjectConfig::LoadFromFile(const QString& filepath, QString* error)
{
  const QString shown_path = QDir::toNativeSeparators(filepath);
  const auto fail = [&](const QString& reason)
  {
    spdlog::error("Cannot load project: {}", reason.toStdString());
    if (error != nullptr)
      *error = reason;
    return false;
  };

  QFile file(filepath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    return fail(QString("Cannot open %1: %2").arg(shown_path, file.errorString()));
  }

  const QByteArray data = file.readAll();
  file.close();
  if (data.trimmed().isEmpty())
  {
    return fail(QString("%1 is empty.").arg(shown_path));
  }

  QJsonParseError parse_error;
  const QJsonDocument doc = QJsonDocument::fromJson(data, &parse_error);
  if (parse_error.error != QJsonParseError::NoError)
  {
    // Line and column of the offset (bytes, counted from 1) for a text editor.
    const int offset = parse_error.offset;
    const QByteArray before = data.left(offset);
    const int line = static_cast<int>(before.count('\n')) + 1;
    const int column = offset - static_cast<int>(before.lastIndexOf('\n') + 1) + 1;
    return fail(QString("Invalid JSON in %1 at line %2, column %3 (offset %4): %5")
                    .arg(shown_path)
                    .arg(line)
                    .arg(column)
                    .arg(offset)
                    .arg(parse_error.errorString()));
  }
  if (!doc.isObject())
  {
    return fail(QString("%1 is not a PolySeg project file: its JSON root is not an object.")
                    .arg(shown_path));
  }

  FromJson(doc.object());
  return true;
}

bool ProjectConfig::SaveToFile(const QString& filepath, QString* error)
{
  // Atomic replace: auto-save and cloud sync never see a truncated project file.
  QString reason;
  QJsonDocument doc(ToJson());
  if (!atomicfile::WriteFile(filepath, doc.toJson(QJsonDocument::Indented),
                             atomicfile::Mode::kText, &reason))
  {
    spdlog::error("Failed to save project file: {}", reason.toStdString());
    if (error != nullptr) *error = reason;
    return false;
  }

  spdlog::info("Project saved to: {}", filepath.toStdString());
  return true;
}

bool ProjectConfig::CreateProject(const QString& directory, const QString& name,
                                  QString* project_file_path, QString* error)
{
  const QStringList subdirs = {directory + "/images", directory + "/labels",
                               directory + "/models"};
  // rmdir() only removes empty directories: nothing written by others is lost.
  const auto remove_empty_dirs = [&]()
  {
    QDir dir;
    for (const QString& subdir : subdirs)
      dir.rmdir(subdir);
    dir.rmdir(directory);
  };

  QDir dir;
  for (const QString& subdir : subdirs)
  {
    if (!dir.mkpath(subdir))
    {
      remove_empty_dirs();
      if (error != nullptr) *error = QString("Cannot create directory %1").arg(subdir);
      return false;
    }
  }

  SetProjectName(name);
  SetProjectDirectory(directory);
  UpdateStatistics(0, 0, 0);

  const QString file_path = directory + "/" + name + ".polyseg";
  if (!SaveToFile(file_path, error))
  {
    remove_empty_dirs();
    return false;
  }
  if (project_file_path != nullptr) *project_file_path = file_path;
  return true;
}

void ProjectConfig::AddClass(const QString& name, const QColor& color, int index)
{
  ProjectClass pc;
  pc.id = next_class_id_++;
  pc.name = name;
  pc.color = color;
  pc.index = (index >= 0) ? index : classes_.size();
  classes_.push_back(pc);

  spdlog::info("Added class: {} (id={}, index={}, color={})", name.toStdString(), pc.id, pc.index,
               color.name().toStdString());
}

void ProjectConfig::RemoveClass(int class_id)
{
  for (int i = 0; i < classes_.size(); ++i)
  {
    if (classes_[i].id == class_id)
    {
      spdlog::info("Removed class: {}", classes_[i].name.toStdString());
      classes_.removeAt(i);
      return;
    }
  }
}

void ProjectConfig::UpdateClass(int class_id, const QString& name, const QColor& color, int index)
{
  for (auto& pc : classes_)
  {
    if (pc.id == class_id)
    {
      pc.name = name;
      pc.color = color;
      if (index >= 0)
      {
        pc.index = index;
      }
      spdlog::info("Updated class id={} to: {}", class_id, name.toStdString());
      return;
    }
  }
}

ProjectClass* ProjectConfig::GetClass(int class_id)
{
  for (auto& pc : classes_)
  {
    if (pc.id == class_id)
    {
      return &pc;
    }
  }
  return nullptr;
}

void ProjectConfig::MoveClass(int class_id, int direction)
{
  int idx = -1;
  for (int i = 0; i < classes_.size(); ++i)
  {
    if (classes_[i].id == class_id)
    {
      idx = i;
      break;
    }
  }

  if (idx < 0)
  {
    return;  // Class not found
  }

  int new_idx = idx + direction;
  if (new_idx < 0 || new_idx >= classes_.size())
  {
    return;  // Out of bounds
  }

  // Swap classes
  classes_.swapItemsAt(idx, new_idx);

  // Reindex all classes based on new order
  ReindexClasses();
}

void ProjectConfig::ReindexClasses()
{
  for (int i = 0; i < classes_.size(); ++i)
  {
    classes_[i].index = i;
  }
}

void ProjectConfig::ReorderClasses(const QVector<ProjectClass>& new_order)
{
  classes_ = new_order;
  ReindexClasses();
}

QJsonObject ProjectConfig::ToJson() const
{
  QJsonObject obj;
  obj["version"] = version_;
  obj["name"] = project_name_;
  obj["annotation_type"] = (annotation_type_ == AnnotationType::Polygon) ? "polygon" : "boundingbox";
  obj["modified"] = QDateTime::currentDateTime().toString(Qt::ISODate);

  QJsonArray classes_array;
  for (const auto& pc : classes_)
  {
    classes_array.append(pc.ToJson());
  }
  obj["classes"] = classes_array;

  // Plugin configuration
  obj["plugin"] = plugin_config_.ToJson();

  // Statistics
  QJsonObject stats;
  stats["total_images"] = total_images_;
  stats["labeled_images"] = labeled_images_;
  stats["total_polygons"] = total_polygons_;
  obj["statistics"] = stats;

  // Image Crop Configuration
  obj["crop_config"] = crop_config_.ToJson();

  // Import Path Configuration
  obj["import_path_config"] = import_path_config_.ToJson();

  // Image extensions (only when changed, so older project files keep their content)
  if (image_extensions_ != imageextensions::DefaultExtensions())
  {
    obj["image_extensions"] = QJsonArray::fromStringList(image_extensions_);
  }
  if (raw_data_config_ != RawDataConfig())
  {
    obj["raw_data"] = raw_data_config_.ToJson();
  }
  if (!display_palette_.isEmpty())
  {
    obj["display_palette"] = display_palette_;
  }

  // Dataset Export Options
  obj["export_options"] = ExportOptionsToJson(export_options_);

  // Train/Val/Test Splits
  obj["split_config"] = split_config_.ToJson();

  QJsonObject splits_obj;
  for (auto it = image_splits_.begin(); it != image_splits_.end(); ++it)
  {
    splits_obj[it.key()] = it.value();
  }
  obj["image_splits"] = splits_obj;

  // Model Versions
  QJsonArray models_array;
  for (const auto& mv : model_versions_)
  {
    models_array.append(mv.ToJson());
  }
  obj["model_versions"] = models_array;

  // Edge assist parameters (only when set, so older project files keep their content)
  if (!edge_assist_settings_.isEmpty()) obj["edge_assist"] = edge_assist_settings_;

  // Keys of the loaded file this version does not know, written back unchanged.
  for (auto it = unknown_section_keys_.begin(); it != unknown_section_keys_.end(); ++it)
  {
    QJsonObject section = obj[it.key()].toObject();
    AddUnknownKeys(&section, it.value());
    obj[it.key()] = section;
  }
  AddUnknownKeys(&obj, unknown_keys_);

  spdlog::info("ToJson: Serializing {} model versions", model_versions_.size());

  return obj;
}

void ProjectConfig::FromJson(const QJsonObject& json)
{
  // A numeric version (2 instead of "2.0") still counts for the major version check.
  const QJsonValue version = json["version"];
  version_ = version.isDouble() ? QString::number(version.toDouble()) : version.toString("1.0");
  project_name_ = json["name"].toString("Untitled Project");

  QString anno_type = json["annotation_type"].toString("polygon");
  annotation_type_ = (anno_type == "boundingbox") ? AnnotationType::BoundingBox : AnnotationType::Polygon;

  classes_.clear();
  QJsonArray classes_array = json["classes"].toArray();
  int max_id = -1;

  // Entries that are not objects (or values that are not strings) are skipped
  // with a warning: they would otherwise become empty classes, models or
  // split assignments with default values.
  for (const auto& class_val : classes_array)
  {
    if (!class_val.isObject())
    {
      spdlog::warn("Skipping malformed class entry in project file");
      continue;
    }
    ProjectClass pc = ProjectClass::FromJson(class_val.toObject());
    classes_.push_back(pc);
    if (pc.id > max_id)
    {
      max_id = pc.id;
    }
  }

  next_class_id_ = max_id + 1;

  // Every section is parsed even when absent, so a missing section resets to
  // its defaults instead of keeping values from a previously loaded project,
  // and a file without a section loads the same as one saved from it.
  plugin_config_ = PluginConfig::FromJson(json["plugin"].toObject());
  spdlog::info("Plugin loaded: {} (enabled={})", plugin_config_.name.toStdString(),
               plugin_config_.enabled ? "yes" : "no");

  // Load statistics
  QJsonObject stats = json["statistics"].toObject();
  total_images_ = stats["total_images"].toInt(0);
  labeled_images_ = stats["labeled_images"].toInt(0);
  total_polygons_ = stats["total_polygons"].toInt(0);

  crop_config_ = CropConfig::FromJson(json["crop_config"].toObject());
  import_path_config_ = ImportPathConfig::FromJson(json["import_path_config"].toObject());
  // Projects saved before the list existed (or with an empty or invalid one) use the defaults
  QStringList extensions;
  for (const QJsonValue& value : json["image_extensions"].toArray())
  {
    if (value.isString()) extensions.append(value.toString());
  }
  SetImageExtensions(extensions);
  SetRawDataConfig(RawDataConfig::FromJson(json["raw_data"].toObject()));
  SetDisplayPalette(json["display_palette"].toString());
  // Projects saved before the dataset export options existed use the defaults
  SetExportOptions(ExportOptionsFromJson(json["export_options"].toObject()));
  split_config_ = SplitConfig::FromJson(json["split_config"].toObject());

  // Load image splits
  image_splits_.clear();
  QJsonObject splits_obj = json["image_splits"].toObject();
  for (auto it = splits_obj.begin(); it != splits_obj.end(); ++it)
  {
    if (!it.value().isString())
    {
      spdlog::warn("Skipping malformed split entry for {}", it.key().toStdString());
      continue;
    }
    image_splits_[it.key()] = it.value().toString();
  }

  // Load model versions
  model_versions_.clear();
  QJsonArray models_array = json["model_versions"].toArray();
  for (const auto& model_val : models_array)
  {
    if (!model_val.isObject())
    {
      spdlog::warn("Skipping malformed model version entry in project file");
      continue;
    }
    model_versions_.append(ModelVersion::FromJson(model_val.toObject()));
  }
  
  // Edge assist parameters (absent in older projects)
  edge_assist_settings_ = json["edge_assist"].toObject();

  unknown_keys_ = UnknownKeys(json, kProjectKeys);
  unknown_section_keys_.clear();
  for (auto it = kSectionKeys.begin(); it != kSectionKeys.end(); ++it)
  {
    const QJsonObject unknown = UnknownKeys(json[it.key()].toObject(), it.value());
    if (!unknown.isEmpty())
      unknown_section_keys_.insert(it.key(), unknown);
  }

  spdlog::info("FromJson: Loaded {} model versions", model_versions_.size());
  spdlog::info("Loaded project: {} with {} classes", project_name_.toStdString(),
               classes_.size());
}

void ProjectConfig::SetExportOptions(const DatasetExportOptions& options)
{
  export_options_ = options;
  export_options_.precision = segcore::ClampNormalizedPrecision(options.precision);
}

// Train/Val/Test Split Management Implementation

QString ProjectConfig::GetImageSplit(const QString& filename) const
{
  return image_splits_.value(filename, "");
}

void ProjectConfig::SetImageSplit(const QString& filename, const QString& split)
{
  image_splits_[filename] = split;
}

bool ProjectConfig::RemoveImageSplit(const QString& filename)
{
  return image_splits_.remove(filename) > 0;
}

QString ProjectConfig::DeterministicSplitForImage(const QString& filename) const
{
  if (!split_config_.enabled)
  {
    return "";
  }

  // Use MD5 hash of filename + salt for deterministic assignment
  QString input = filename + split_config_.hash_salt;
  QByteArray hash = QCryptographicHash::hash(input.toUtf8(), QCryptographicHash::Md5);

  // Convert first 4 bytes to integer
  quint32 hash_value = 0;
  for (int i = 0; i < 4 && i < hash.size(); ++i)
  {
    hash_value = (hash_value << 8) | static_cast<quint8>(hash[i]);
  }

  // Map to 0.0-1.0 range
  double normalized = static_cast<double>(hash_value) / static_cast<double>(UINT32_MAX);

  // Assign based on cumulative ratios
  if (normalized < split_config_.target_train_ratio)
  {
    return "train";
  }
  else if (normalized < split_config_.target_train_ratio + split_config_.target_val_ratio)
  {
    return "val";
  }
  else
  {
    return "test";
  }
}

void ProjectConfig::UpdateImageSplits(const QStringList& all_images)
{
  if (!split_config_.enabled)
  {
    return;
  }

  // For existing images: keep their assignments (immutable!)
  // For new images: assign deterministically to maintain target ratios

  for (const QString& img : all_images)
  {
    if (!image_splits_.contains(img))
    {
      // New image - assign deterministically
      QString split = DeterministicSplitForImage(img);
      image_splits_[img] = split;
    }
    // Existing images keep their split assignment
  }

  spdlog::info("Updated splits: Train={} Val={} Test={}", GetTrainCount(), GetValCount(),
               GetTestCount());
}

void ProjectConfig::PruneImageSplits(const QString& images_dir)
{
  // A missing images/ (e.g. an unmounted drive) does not mean every image was deleted.
  if (!QFileInfo(images_dir).isDir())
  {
    spdlog::warn("Images directory {} not found; split assignments kept", images_dir.toStdString());
    return;
  }
  for (auto it = image_splits_.begin(); it != image_splits_.end();)
  {
    if (QFileInfo::exists(images_dir + "/" + it.key()))
    {
      ++it;
    }
    else
    {
      spdlog::info("Removed split assignment of missing image {}", it.key().toStdString());
      it = image_splits_.erase(it);
    }
  }
}

bool ProjectConfig::GenerateSplitFiles(const QString& project_dir,
                                       const QStringList& labeled_images, SplitCounts* counts,
                                       QString* error)
{
  // Create splits directory
  QString splits_dir = project_dir + "/splits";
  QDir dir;
  if (!dir.exists(splits_dir) && !dir.mkpath(splits_dir))
  {
    spdlog::error("Cannot create splits directory: {}", splits_dir.toStdString());
    if (error != nullptr) *error = QString("Cannot create splits directory %1").arg(splits_dir);
    return false;
  }

  // Separate images by split
  QStringList train_images, val_images, test_images;
  for (const QString& filename : labeled_images)
  {
    QString split = QStringLiteral("train");
    if (split_config_.enabled)
    {
      split = image_splits_.value(filename);
      if (split.isEmpty()) split = DeterministicSplitForImage(filename);
    }

    // Use absolute path for plugin compatibility; raw data files as their rendered PNG
    const QString image_path = project_dir + "/images/" + filename;
    QString reason;
    const QString full_path =
        rawdata::PluginImagePath(project_dir, image_path, raw_data_config_, &reason);
    if (full_path.isEmpty() ||
        (full_path != image_path && !rawdata::LinkRenderedLabels(project_dir, &reason)))
    {
      spdlog::error("Cannot prepare {} for training: {}", filename.toStdString(),
                    reason.toStdString());
      if (error != nullptr)
        *error = filename + ": " + reason;
      return false;
    }

    if (split == "train")
    {
      train_images.append(full_path);
    }
    else if (split == "val")
    {
      val_images.append(full_path);
    }
    else if (split == "test")
    {
      test_images.append(full_path);
    }
  }
  if (counts != nullptr)
  {
    counts->train = train_images.size();
    counts->val = val_images.size();
    counts->test = test_images.size();
  }

  // One absolute image path per line. Each file is replaced atomically; a failure
  // stops at the first file that could not be written and keeps its old content.
  const struct
  {
    const char* name;
    const QStringList& images;
  } split_files[] = {
      {"train.txt", train_images}, {"val.txt", val_images}, {"test.txt", test_images}};

  for (const auto& split_file : split_files)
  {
    QByteArray content;
    for (const QString& img : split_file.images)
    {
      content += (img + "\n").toUtf8();
    }

    QString reason;
    if (!atomicfile::WriteFile(splits_dir + "/" + split_file.name, content,
                               atomicfile::Mode::kText, &reason))
    {
      spdlog::error("Failed to write split file: {}", reason.toStdString());
      if (error != nullptr) *error = reason;
      return false;
    }
    spdlog::info("Generated {} with {} images", split_file.name, split_file.images.size());
  }
  return true;
}

int ProjectConfig::GetTrainCount() const
{
  int count = 0;
  for (const QString& split : image_splits_)
  {
    if (split == "train")
      count++;
  }
  return count;
}

int ProjectConfig::GetValCount() const
{
  int count = 0;
  for (const QString& split : image_splits_)
  {
    if (split == "val")
      count++;
  }
  return count;
}

int ProjectConfig::GetTestCount() const
{
  int count = 0;
  for (const QString& split : image_splits_)
  {
    if (split == "test")
      count++;
  }
  return count;
}

namespace
{

// `path` relative to `root` when it is `root` or below it (both absolute and
// clean); empty otherwise.
QString RelativeInside(const QString& path, const QString& root)
{
  if (path.compare(root, kPathCase) == 0)
  {
    return QStringLiteral(".");
  }
  const QString prefix = root.endsWith('/') ? root : root + '/';
  if (!path.startsWith(prefix, kPathCase))
  {
    return QString();
  }
  return path.mid(prefix.size());
}

// Like RelativeInside() for an absolute `path` and a project directory, also
// through symbolic links (a file dialog may return the canonical path of a
// project opened through a link).
QString RelativeInsideProject(const QString& absolute_path, const QString& project_dir)
{
  const QString root = QDir::cleanPath(QDir(project_dir).absolutePath());
  const QString relative = RelativeInside(QDir::cleanPath(absolute_path), root);
  if (!relative.isEmpty())
  {
    return relative;
  }
  const QString canonical_root = QFileInfo(root).canonicalFilePath();
  const QString canonical_path = QFileInfo(absolute_path).canonicalFilePath();
  if (canonical_root.isEmpty() || canonical_path.isEmpty())
  {
    return QString();
  }
  return RelativeInside(canonical_path, canonical_root);
}

}  // namespace

QString ProjectConfig::StoredPath(const QString& path, const QString& project_dir)
{
  if (path.isEmpty() || project_dir.isEmpty())
  {
    return path;
  }
  const QString absolute = plugincommand::ResolveProjectPath(QDir::fromNativeSeparators(path),
                                                             QDir(project_dir).absolutePath());
  const QString relative = RelativeInsideProject(absolute, project_dir);
  return relative.isEmpty() ? QDir::cleanPath(absolute) : relative;
}

bool ProjectConfig::IsOutsideProject(const QString& path, const QString& project_dir)
{
  if (path.isEmpty() || project_dir.isEmpty())
  {
    return false;
  }
  return QDir::isAbsolutePath(StoredPath(path, project_dir));
}

QString ProjectConfig::ShownPath(const QString& path, const QString& project_dir)
{
  const QString shown = QDir::toNativeSeparators(path);
  return IsOutsideProject(path, project_dir) ? shown + " (outside the project)" : shown;
}

// Model Version Management Implementation

QString ProjectConfig::ModelFilePath(const ModelVersion& model) const
{
  return plugincommand::ResolveProjectPath(model.path, project_directory_);
}

void ProjectConfig::StoreModelPathsRelative()
{
  for (ModelVersion& model : model_versions_)
  {
    const QString stored = StoredPath(model.path, project_directory_);
    if (stored != model.path)
    {
      spdlog::info("Model '{}': path {} stored as {}", model.name.toStdString(),
                   model.path.toStdString(), stored.toStdString());
      model.path = stored;
    }
  }
}

QString ProjectConfig::MissingFilesWarning() const
{
  QStringList missing;
  QSet<QString> listed;  // resolved paths, so a file shared by two entries is listed once
  const auto check = [&](const QString& what, const QString& path)
  {
    const QString resolved = plugincommand::ResolveProjectPath(path, project_directory_);
    if (path.isEmpty() || QFileInfo::exists(resolved) || listed.contains(resolved))
    {
      return;
    }
    listed.insert(resolved);
    missing << QString("%1: %2").arg(what, ShownPath(path, project_directory_));
  };
  for (const ModelVersion& model : model_versions_)
  {
    check(QString("Model '%1'").arg(model.name), model.path);
  }
  check(QStringLiteral("Plugin script"), plugin_config_.script_path);
  // The plugin's "model" setting only when it is a path: a bare name
  // ("yolov8n.pt") may be a model the plugin downloads by name.
  const QString model_setting = plugin_config_.settings.value(QStringLiteral("model")).trimmed();
  if (QDir::isAbsolutePath(model_setting) || model_setting.contains('/') ||
      model_setting.contains('\\'))
  {
    check(QStringLiteral("Plugin setting 'model'"), QDir::fromNativeSeparators(model_setting));
  }
  if (missing.isEmpty())
  {
    return QString();
  }
  return QString(
             "%1 file(s) this project refers to were not found (moved, deleted or not "
             "restored with the project):\n\n%2\n\nThe project is open; the features that "
             "use these files do not work until the files are back or the paths are changed "
             "in Project Settings.")
      .arg(missing.size())
      .arg(missing.join('\n'));
}

void ProjectConfig::AddModelVersion(const ModelVersion& model)
{
  model_versions_.append(model);
  model_versions_.last().path = StoredPath(model.path, project_directory_);
  spdlog::info("Added model version: {} (path={})", model.name.toStdString(),
               model_versions_.last().path.toStdString());
  spdlog::info("Total models in config: {}", model_versions_.size());
}

void ProjectConfig::RemoveModelVersion(int index)
{
  if (index >= 0 && index < model_versions_.size())
  {
    model_versions_.removeAt(index);
  }
}

void ProjectConfig::UpdateModelVersion(int index, const ModelVersion& model)
{
  if (index >= 0 && index < model_versions_.size())
  {
    model_versions_[index] = model;
    model_versions_[index].path = StoredPath(model.path, project_directory_);
  }
}

void ProjectConfig::ResetAllSplits()
{
  // Archive old models directory
  if (!project_directory_.isEmpty())
  {
    QString models_dir = project_directory_ + "/models";
    QDir dir(models_dir);
    if (dir.exists() && !dir.isEmpty())
    {
      QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss");
      QString archive_name = project_directory_ + "/models_old_" + timestamp;
      dir.rename(models_dir, archive_name);
      dir.mkpath(models_dir);  // Create new empty models directory
    }
  }

  // Generate new salt UUID
  split_config_.hash_salt = QUuid::createUuid().toString(QUuid::WithoutBraces);

  // Clear all assignments
  image_splits_.clear();

  // Model versions list will be kept but old models are archived
}

QStringList ProjectConfig::GetImageFiles() const
{
  // Return all images that have split assignments
  return image_splits_.keys();
}
