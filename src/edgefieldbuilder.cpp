#include "edgefieldbuilder.h"

#include <QtConcurrent/QtConcurrentRun>

EdgeFieldBuilder::EdgeFieldBuilder(EdgeAssist* assist, QObject* parent)
    : QObject(parent), assist_(assist)
{
  assist_->SetBuildFieldOnDemand(false);
  connect(&watcher_, &QFutureWatcher<EdgeAssist::FieldResult>::finished, this,
          &EdgeFieldBuilder::OnFinished);
}

bool EdgeFieldBuilder::Request()
{
  if (!assist_->HasImage()) return false;
  if (assist_->FieldCurrent()) return true;
  if (in_flight_)
    restart_ = true;
  else
    Start();
  return false;
}

void EdgeFieldBuilder::Start()
{
  in_flight_ = true;
  restart_ = false;
  // The inputs are copied here, on the GUI thread; the worker sees nothing else
  watcher_.setFuture(
      QtConcurrent::run(&EdgeAssist::BuildField, assist_->CurrentFieldInputs()));
}

void EdgeFieldBuilder::OnFinished()
{
  // WaitForCurrent() may already have handled this build; the queued signal then does nothing
  if (!in_flight_) return;
  in_flight_ = false;
  const bool adopted = assist_->AdoptField(watcher_.future().takeResult());
  if (restart_ && assist_->HasImage() && !assist_->FieldCurrent()) Start();
  restart_ = false;
  if (adopted) emit FieldAdopted();
}

bool EdgeFieldBuilder::WaitForCurrent()
{
  if (!assist_->HasImage()) return false;
  while (!assist_->FieldCurrent())
  {
    if (!in_flight_) Start();
    watcher_.waitForFinished();
    restart_ = false;
    OnFinished();
  }
  return assist_->Field().IsValid();
}
