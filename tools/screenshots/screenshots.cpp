// Renders the documentation screenshots (docs/screenshots/) from the cow thermogram.
//
//   PolySeg_screenshots <data dir> <output dir>
//
// <data dir> is the output of thermogram_from_image.py: the temperature
// matrix (cow.txt), example labels (cow.labels.txt) and classes.txt. The
// program creates a project in a temporary folder, imports the matrix with
// File > Import Data as Image, adds the labels and saves window grabs as PNG.
// Settings go to a temporary folder as well, so the user's PolySeg settings
// and palettes are neither read nor changed. Runs on the offscreen platform
// unless QT_QPA_PLATFORM is set. See tools/screenshots/README.md.

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <cstdio>
#include <functional>
#include <memory>

#include "edgeassistdialogs.h"
#include "mainwindow.h"
#include "metadataimportsettingsdialog.h"
#include "polygoncanvas.h"
#include "projectconfig.h"

namespace
{

constexpr int kWindowWidth = 1280;
constexpr int kWindowHeight = 800;
constexpr double kIsothermStep = 2.0;  // degrees C

// Class colours, in the order of classes.txt; chosen to stand out on the
// iron palette.
const QColor kClassColors[] = {QColor("#00C8FF"), QColor("#FFFFFF")};
// Image points (pixels of the 464x640 thermogram) used to pick polygons and
// the isotherm view.
const QPointF kCowPoint(300, 260);   // on the body
const QPointF kHoofPoint(170, 572);  // the left hoof
const QPointF kIsothermCentre(232, 470);
constexpr double kIsothermZoom = 2.0;

constexpr int kClassColorCount = sizeof(kClassColors) / sizeof(kClassColors[0]);

struct ImportChoice
{
  QString palette;  // combo text prefix, for example "Iron"; empty: None (greyscale)
  double range_min = 20.0;
  double range_max = 40.0;
  QString grab_path;  // the settings dialog is saved here when not empty
};

void Settle(int ms = 100)
{
  QApplication::processEvents();
  QTest::qWait(ms);
  QApplication::processEvents();
}

bool Save(const QPixmap& pixmap, const QString& path)
{
  const bool ok = pixmap.save(path, "PNG");
  std::printf("%s %s (%dx%d)\n", ok ? "wrote" : "FAILED", qPrintable(path), pixmap.width(),
              pixmap.height());
  return ok;
}

// `dialog` drawn centred over a grab of `window`, which is dimmed slightly,
// as a modal dialog looks in a running session.
QPixmap OverWindow(QWidget& window, QWidget& dialog)
{
  QPixmap result = window.grab();
  const QPixmap front = dialog.grab();
  QPainter painter(&result);
  painter.fillRect(result.rect(), QColor(0, 0, 0, 70));
  const QPoint top_left((result.width() - front.width()) / 2,
                        (result.height() - front.height()) / 2);
  painter.fillRect(QRect(top_left + QPoint(4, 6), front.size()), QColor(0, 0, 0, 60));
  painter.drawPixmap(top_left, front);
  painter.setPen(QColor(110, 110, 110));
  painter.drawRect(QRect(top_left, front.size()).adjusted(0, 0, -1, -1));
  return result;
}

// Runs `action`, answering the modal dialogs it opens with `handle` (called
// with the active modal widget until it returns true for it).
void WithDialogs(const std::function<void()>& action, const std::function<bool(QWidget*)>& handle)
{
  QTimer driver;
  driver.setInterval(50);
  QObject::connect(&driver, &QTimer::timeout,
                   [&handle]()
                   {
                     QWidget* modal = QApplication::activeModalWidget();
                     if (modal != nullptr)
                     {
                       handle(modal);
                     }
                   });
  driver.start();
  action();
  driver.stop();
}

// File > Import Data as Image for `file` with the choices in `choice`.
void ImportFile(MainWindow& window, const QString& file, const ImportChoice& choice)
{
  WithDialogs(
      [&]() { window.ImportDataFiles({file}); },
      [&](QWidget* modal)
      {
        if (auto* dialog = qobject_cast<MetadataImportSettingsDialog*>(modal))
        {
          auto* combo = dialog->findChild<QComboBox*>("palette_combo_");
          for (int i = 0; combo != nullptr && i < combo->count(); ++i)
          {
            const bool none = choice.palette.isEmpty() && combo->itemData(i).toInt() < 0;
            if (none ||
                (!choice.palette.isEmpty() && combo->itemText(i).startsWith(choice.palette)))
            {
              combo->setCurrentIndex(i);
            }
          }
          if (auto* automatic = dialog->findChild<QCheckBox*>("auto_range_checkbox_"))
          {
            automatic->setChecked(false);
          }
          dialog->findChild<QDoubleSpinBox*>("range_min_spinbox_")->setValue(choice.range_min);
          dialog->findChild<QDoubleSpinBox*>("range_max_spinbox_")->setValue(choice.range_max);
          // The offscreen platform does not apply the size hint itself.
          dialog->resize(dialog->sizeHint().expandedTo(dialog->size()));
          Settle(100);
          if (!choice.grab_path.isEmpty())
          {
            Save(OverWindow(window, *dialog), choice.grab_path);
          }
          dialog->findChild<QPushButton*>("import_button_")->click();
          return true;
        }
        if (auto* box = qobject_cast<QMessageBox*>(modal))
        {
          box->done(QMessageBox::Ok);
          return true;
        }
        return false;
      });
}

QAction* Action(MainWindow& window, const char* name)
{
  auto* action = window.findChild<QAction*>(name);
  if (action == nullptr)
  {
    std::fprintf(stderr, "action %s not found\n", name);
  }
  return action;
}

std::unique_ptr<MainWindow> OpenWindow(const QString& project_file)
{
  QSettings settings("PolySeg", "PolySeg");
  settings.setValue("lastProject", project_file);
  // Isotherms every 2 C (default 0.5 C): fewer lines along the edges.
  settings.setValue("EdgeAssist/isotherm_step", kIsothermStep);
  settings.sync();
  auto window = std::make_unique<MainWindow>();
  window->resize(kWindowWidth, kWindowHeight);
  window->show();
  if (!QTest::qWaitForWindowExposed(window.get()))
  {
    std::fputs("the main window was not exposed\n", stderr);
  }
  Settle(200);
  return window;
}

int ShowImage(MainWindow& window, const QString& stem)
{
  for (int i = 0; i < window.ImageList().size(); ++i)
  {
    if (QFileInfo(window.ImageList()[i]).completeBaseName().contains(stem))
    {
      window.NavigateToImage(i);
      Settle(200);
      return i;
    }
  }
  std::fprintf(stderr, "image %s not in the project\n", qPrintable(stem));
  return -1;
}

}  // namespace

