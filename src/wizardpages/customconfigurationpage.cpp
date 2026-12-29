#include "customconfigurationpage.h"

#include <QFileInfo>
#include <QHeaderView>
#include <QSet>
#include <QTableWidgetItem>
#include <QtConcurrent/QtConcurrentRun>

#include "../plugincommand.h"
#include "../pluginwizard.h"
#include "ui_customconfigurationpage.h"

namespace
{

constexpr int kTestTimeoutMs = 10000;
constexpr int kMaxTestOutputChars = 1000;

}  // namespace

CustomConfigurationPage::CustomConfigurationPage(PluginWizard* wizard)
    : QWizardPage(wizard),
      ui_(new Ui::CustomConfigurationPage),
      wizard_(wizard),
      runner_(std::make_shared<QProcessPluginRunner>()),
      test_watcher_(new QFutureWatcher<PluginRunResult>(this))
{
  ui_->setupUi(this);

  // Configure table header
  ui_->settings_table_->horizontalHeader()->setStretchLastSection(true);

  // Connect signals
  connect(ui_->add_setting_button_, &QPushButton::clicked, this,
          &CustomConfigurationPage::OnAddSetting);
  connect(ui_->remove_setting_button_, &QPushButton::clicked, this,
          &CustomConfigurationPage::OnRemoveSetting);
  connect(ui_->test_button_, &QPushButton::clicked, this,
          &CustomConfigurationPage::OnTestPlugin);
  connect(test_watcher_, &QFutureWatcher<PluginRunResult>::finished, this,
          &CustomConfigurationPage::OnTestFinished);
}

CustomConfigurationPage::~CustomConfigurationPage()
{
  delete ui_;
}

void CustomConfigurationPage::SetPluginRunner(std::shared_ptr<IPluginRunner> runner)
{
  runner_ = runner ? std::move(runner) : std::make_shared<QProcessPluginRunner>();
}

void CustomConfigurationPage::initializePage()
{
  // Restore previous values
  ui_->detect_args_edit_->setText(wizard_->GetDetectArgs());
  ui_->train_args_edit_->setText(wizard_->GetTrainArgs());

  PopulateSettingsTable();
}

void CustomConfigurationPage::PopulateSettingsTable()
{
  ui_->settings_table_->setRowCount(0);

  QMap<QString, QString> settings = wizard_->GetCustomSettings();
  for (auto it = settings.begin(); it != settings.end(); ++it)
  {
    int row = ui_->settings_table_->rowCount();
    ui_->settings_table_->insertRow(row);
    ui_->settings_table_->setItem(row, 0, new QTableWidgetItem(it.key()));
    ui_->settings_table_->setItem(row, 1, new QTableWidgetItem(it.value()));
  }

  // Add default settings if empty
  if (ui_->settings_table_->rowCount() == 0)
  {
    ui_->settings_table_->insertRow(0);
    ui_->settings_table_->setItem(0, 0, new QTableWidgetItem("model"));
    ui_->settings_table_->setItem(0, 1, new QTableWidgetItem("/path/to/model.pt"));

    ui_->settings_table_->insertRow(1);
    ui_->settings_table_->setItem(1, 0, new QTableWidgetItem("confidence"));
    ui_->settings_table_->setItem(1, 1, new QTableWidgetItem("0.5"));

    ui_->settings_table_->insertRow(2);
    ui_->settings_table_->setItem(2, 0, new QTableWidgetItem("device"));
    ui_->settings_table_->setItem(2, 1, new QTableWidgetItem("cuda"));
  }
}

QMap<QString, QString> CustomConfigurationPage::GetSettingsFromTable() const
{
  QMap<QString, QString> settings;

  for (int row = 0; row < ui_->settings_table_->rowCount(); ++row)
  {
    QTableWidgetItem* key_item = ui_->settings_table_->item(row, 0);
    QTableWidgetItem* value_item = ui_->settings_table_->item(row, 1);

    if (key_item && value_item)
    {
      QString key = key_item->text().trimmed();
      QString value = value_item->text().trimmed();

      if (!key.isEmpty())
      {
        settings[key] = value;
      }
    }
  }

  return settings;
}

