#include "plugintrustdialog.h"

#include <QMessageBox>
#include <QPushButton>
#include <QSettings>

#include "logger.h"

namespace plugintrust
{

bool AskWithDialog(const PromptInfo& info, QWidget* parent)
{
  const QString reason =
      info.decision == Decision::kChanged
          ? QStringLiteral("The plugin command or its script changed since you trusted it.")
          : QStringLiteral("This project's plugin has not been run by you before.");

  QMessageBox box(QMessageBox::Warning, QStringLiteral("Run Plugin?"),
                  reason + QStringLiteral("\n\nThe plugin runs as a program with your user "
                                          "rights. Run it only if you trust this project."),
                  QMessageBox::NoButton, parent);
  box.setInformativeText(QStringLiteral("Script: %1\n\nDetect: %2\n\nTrain: %3")
                             .arg(info.script_path, info.detect_command, info.train_command));
  box.setTextInteractionFlags(Qt::TextSelectableByMouse);
  QPushButton* run = box.addButton(QStringLiteral("Run and trust"), QMessageBox::AcceptRole);
  QPushButton* deny = box.addButton(QStringLiteral("Deny"), QMessageBox::RejectRole);
  box.setDefaultButton(deny);
  box.setEscapeButton(deny);
  box.exec();
  return box.clickedButton() == run;
}

bool EnsureTrustedInteractive(const PluginConfig& plugin, const QString& project_dir)
{
  QSettings settings(QStringLiteral("PolySeg"), QStringLiteral("PolySeg"));
  SettingsTrustStore store(&settings);
  const bool trusted = EnsureTrusted(plugin, project_dir, store, [](const PromptInfo& info)
                                     { return AskWithDialog(info); });
  if (!trusted)
  {
    spdlog::warn("Plugin run denied: plugin not trusted for {}", project_dir.toStdString());
  }
  return trusted;
}

}  // namespace plugintrust
