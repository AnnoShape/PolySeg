#include "shortcuthelp.h"

#include <QAction>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>

namespace shortcuthelp
{
namespace
{

void AddMenu(const QMenu* menu, const QString& title, const QSet<const QAction*>& customizable,
             QSet<const QAction*>& listed, QList<Section>& sections)
{
  Section section{title, {}};
  QList<const QMenu*> submenus;
  for (const QAction* action : menu->actions())
  {
    if (action->isSeparator() || !action->isVisible())
      continue;
    if (action->menu() != nullptr)
    {
      submenus.append(action->menu());
      continue;
    }
    const bool has_key = !action->shortcut().isEmpty();
    if ((!has_key && !customizable.contains(action)) || listed.contains(action))
      continue;
    listed.insert(action);
    section.rows.append(
        {action->shortcut().toString(QKeySequence::NativeText), CleanText(action->text())});
  }
  if (!section.rows.isEmpty())
    sections.append(section);
  for (const QMenu* submenu : submenus)
  {
    AddMenu(submenu, title + " > " + CleanText(submenu->title()), customizable, listed, sections);
  }
}

}  // namespace

QString CleanText(const QString& text)
{
  QString result;
  for (int i = 0; i < text.size(); ++i)
  {
    // "&&" is a literal ampersand, a single "&" marks the mnemonic of the next character.
    if (text[i] == '&' && i + 1 < text.size())
    {
      ++i;
    }
    result += text[i];
  }
  result = result.trimmed();
  if (result.endsWith("..."))
    result.chop(3);
  if (result.endsWith(QChar(0x2026)))
    result.chop(1);
  return result.trimmed();
}

QList<Section> MenuSections(const QMenuBar* bar, const QSet<const QAction*>& customizable)
{
  QList<Section> sections;
  QSet<const QAction*> listed;
  for (const QAction* action : bar->actions())
  {
    if (action->menu() != nullptr && action->isVisible())
    {
      AddMenu(action->menu(), CleanText(action->menu()->title()), customizable, listed, sections);
    }
  }
  return sections;
}

QList<Section> FixedSections()
{
  return {
      {"Drawing (canvas)",
       {{"Click", "Add a vertex to the polygon being drawn"},
        {"Enter / Right Click", "Finish the polygon"},
        {"Esc", "Cancel drawing / deselect"},
        {"Drag a vertex", "Move the vertex"},
        {"Alt+Click", "Follow the outline of a neighbour to here (Alt+Shift: the longer way)"},
        {"Alt+Drag", "Move the whole polygon"},
        {"Ctrl+Click", "Insert or delete a vertex"},
        {"Ctrl+Shift+Click", "Move the nearest vertex here (drawn or selected polygon)"},
        {"Shift+Click / Shift+Drag", "Snap this vertex to the thermal edge (inverts the toggle)"}}},
      {"View (canvas)", {{"Ctrl+Wheel", "Zoom to cursor"}, {"Space+Drag / Middle Drag", "Pan"}}},
      {"Classes",
       {{"1-9", "Select class (first 9 classes)"},
        {"Ctrl+1-9", "Set class of selected polygon (and select that class)"}}},
  };
}

QString BuildHtml(const QList<Section>& sections)
{
  QString html =
      "<html><body><h2>Keyboard Shortcuts</h2>"
      "<p>Menu shortcuts can be changed in Help &gt; Customize Shortcuts.</p>";
  for (const Section& section : sections)
  {
    html += "<h3>" + section.title.toHtmlEscaped() + "</h3>";
    html += "<table width='100%' cellpadding='4'>";
    for (const Row& row : section.rows)
    {
      const QString keys = row.keys.isEmpty() ? QString("(unassigned)") : row.keys;
      html += "<tr><td width='30%'><b>" + keys.toHtmlEscaped() + "</b></td><td>" +
              row.description.toHtmlEscaped() + "</td></tr>";
    }
    html += "</table>";
  }
  html += "</body></html>";
  return html;
}

}  // namespace shortcuthelp
