#include "builtinplugins.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

#include "atomicfile.h"
#include "plugincommand.h"

// PolySeg_lib is a static library: its resources are linked only when registered explicitly.
static void InitBuiltinPluginResources()
{
  static const bool initialized = []()
  {
    Q_INIT_RESOURCE(resources);
    return true;
  }();
  (void)initialized;
}

namespace builtinplugins
{

namespace
{

// Setting of the Detectron2 --num-classes value, and its value for the model zoo classes.
const char kNumClassesKey[] = "num_classes";
const char kZooNumClasses[] = "auto";

// Folder of the plugin files inside the project (docs/example-plugins.md).
const char kProjectPluginDir[] = "plugin";

// Detectron2 is built from source against the installed torch (--no-build-isolation),
// so torch must be there before pip reads the requirements.
const QList<Spec>& Specs()
{
  static const QList<Spec> specs = {
      {"smp",
       "Segmentation Models PyTorch",
       "smp_plugin.py",
       "smp.txt",
       {},
       {},
       {"torch", "segmentation_models_pytorch", "cv2", "albumentations", "yaml"}},
      {"detectron2",
       "Detectron2",
       "detectron2_plugin.py",
       "detectron2.txt",
       {"torch>=1.13.0", "torchvision>=0.14.0"},
       {"--no-build-isolation"},
       {"torch", "detectron2", "cv2"}},
  };
  return specs;
}

// The argument templates of docs/example-plugins.md; tests/plugins/example_plugin_args.json
// lists the options the scripts accept.
const char kSmpDetectArgs[] =
    "detect --image {image} --architecture {architecture} --encoder {encoder} --weights {model} "
    "--conf {confidence} --classes {classes} --img-size {img_size}";
const char kSmpTrainArgs[] =
    "train --dataset {data_yaml} --output {train_output} --architecture {architecture} "
    "--encoder {encoder} --epochs {epochs} --batch-size {batch_size} --lr {lr} "
    "--img-size {img_size} --classes {classes} --num-workers {num_workers}";
const char kSmpServeArgs[] =
    "serve --architecture {architecture} --encoder {encoder} --weights {model} "
    "--conf {confidence} --classes {classes} --img-size {img_size}";

// {num_classes} is "auto" for model zoo weights (the zoo classes) and the project class
// count for weights trained on the project; registering a model updates it.
const char kDetectron2DetectArgs[] =
    "detect --image {image} --config {config} --model {model} --conf {confidence} "
    "--num-classes {num_classes}";
const char kDetectron2TrainArgs[] =
    "train --data {data_yaml} --output {train_output} --config {config} --max-iter {max_iter} "
    "--batch-size {batch_size} --lr {lr} --num-workers {num_workers}";
const char kDetectron2ServeArgs[] =
    "serve --config {config} --model {model} --conf {confidence} --num-classes {num_classes}";

QString ResourcePath(const QString& relative_path)
{
  return QStringLiteral(":/plugins/") + relative_path;
}

// A path inside the project relative to it, so the project can be moved.
QString ProjectRelative(const QString& path, const QString& project_dir)
{
  if (path.isEmpty() || project_dir.isEmpty() || QDir::isRelativePath(path))
  {
    return path;
  }
  const QString relative = QDir(project_dir).relativeFilePath(path);
  return relative.startsWith(QStringLiteral("..")) ? path : relative;
}

void ConfigureSmp(const Selection& selection, const QString& model, PluginConfig* config)
{
  config->detect_args = kSmpDetectArgs;
  config->train_args = kSmpTrainArgs;
  config->serve_args = kSmpServeArgs;

  QMap<QString, QString>& settings = config->settings;
  settings["architecture"] = selection.architecture.isEmpty() ? "Unet" : selection.architecture;
  settings["encoder"] = selection.backbone.isEmpty() ? "resnet34" : selection.backbone;
  settings["model"] = model.isEmpty() ? "models/smp/best.pt" : model;
  settings["train_output"] = "models/smp/best.pt";
  settings["epochs"] = "50";
  settings["batch_size"] = "4";
  settings["lr"] = "0.0001";
  settings["img_size"] = QString::number(selection.image_size);
  settings["num_workers"] = "2";
}

void ConfigureDetectron2(const Selection& selection, const QString& model, PluginConfig* config)
{
  // Model zoo weights (downloaded, or the zoo checkpoint of the config when `model` is
  // empty) have the zoo classes; weights trained on the project have its classes.
  const bool zoo_weights = config->model_source == "downloaded";
  config->detect_args = kDetectron2DetectArgs;
  config->train_args = kDetectron2TrainArgs;
  config->serve_args = kDetectron2ServeArgs;

  QString zoo_config = Detectron2ConfigFile(selection.architecture, selection.backbone);
  if (zoo_config.isEmpty())
  {
    zoo_config = Detectron2ConfigFile("mask_rcnn", "R_50_FPN");
  }

  QMap<QString, QString>& settings = config->settings;
  settings["config"] = zoo_config;
  settings[kNumClassesKey] = zoo_weights ? QString(kZooNumClasses) : settings.value("classes");
  settings["model"] = model.isEmpty() && !zoo_weights ? "models/detectron2/model_final.pth" : model;
  settings["train_output"] = "models/detectron2";
  settings["max_iter"] = "1000";
  settings["batch_size"] = "2";
  settings["lr"] = "0.00025";
  settings["num_workers"] = "2";
}

// Writes `data` to `path` unless it already holds it; other content is kept as "<path>.bak",
// which is appended to `backups`.
bool WriteIfChanged(const QString& path, const QByteArray& data, QStringList* backups,
                    QString* error)
{
  QFile existing(path);
  if (existing.exists())
  {
    if (existing.open(QIODevice::ReadOnly) && existing.readAll() == data)
    {
      return true;
    }
    existing.close();
    const QString backup = path + QStringLiteral(".bak");
    QFile::remove(backup);
    if (!QFile::copy(path, backup))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("Could not keep the previous %1 as %2")
                     .arg(QDir::toNativeSeparators(path), QDir::toNativeSeparators(backup));
      }
      return false;
    }
    if (backups != nullptr)
    {
      backups->append(backup);
    }
  }
  return atomicfile::WriteFile(path, data, atomicfile::Mode::kBinary, error);
}

