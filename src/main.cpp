#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QMessageBox>
#include <QtGlobal>

#include "logger.h"
#include "mainwindow.h"
#include "plugintrust.h"
#include "polyseg_version.h"

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

static void SpdlogQtMessageHandler(QtMsgType type, const QMessageLogContext&, const QString& msg)
{
  const std::string s = msg.toStdString();
  switch (type)
  {
    case QtWarningMsg:
      spdlog::warn("{}", s);
      break;
    case QtCriticalMsg:
      spdlog::error("{}", s);
      break;
    case QtFatalMsg:
      spdlog::critical("{}", s);
      break;
    default:
      spdlog::info("{}", s);
      break;
  }
}

int main(int argc, char* argv[])
{
  Logger::Init();
  qInstallMessageHandler(SpdlogQtMessageHandler);

#ifdef Q_OS_LINUX
  // Set Wayland decoration style if running on Wayland and not already set
  // This ensures window frames are displayed on Wayland compositors
  if (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") &&
      !qEnvironmentVariableIsSet("QT_WAYLAND_DECORATION"))
  {
    qputenv("QT_WAYLAND_DECORATION", "adwaita");
  }
#endif

#ifdef Q_OS_WIN
  // Plugins, venv and pip inherit this: Python reads and writes its standard
  // streams in UTF-8, as PolySeg does, instead of the ANSI code page, so paths
  // with non-ASCII characters survive.
  if (!qEnvironmentVariableIsSet("PYTHONUTF8"))
  {
    qputenv("PYTHONUTF8", "1");
  }
#endif

  QApplication a(argc, argv);
  QApplication::setApplicationName("PolySeg");
  QApplication::setApplicationVersion(POLYSEG_VERSION_DISPLAY);
  QApplication::setDesktopFileName("polyseg");
  QApplication::setWindowIcon(QIcon(":/icons/polyseg.png"));

  // --help and --version print and exit here, before the root check, so they
  // also work in CI containers. Other arguments are ignored, as before.
  QCommandLineParser parser;
  parser.setApplicationDescription("Secure offline polygon annotation tool");
  const QCommandLineOption help_option = parser.addHelpOption();
  const QCommandLineOption version_option = parser.addVersionOption();
  const bool arguments_parsed = parser.parse(QApplication::arguments());
  if (parser.isSet(version_option))
  {
    parser.showVersion();
  }
  if (parser.isSet(help_option))
  {
    parser.showHelp(0);
  }
  if (!arguments_parsed)
  {
    spdlog::warn("Ignoring command line arguments: {}", parser.errorText().toStdString());
  }
  spdlog::info("PolySeg {}", POLYSEG_VERSION_DISPLAY);

#ifdef Q_OS_UNIX
  // Plugins run with the rights of PolySeg; as root, a shared project could
  // take over the machine. POLYSEG_ALLOW_ROOT=1 is for CI containers only.
  if (plugintrust::RefuseRoot(geteuid(), qgetenv("POLYSEG_ALLOW_ROOT")))
  {
    spdlog::critical("Refusing to run as root (set POLYSEG_ALLOW_ROOT=1 to override)");
    QMessageBox::critical(nullptr, "PolySeg",
                          "PolySeg must not be run as root: AI plugins would run with full "
                          "system rights.\n\nStart PolySeg as a normal user.");
    return 1;
  }
#endif
  MainWindow w;
  w.show();
  return a.exec();
}
