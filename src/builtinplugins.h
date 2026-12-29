#ifndef BUILTINPLUGINS_H
#define BUILTINPLUGINS_H

#include <QString>
#include <QStringList>
#include <QVector>

#include "modeldownloadmanager.h"
#include "projectconfig.h"

// The example plugins the wizard sets up (SMP, Detectron2): the arguments and settings
// documented in README "Available Plugins", and the files copied into the project.
//
// The scripts and their requirements are compiled into the application as Qt resources
// (resources/resources.qrc refers to examples/plugins/), because an installed application has
// no source tree. The wizard copies them to <project>/plugin/, so the project runs without
// the PolySeg sources and keeps the script it was configured with.
namespace builtinplugins
{

struct Spec
{
  QString id;                 // PluginConfig::plugin_id ("smp", "detectron2")
  QString name;               // PluginConfig::name
  QString script_file;        // File name of the script, e.g. "smp_plugin.py"
  QString requirements_file;  // File name of the pip requirements, e.g. "smp.txt"
  // Installed before the requirements: packages the build of a requirement imports.
  QStringList pip_preinstall;
  QStringList pip_args;        // Extra arguments of `pip install -r`
  QStringList verify_modules;  // Imported to check the environment
};

// What the wizard pages selected.
struct Selection
{
  QString architecture;  // SMP decoder ("Unet") or Detectron2 "mask_rcnn"/"cascade_mask_rcnn"
  QString backbone;      // SMP encoder ("resnet34") or Detectron2 backbone ("R_50_FPN")
  QString model_path;    // Weights file chosen or downloaded; may be empty
  double confidence = 0.5;
  int image_size = 512;  // SMP input size, a multiple of 32
  int class_count = 1;   // Highest project class id + 1
};

// The built-in plugin with this id, or nullptr (custom plugins).
const Spec* Find(const QString& plugin_id);

// Script and requirements paths relative to the project directory.
QString ProjectScriptPath(const Spec& spec);
QString ProjectRequirementsPath(const Spec& spec);

// The Detectron2 model zoo config of an architecture and backbone, e.g.
// "COCO-InstanceSegmentation/mask_rcnn_R_50_FPN_3x.yaml"; empty when the zoo has none.
QString Detectron2ConfigFile(const QString& architecture, const QString& backbone);

// The pretrained weights the wizard downloads for a model id of the pretrained model page
// (e.g. "coco_mask_rcnn_R_50_FPN"), with their SHA-256; an empty download_url when there is
// none (the plugin then loads the model zoo weights of its config itself).
ModelDownloadInfo PretrainedDownload(const QString& model_id);

// Fills name, command, script path, detect/train/serve args and the settings their
// placeholders use, from `selection` and config->model_source. Settings already in
// `config` are kept unless the plugin sets them.
// `project_dir` makes a model path inside the project relative to it.
void Configure(const Spec& spec, const Selection& selection, const QString& project_dir,
               PluginConfig* config);

// Copies the script and requirements to ProjectScriptPath/ProjectRequirementsPath. A file
// that differs from the bundled one (e.g. edited by the user) is kept as "<file>.bak"; the
// paths of those copies are appended to `backups`.
bool InstallFiles(const Spec& spec, const QString& project_dir, QString* error,
                  QStringList* backups = nullptr);

// The class count of a model trained on the project: highest class id + 1, at least 1.
int ClassCount(const QVector<ProjectClass>& classes);

// Points detection at a model trained on the project (model registration). Detectron2 loads
// it with the project class count instead of the class count of the zoo weights.
void UseTrainedModel(const QString& model_path, int class_count, PluginConfig* config);

}  // namespace builtinplugins

#endif  // BUILTINPLUGINS_H
