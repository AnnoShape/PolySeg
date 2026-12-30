# Cross-compiles PolySeg for 64-bit Windows on Linux with the MinGW-w64 GCC of
# Debian/Ubuntu (package g++-mingw-w64-x86-64-posix); DEVELOPMENT.md, "Windows
# package". Use it with the Qt package win64_mingw, built with the same runtime
# flavour (GCC 13, POSIX threads, SEH exceptions, msvcrt), and QT_HOST_PATH
# pointing to a Linux Qt of the same version.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(triplet x86_64-w64-mingw32)
# The -posix variant: Qt needs the POSIX threads runtime, plain "g++" may be win32.
set(CMAKE_C_COMPILER ${triplet}-gcc-posix)
set(CMAKE_CXX_COMPILER ${triplet}-g++-posix)
set(CMAKE_RC_COMPILER ${triplet}-windres)

# Headers and libraries come from the target, programs (git, python) from the host.
list(APPEND CMAKE_FIND_ROOT_PATH /usr/${triplet})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
