// gtest entry point for tests that need a QGuiApplication (QPainter, QImage I/O) and must not
// touch the user's QSettings.

#include <gtest/gtest.h>

#include <QGuiApplication>
#include <QStandardPaths>

int main(int argc, char** argv)
{
  QStandardPaths::setTestModeEnabled(true);
  QGuiApplication app(argc, argv);
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
