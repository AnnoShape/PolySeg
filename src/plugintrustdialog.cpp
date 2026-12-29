#include "plugintrustdialog.h"

#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include "logger.h"

namespace plugintrust
{

bool AskWithDialog(const PromptInfo& info, QWidget* parent)
{
  QDialog dialog(parent);
  dialog.setWindowTitle(QStringLiteral("Run Plugin?"));

  const QString reason =
      info.decision == Decision::kChanged
          ? QStringLiteral("The plugin command, its settings or its code changed since you "
                           "trusted it.")
          : QStringLiteral("This project's plugin has not been run by you before.");
  auto* message = new QLabel(
      reason + QStringLiteral(" The plugin runs as a program with your user rights. Run it only "
                              "if you trust this project."),
      &dialog);
  message->setWordWrap(true);

  // Long command lines scroll instead of stretching the dialog.
  auto* commands = new QPlainTextEdit(&dialog);
  commands->setReadOnly(true);
  commands->setLineWrapMode(QPlainTextEdit::NoWrap);
  commands->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  QString command_text = QStringLiteral("Script:\n%1\n\nDetect:\n%2\n\nTrain:\n%3")
                             .arg(info.script_path, info.detect_command, info.train_command);
  if (!info.serve_command.isEmpty())
  {
    command_text += QStringLiteral("\n\nServe:\n") + info.serve_command;
  }
  commands->setPlainText(command_text);

  auto* coverage = new QLabel(
      QStringLiteral("Approval covers the command, interpreter, settings, the script and the "
                     "code files in the script folder. Packages installed in a virtual "
                     "environment (site-packages) and model or data files are not verified."),
      &dialog);
  coverage->setWordWrap(true);

  auto* buttons = new QDialogButtonBox(&dialog);
  QPushButton* run =
      buttons->addButton(QStringLiteral("Run and trust"), QDialogButtonBox::AcceptRole);
  QPushButton* deny = buttons->addButton(QStringLiteral("Deny"), QDialogButtonBox::RejectRole);
  run->setAutoDefault(false);
  deny->setDefault(true);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

  auto* layout = new QVBoxLayout(&dialog);
  layout->addWidget(message);
  layout->addWidget(commands);
  layout->addWidget(coverage);
  layout->addWidget(buttons);
  dialog.resize(720, 360);
  return dialog.exec() == QDialog::Accepted;
}

bool EnsureTrustedInteractive(const PluginConfig& plugin, const QString& project_dir)
{
  QSettings settings(QStringLiteral("PolySeg"), QStringLiteral("PolySeg"));
  SettingsTrustStore store(&settings);
  const bool trusted = EnsureTrusted(plugin, project_dir, store, [](const PromptInfo& info)
                                     { return AskWithDialog(info, QApplication::activeWindow()); });
  if (!trusted)
  {
    spdlog::warn("Plugin run denied: plugin not trusted for {}", project_dir.toStdString());
  }
  return trusted;
}

}  // namespace plugintrust
