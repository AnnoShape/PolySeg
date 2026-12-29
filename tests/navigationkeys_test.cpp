#include "navigationkeys.h"

#include <gtest/gtest.h>

#include <QComboBox>
#include <QDockWidget>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QWidget>

TEST(NavigationKeysTest, TextAndListWidgetsKeepTheirKeys)
{
  QWidget window;
  auto* line = new QLineEdit(&window);
  auto* combo = new QComboBox(&window);
  auto* list = new QListWidget(&window);
  auto* label = new QLabel(&window);

  EXPECT_EQ(RouteNavigationKey(line, &window), NavigationKeyRoute::kWidget);
  EXPECT_EQ(RouteNavigationKey(combo, &window), NavigationKeyRoute::kWidget);
  EXPECT_EQ(RouteNavigationKey(list, &window), NavigationKeyRoute::kWidget);
  // Other widgets (canvas, labels, buttons) navigate
  EXPECT_EQ(RouteNavigationKey(label, &window), NavigationKeyRoute::kNavigate);
}

TEST(NavigationKeysTest, WidgetsOutsideTheWindowAreIgnored)
{
  QWidget window;
  QWidget other;
  auto* label = new QLabel(&other);
  EXPECT_EQ(RouteNavigationKey(label, &window), NavigationKeyRoute::kIgnore);
  EXPECT_EQ(RouteNavigationKey(nullptr, &window), NavigationKeyRoute::kIgnore);
}

TEST(NavigationKeysTest, FloatingDockBelongsToItsMainWindow)
{
  QMainWindow window;
  auto* dock = new QDockWidget(&window);
  window.addDockWidget(Qt::LeftDockWidgetArea, dock);
  auto* content = new QWidget();
  auto* list = new QListWidget(content);
  auto* label = new QLabel(content);
  dock->setWidget(content);

  dock->setFloating(true);
  ASSERT_TRUE(dock->isWindow());
  EXPECT_EQ(RouteNavigationKey(list, &window), NavigationKeyRoute::kWidget);
  EXPECT_EQ(RouteNavigationKey(label, &window), NavigationKeyRoute::kNavigate);

  QMainWindow other;
  EXPECT_EQ(RouteNavigationKey(list, &other), NavigationKeyRoute::kIgnore);
}
