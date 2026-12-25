#ifndef NAVIGATIONKEYS_H
#define NAVIGATIONKEYS_H

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QWidget>

// Who handles an image-navigation key (arrows, Home/End, Ctrl+L) pressed in a widget.
enum class NavigationKeyRoute
{
  kIgnore,    // not inside the main window, or a popup is open: Qt's normal handling
  kWidget,    // the widget uses the key itself (text, values, lists): no image change
  kNavigate,  // the main window switches images
};

inline NavigationKeyRoute RouteNavigationKey(QObject* target, const QWidget* main_window)
{
  auto* widget = qobject_cast<QWidget*>(target);
  if (widget == nullptr || widget->window() != main_window) return NavigationKeyRoute::kIgnore;
  if (QApplication::activePopupWidget() != nullptr) return NavigationKeyRoute::kIgnore;
  const bool uses_keys = qobject_cast<QMenuBar*>(widget) != nullptr ||
                         qobject_cast<QLineEdit*>(widget) != nullptr ||
                         qobject_cast<QAbstractSpinBox*>(widget) != nullptr ||
                         qobject_cast<QTextEdit*>(widget) != nullptr ||
                         qobject_cast<QPlainTextEdit*>(widget) != nullptr ||
                         qobject_cast<QComboBox*>(widget) != nullptr ||
                         qobject_cast<QAbstractItemView*>(widget) != nullptr;
  return uses_keys ? NavigationKeyRoute::kWidget : NavigationKeyRoute::kNavigate;
}

#endif  // NAVIGATIONKEYS_H
