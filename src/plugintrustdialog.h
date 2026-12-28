#ifndef PLUGINTRUSTDIALOG_H
#define PLUGINTRUSTDIALOG_H

#include <QString>

#include "plugintrust.h"

class QWidget;

namespace plugintrust
{

// Asks the user to trust a new or changed plugin. Shows the full detect and
// train command lines and the script path. True for "Run and trust".
bool AskWithDialog(const PromptInfo& info, QWidget* parent = nullptr);

// EnsureTrusted() with the user's QSettings store and AskWithDialog().
bool EnsureTrustedInteractive(const PluginConfig& plugin, const QString& project_dir);

}  // namespace plugintrust

#endif  // PLUGINTRUSTDIALOG_H
