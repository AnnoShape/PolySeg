#ifndef SHORTCUTHELP_H
#define SHORTCUTHELP_H

#include <QList>
#include <QSet>
#include <QString>

class QAction;
class QMenuBar;

// Help > Keyboard Shortcuts page. The action rows are read from the menus with the shortcuts
// currently set on the actions, so keys changed in Help > Customize Shortcuts and actions added
// to a menu appear without editing a table.
namespace shortcuthelp
{

struct Row
{
  QString keys;  // empty: shown as "(unassigned)"
  QString description;
};

struct Section
{
  QString title;
  QList<Row> rows;
};

// Menu or action text without mnemonic markers and a trailing ellipsis.
QString CleanText(const QString& text);

// One section per menu and submenu of `bar`, in menu order, with every visible action that has
// a shortcut or is in `customizable` (the actions of the shortcut map, listed even when
// unassigned). An action in several menus is listed once.
QList<Section> MenuSections(const QMenuBar* bar, const QSet<const QAction*>& customizable);

// Keys and mouse gestures that no QAction carries (canvas and MainWindow::keyPressEvent).
QList<Section> FixedSections();

// HTML page of all sections; keys and descriptions are escaped.
QString BuildHtml(const QList<Section>& sections);

}  // namespace shortcuthelp

#endif  // SHORTCUTHELP_H
