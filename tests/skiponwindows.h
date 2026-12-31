#ifndef SKIPONWINDOWS_H
#define SKIPONWINDOWS_H

#include <QtGlobal>

// First statement of a test that relies on something Windows does not have:
// symbolic links (QFile::link() makes a .lnk shortcut), absolute paths without
// a drive, /bin/sh or file names that differ only in case.
#ifdef Q_OS_WIN
#define SKIP_ON_WINDOWS(reason) GTEST_SKIP() << "not on Windows: " << (reason)
#else
#define SKIP_ON_WINDOWS(reason) static_cast<void>(0)
#endif

#endif  // SKIPONWINDOWS_H