void CustomConfigurationPage::OnAddSetting()
{
  int row = ui_->settings_table_->rowCount();
  ui_->settings_table_->insertRow(row);
  ui_->settings_table_->setItem(row, 0, new QTableWidgetItem(""));
  ui_->settings_table_->setItem(row, 1, new QTableWidgetItem(""));
  ui_->settings_table_->editItem(ui_->settings_table_->item(row, 0));
}

void CustomConfigurationPage::OnRemoveSetting()
{
  QList<QTableWidgetItem*> selected = ui_->settings_table_->selectedItems();
  if (selected.isEmpty())
  {
    return;
  }

  // Get unique rows
  QSet<int> rows;
  for (QTableWidgetItem* item : selected)
  {
    rows.insert(item->row());
  }

  // Remove rows in reverse order
  QList<int> sorted_rows = rows.values();
  std::sort(sorted_rows.begin(), sorted_rows.end(), std::greater<int>());

  for (int row : sorted_rows)
  {
    ui_->settings_table_->removeRow(row);
  }
}

void CustomConfigurationPage::OnTestPlugin()
{
  if (test_watcher_->isRunning())
  {
    return;
  }
  ui_->test_output_->clear();

  // The same program, command words and script as a detect call
  const QString project_dir = wizard_->GetProjectDir();
  const plugincommand::Invocation invocation = plugincommand::Build(
      wizard_->BuildPluginConfig(), QStringLiteral("--help"), {}, project_dir);
  if (!invocation.IsValid())
  {
    ui_->test_output_->setPlainText(tr("Error: %1").arg(invocation.error));
    return;
  }
  ui_->test_output_->setPlainText(
      tr("Testing: %1\n").arg(plugincommand::FormatForLog(invocation)));

  PluginRunRequest request;
  request.program = invocation.program;
  request.arguments = invocation.arguments;
  // A new project's directory may not exist yet
  if (QFileInfo(project_dir).isDir())
  {
    request.working_directory = project_dir;
  }
  request.timeout_ms = kTestTimeoutMs;

  ui_->test_button_->setEnabled(false);
  std::shared_ptr<IPluginRunner> runner = runner_;
  test_watcher_->setFuture(
      QtConcurrent::run([runner, request]() { return runner->Run(request); }));
}

void CustomConfigurationPage::OnTestFinished()
{
  ui_->test_button_->setEnabled(true);
  const PluginRunResult result = test_watcher_->result();
  if (!result.started)
  {
    ui_->test_output_->appendPlainText(tr("Error: Failed to start plugin.\n%1").arg(result.error));
    return;
  }
  if (result.timed_out)
  {
    ui_->test_output_->appendPlainText(
        tr("Warning: Plugin did not respond within %1 seconds.").arg(kTestTimeoutMs / 1000));
    return;
  }

  if (result.output.isEmpty() && result.standard_error.isEmpty())
  {
    ui_->test_output_->appendPlainText(tr("Plugin started successfully but produced no output."));
  }
  // Each channel under its own heading: stdout carries the reply, stderr the logs
  const auto append_channel = [this](const QString& heading, const QByteArray& bytes)
  {
    QString text = QString::fromLocal8Bit(bytes);
    if (text.isEmpty())
    {
      return;
    }
    if (text.length() > kMaxTestOutputChars)
    {
      text = text.left(kMaxTestOutputChars) + "\n... (truncated)";
    }
    ui_->test_output_->appendPlainText(heading + "\n" + text);
  };
  append_channel(tr("Standard output:"), result.output);
  append_channel(tr("Standard error:"), result.standard_error);

  if (result.exit_status == QProcess::NormalExit && result.exit_code == 0)
  {
    ui_->test_output_->appendPlainText(tr("\nPlugin test completed successfully."));
  }
  else if (result.exit_status == QProcess::CrashExit)
  {
    ui_->test_output_->appendPlainText(tr("\nPlugin crashed."));
  }
  else
  {
    ui_->test_output_->appendPlainText(tr("\nPlugin exited with code: %1").arg(result.exit_code));
  }
}

bool CustomConfigurationPage::validatePage()
{
  // Save values
  wizard_->SetDetectArgs(ui_->detect_args_edit_->text().trimmed());
  wizard_->SetTrainArgs(ui_->train_args_edit_->text().trimmed());
  wizard_->SetCustomSettings(GetSettingsFromTable());

  return true;
}
