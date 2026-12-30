#ifndef BATCHREPORT_H
#define BATCHREPORT_H

#include <QString>

struct BatchDetectSummary;

// Texts for the end of a batch detection, without widgets.

// Report for the progress window; empty when there is nothing to report (the
// batch was cancelled or the plugin was not approved).
QString FormatBatchReport(const BatchDetectSummary& summary);

// One line for the status bar, for every outcome.
QString FormatBatchStatus(const BatchDetectSummary& summary);

#endif  // BATCHREPORT_H