bool CopyResource(const QString& resource, const QString& destination, QStringList* backups,
                  QString* error)
{
  QFile source(resource);
  if (!source.open(QIODevice::ReadOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("The bundled file %1 is missing").arg(resource);
    }
    return false;
  }
  if (!QDir().mkpath(QFileInfo(destination).absolutePath()))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("Could not create the folder %1")
                   .arg(QDir::toNativeSeparators(QFileInfo(destination).absolutePath()));
    }
    return false;
  }
  return WriteIfChanged(destination, source.readAll(), backups, error);
}

}  // namespace

ModelDownloadInfo PretrainedDownload(const QString& model_id)
{
  // Detectron2 model zoo files; the checksums were computed from these files, whose MD5 starts
  // with the suffix of their names (the model zoo's own check).
  static const QList<ModelDownloadInfo> downloads = {
      {"coco_mask_rcnn_R_50_FPN", "Mask R-CNN R50-FPN 3x (COCO)",
       "https://dl.fbaipublicfiles.com/detectron2/COCO-InstanceSegmentation/"
       "mask_rcnn_R_50_FPN_3x/137849600/model_final_f10217.pkl",
       177841981, "9a737e290372f1f70994ebcbd89d8004dbb3ae30a605fd915a190fa4a782dd66", "detectron2"},
      {"coco_mask_rcnn_R_101_FPN", "Mask R-CNN R101-FPN 3x (COCO)",
       "https://dl.fbaipublicfiles.com/detectron2/COCO-InstanceSegmentation/"
       "mask_rcnn_R_101_FPN_3x/138205316/model_final_a3ec72.pkl",
       254055290, "7b0dfdb34b35f7f7d8f31bb2cd99f9cbb7068b106d89be460b92c149bd037226", "detectron2"},
  };
  for (const ModelDownloadInfo& info : downloads)
  {
    if (info.id == model_id)
    {
      return info;
    }
  }
  ModelDownloadInfo none;
  none.id = model_id;
  return none;
}

const Spec* Find(const QString& plugin_id)
{
  for (const Spec& spec : Specs())
  {
    if (spec.id == plugin_id)
    {
      return &spec;
    }
  }
  return nullptr;
}

QString ProjectScriptPath(const Spec& spec)
{
  return QString("%1/%2").arg(kProjectPluginDir, spec.script_file);
}

QString ProjectRequirementsPath(const Spec& spec)
{
  return QString("%1/requirements/%2").arg(kProjectPluginDir, spec.requirements_file);
}

QString Detectron2ConfigFile(const QString& architecture, const QString& backbone)
{
  if (architecture == "mask_rcnn" &&
      (backbone == "R_50_FPN" || backbone == "R_101_FPN" || backbone == "X_101_32x8d_FPN"))
  {
    return QString("COCO-InstanceSegmentation/mask_rcnn_%1_3x.yaml").arg(backbone);
  }
  if (architecture == "cascade_mask_rcnn" && backbone == "R_50_FPN")
  {
    return QStringLiteral("Misc/cascade_mask_rcnn_R_50_FPN_3x.yaml");
  }
  return {};
}

void Configure(const Spec& spec, const Selection& selection, const QString& project_dir,
               PluginConfig* config)
{
  config->name = spec.name;
  config->command = plugincommand::PythonCommands().first();
  config->script_path = ProjectScriptPath(spec);
  config->settings["confidence"] = QString::number(selection.confidence, 'f', 2);
  config->settings["classes"] = QString::number(std::max(selection.class_count, 1));

  const QString model = ProjectRelative(selection.model_path, project_dir);
  if (spec.id == "smp")
  {
    ConfigureSmp(selection, model, config);
  }
  else
  {
    ConfigureDetectron2(selection, model, config);
  }
}

bool InstallFiles(const Spec& spec, const QString& project_dir, QString* error,
                  QStringList* backups)
{
  InitBuiltinPluginResources();
  const QDir project(project_dir);
  return CopyResource(ResourcePath(spec.script_file), project.filePath(ProjectScriptPath(spec)),
                      backups, error) &&
         CopyResource(ResourcePath("requirements/" + spec.requirements_file),
                      project.filePath(ProjectRequirementsPath(spec)), backups, error);
}

int ClassCount(const QVector<ProjectClass>& classes)
{
  int count = 1;
  for (const ProjectClass& project_class : classes)
  {
    count = std::max(count, project_class.id + 1);
  }
  return count;
}

void UseTrainedModel(const QString& model_path, int class_count, PluginConfig* config)
{
  config->settings["model"] = model_path;
  // Trained weights have the project classes, not those of the weights they started from.
  if (config->settings.contains(kNumClassesKey))
  {
    config->settings[kNumClassesKey] = QString::number(std::max(class_count, 1));
  }
}

}  // namespace builtinplugins
