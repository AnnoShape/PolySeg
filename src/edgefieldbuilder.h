#ifndef EDGEFIELDBUILDER_H
#define EDGEFIELDBUILDER_H

#include <QFutureWatcher>
#include <QObject>

#include "edgeassist.h"

// Builds the edge field of an EdgeAssist in a worker thread, so that a large image (Gaussian
// blur at a large sigma) does not freeze the GUI. At most one build runs at a time: a request
// made while one runs is served when it finishes. A result for an older image or older
// settings is dropped (EdgeAssist::AdoptField compares generations), and until a new field is
// adopted the assist keeps whatever it had. Only image data is copied to the worker; no
// QPixmap or widget is touched off the GUI thread.
class EdgeFieldBuilder : public QObject
{
  Q_OBJECT

 public:
  // assist must outlive the builder; the builder turns its on-demand building off.
  explicit EdgeFieldBuilder(EdgeAssist* assist, QObject* parent = nullptr);

  // Starts a build for the current image and settings unless the field is current or a build
  // is already running. Returns whether the field is current.
  bool Request();
  bool IsBuilding() const { return in_flight_; }
  // Blocks until the field for the current image and settings is adopted (for explicit
  // commands that need it at once). Returns whether a valid field is available.
  bool WaitForCurrent();

 signals:
  // The assist took a newly built field.
  void FieldAdopted();

 private:
  void Start();
  void OnFinished();

  EdgeAssist* assist_;
  QFutureWatcher<EdgeAssist::FieldResult> watcher_;
  bool in_flight_ = false;
  bool restart_ = false;  // a request arrived while a build ran
};

#endif  // EDGEFIELDBUILDER_H
