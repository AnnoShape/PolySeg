#ifndef CLASSGUIDELINES_H
#define CLASSGUIDELINES_H

#include <QString>
#include <QStringList>

// Annotation guidelines: per class a description and a few example images.
//
// Example images live inside the project directory, in
// `guidelines/class_<id>/`, so that copying the project folder copies them
// too. The project file stores their paths relative to the project directory.
// Every path read from the project file is validated before it is used: it
// must be relative and must stay inside the project directory, also after
// resolving symlinks.
//
// QtCore only, so it can be tested without widgets.
namespace classguidelines
{

// Maximum number of example images per class.
inline constexpr int kMaxExampleImages = 5;

// Largest example image that is copied into the project (bytes).
inline constexpr qint64 kMaxExampleImageBytes = 50LL * 1024 * 1024;

// Width of the example images in guideline tooltips (pixels).
inline constexpr int kTooltipImageWidth = 160;

// Top-level folder of the guideline images inside the project directory.
inline constexpr char kGuidelinesFolder[] = "guidelines";

// Folder of one class's example images, relative to the project directory.
QString ClassFolder(int class_id);

// True when the file name has one of the supported image extensions.
bool HasImageExtension(const QString& file_name);

// True when `relative_path` is a non-empty relative path that stays inside
// `project_dir`: no absolute paths, no `..` escaping the project, no
// backslash and no ':' anywhere (drive letters; files with such names are
// copied on import instead of referenced), and no symlink (in any existing
// component) that resolves outside the project or cannot be resolved
// (dangling, loops, no permission).
bool IsInsideProject(const QString& project_dir, const QString& relative_path);

// Absolute path of an example image for display, or an empty string when the
// path is not inside the project or the file does not exist.
QString ResolveExampleImage(const QString& project_dir, const QString& relative_path);

// ResolveExampleImage for each entry; unsafe or missing entries are left out.
QStringList ResolveExampleImages(const QString& project_dir, const QStringList& relative_paths);

// Copy of `config` (a ProjectConfig) with the example image references of all
// classes removed and the descriptions kept. Used for a new project based on
// the current one: its image files are not copied. A template so that this
// library stays QtCore-only.
template <typename Config>
Config WithoutExampleImages(Config config)
{
  for (const auto& project_class : config.GetClasses())
  {
    if (auto* pc = config.GetClass(project_class.id))
      pc->example_images.clear();
  }
  return config;
}

// Makes `source_path` an example image of class `class_id`.
//
// A file that is already inside the project is referenced in place. Any other
// file is copied (atomically) into ClassFolder(class_id), unless a
// byte-identical file is already there (that one is reused). A name that is
// taken gets a `_2`, `_3`, ... suffix; unsafe characters in the name are
// replaced, long names are shortened and Windows device names are prefixed
// with '_'. On success `relative_path` receives the path to store in the
// project file. Returns false, with a reason in `error`, when the source is
// not a readable image file, is too large, or the target folder cannot be
// created inside the project (for example because it is a symlink pointing
// outside).
bool ImportExampleImage(const QString& project_dir, int class_id, const QString& source_path,
                        QString* relative_path, QString* error = nullptr);

// Rich text for a tooltip or the guideline window: class name, description
// (escaped, line breaks kept) and the given images scaled to `image_width`.
// `image_paths` are absolute paths (see ResolveExampleImage).
QString BuildGuidelineHtml(const QString& class_name, const QString& description,
                           const QStringList& image_paths, int image_width);

}  // namespace classguidelines

#endif  // CLASSGUIDELINES_H