int main(int argc, char** argv)
{
  if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
  {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QTemporaryDir home;
  if (!home.isValid())
  {
    std::fputs("no temporary folder\n", stderr);
    return 1;
  }
  // Settings and the user's palette folder live in the temporary folder.
  qputenv("XDG_CONFIG_HOME", (home.path() + "/config").toUtf8());
  qputenv("XDG_DATA_HOME", (home.path() + "/data").toUtf8());
  qputenv("XDG_CACHE_HOME", (home.path() + "/cache").toUtf8());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, home.path() + "/config");
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, home.path() + "/config");

  QApplication app(argc, argv);
  QApplication::setApplicationName("PolySeg");
  QFont font("DejaVu Sans");
  font.setPointSize(10);
  QApplication::setFont(font);
  if (argc != 3)
  {
    std::fputs("usage: PolySeg_screenshots <data dir> <output dir>\n", stderr);
    return 2;
  }
  const QDir data(QString::fromLocal8Bit(argv[1]));
  const QString out = QDir(QString::fromLocal8Bit(argv[2])).absolutePath();
  QDir().mkpath(out);

  // Project with the classes of the generated labels.
  const QString project_dir = home.path() + "/ThermalDemo";
  QDir().mkpath(project_dir + "/images");
  QDir().mkpath(project_dir + "/labels");
  QDir().mkpath(project_dir + "/models");
  ProjectConfig config;
  config.SetProjectName("ThermalDemo");
  QFile classes(data.filePath("classes.txt"));
  if (!classes.open(QIODevice::ReadOnly | QIODevice::Text))
  {
    std::fprintf(stderr, "cannot read %s\n", qPrintable(classes.fileName()));
    return 1;
  }
  int class_index = 0;
  for (const QByteArray& line : classes.readAll().split('\n'))
  {
    if (!line.trimmed().isEmpty())
    {
      config.AddClass(QString::fromUtf8(line.trimmed()),
                      kClassColors[class_index++ % kClassColorCount]);
    }
  }
  const QString project_file = project_dir + "/ThermalDemo.polyseg";
  if (!config.SaveToFile(project_file))
  {
    std::fputs("cannot write the project file\n", stderr);
    return 1;
  }

  // Import the thermogram with the import dialog captured, then add the labels
  // under the name the import gave the image.
  {
    auto window = OpenWindow(project_file);
    ImportFile(*window, data.filePath("cow.txt"), {"Iron", 14.0, 38.0, out + "/import-dialog.png"});
  }
  const QString label = project_dir + "/labels/metadata_cow_464x640.txt";
  QFile::remove(label);
  if (!QFile::copy(data.filePath("cow.labels.txt"), label))
  {
    std::fputs("cannot copy the labels\n", stderr);
    return 1;
  }

  auto window = OpenWindow(project_file);
  auto* canvas = window->findChild<PolygonCanvas*>();
  if (canvas == nullptr)
  {
    std::fputs("the canvas was not found\n", stderr);
    return 1;
  }
  bool ok = true;

  // 1. Main window: the cow, iron palette, the cow outline selected.
  if (ShowImage(*window, "cow") < 0)
  {
    return 1;
  }
  canvas->FitToWindow();
  window->SelectClassByNumber(2);
  canvas->SelectPolygon(kCowPoint);
  // Without the transient "Zoom" message the status bar shows the polygons
  // per class and the current class.
  window->statusBar()->clearMessage();
  Settle(200);
  ok = Save(window->grab(), out + "/main-window.png") && ok;

  // 2. Temperature statistics of the cow and the hooves.
  WithDialogs(
      [&]()
      {
        if (QAction* stats = Action(*window, "actionTemperatureStatistics"))
        {
          stats->trigger();
        }
      },
      [&](QWidget* modal)
      {
        if (auto* dialog = qobject_cast<TemperatureStatsDialog*>(modal))
        {
          dialog->resize(dialog->sizeHint().expandedTo(dialog->size()));
          Settle(100);
          ok = Save(OverWindow(*window, *dialog), out + "/temperature-statistics.png") && ok;
          dialog->reject();
          return true;
        }
        if (auto* box = qobject_cast<QMessageBox*>(modal))
        {
          std::fprintf(stderr, "unexpected message: %s\n", qPrintable(box->text()));
          ok = false;
          box->done(QMessageBox::Ok);
          return true;
        }
        return false;
      });

  // 3. Selection Assistant: isotherms, zoomed to the legs and hooves, a hoof selected.
  canvas->SetZoom(kIsothermZoom);
  canvas->SelectPolygon(kHoofPoint);
  if (QAction* isotherms = Action(*window, "actionShowIsotherms"))
  {
    isotherms->setChecked(true);
  }
  Settle(200);
  if (auto* scroll = window->findChild<QScrollArea*>("scrollArea"))
  {
    const QPointF centre = canvas->GetViewTransform().ImageToView(kIsothermCentre);
    scroll->ensureVisible(qRound(centre.x()), qRound(centre.y()), scroll->viewport()->width() / 2,
                          scroll->viewport()->height() / 2);
  }
  Settle(300);
  ok = Save(window->grab(), out + "/isotherms.png") && ok;

  window.reset();
  return ok ? 0 : 1;
}
