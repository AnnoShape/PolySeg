#ifndef PROCESSGONE_H
#define PROCESSGONE_H

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <signal.h>
#include <sys/wait.h>

#include <cerrno>
#endif

// True when no process with this id exists any more (on Unix also not as a zombie).
inline bool ProcessGone(qint64 pid)
{
#ifdef Q_OS_WIN
  const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
  if (process == nullptr)
  {
    return true;
  }
  const bool ended = WaitForSingleObject(process, 0) == WAIT_OBJECT_0;
  CloseHandle(process);
  return ended;
#else
  return ::kill(static_cast<pid_t>(pid), 0) == -1 && errno == ESRCH;
#endif
}

// Blocks until the child process has exited, without collecting its exit status (that stays
// the task of QProcess).
inline bool WaitForChildExit(qint64 pid)
{
#ifdef Q_OS_WIN
  const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
  const bool ended = process == nullptr || WaitForSingleObject(process, INFINITE) == WAIT_OBJECT_0;
  if (process != nullptr)
  {
    CloseHandle(process);
  }
  return ended;
#else
  siginfo_t info{};
  return ::waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOWAIT) == 0;
#endif
}

#endif  // PROCESSGONE_H
