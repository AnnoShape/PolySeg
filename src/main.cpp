#include <QApplication>
#include <QMessageBox>
#include <QtGlobal>

#include "logger.h"
#include "mainwindow.h"
#include "plugintrust.h"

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

  QApplication a(argc, argv);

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
