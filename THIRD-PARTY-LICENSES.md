# Third-Party Licenses

PolySeg uses the following third-party software components:

## Qt Framework

**License:** GNU Lesser General Public License v3 (LGPL v3)  
**Copyright:** The Qt Company Ltd.  
**Website:** https://www.qt.io/  
**Source Code:** https://code.qt.io/cgit/qt/

### License Summary

Qt is dynamically linked to this application. Under the terms of LGPL v3, users are free to:
- Use this application for any purpose (commercial or non-commercial)
- Replace Qt libraries with compatible versions
- Modify Qt libraries (if desired) following LGPL v3 terms

### LGPL v3 Full Text

The complete LGPL v3 license text is available at:
- https://www.gnu.org/licenses/lgpl-3.0.html
- Local Qt installation: `/usr/share/doc/qt6/LGPL_EXCEPTION.txt`
- AppImage releases: `usr/share/doc/PolySeg/licenses/Qt-LGPL-3.0.txt` (with `Qt-GPL-3.0.txt` and
  `Qt-NOTICE.txt`; the bundled Qt libraries are in `usr/lib` and `usr/plugins`)
- Windows zip: `doc/licenses/Qt-LGPL-3.0.txt` (with `Qt-GPL-3.0.txt`, `Qt-NOTICE.txt` and the
  copyrights of the code inside Qt, `Qt-qtbase.spdx` and `Qt-qtimageformats.spdx`); the Qt libraries
  are the `Qt6*.dll` files and the folders `imageformats`, `platforms`, `styles` and `tls`

### Qt Components Used

This application uses the following Qt modules:
- **Qt Core** - Core non-GUI functionality
- **Qt Widgets** - Desktop widget toolkit
- **Qt GUI** - Base classes for graphical user interface components
- **Qt Network** - Model weight downloads in the Plugin Wizard
- **Qt Concurrent** - Background computation of the Selection Assistant edge field
- **Qt Image Formats** - Image plugins loaded at run time; `libqtiff.so` reads TIFF files

All Qt libraries are dynamically linked (`.so` files on Linux, `.dll` on Windows, `.dylib` on macOS).

The TIFF plugin of the Qt binaries contains a copy of LibTIFF 4.7.0 (https://libtiff.gitlab.io/libtiff/),
which has its own license:

Copyright (c) 1988-1997 Sam Leffler
Copyright (c) 1991-1997 Silicon Graphics, Inc.

Permission to use, copy, modify, distribute, and sell this software and
its documentation for any purpose is hereby granted without fee, provided
that (i) the above copyright notices and this permission notice appear in
all copies of the software and related documentation, and (ii) the names of
Sam Leffler and Silicon Graphics may not be used in any advertising or
publicity relating to the software without the specific, prior written
permission of Sam Leffler and Silicon Graphics.

THE SOFTWARE IS PROVIDED "AS-IS" AND WITHOUT WARRANTY OF ANY KIND,
EXPRESS, IMPLIED OR OTHERWISE, INCLUDING WITHOUT LIMITATION, ANY
WARRANTY OF MERCHANTABILITY OR FITNESS FOR A PARTICULAR PURPOSE.

IN NO EVENT SHALL SAM LEFFLER OR SILICON GRAPHICS BE LIABLE FOR
ANY SPECIAL, INCIDENTAL, INDIRECT OR CONSEQUENTIAL DAMAGES OF ANY KIND,
OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS,
WHETHER OR NOT ADVISED OF THE POSSIBILITY OF DAMAGE, AND ON ANY THEORY OF
LIABILITY, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE
OF THIS SOFTWARE.

---

## spdlog

**License:** MIT License
**Copyright:** Copyright (c) 2016 Gabi Melman.
**Website:** https://github.com/gabime/spdlog
**Version:** v1.15.3

spdlog is statically compiled into this application. The MIT license requires
that this copyright notice and license text be included with all distributions.
The license is installed as `share/doc/PolySeg/licenses/spdlog-LICENSE.txt`.
A build that uses an installed spdlog (`POLYSEG_USE_SYSTEM_SPDLOG`, see docs/building.md)
links that copy instead, and its license comes with the distribution package.

### MIT License Full Text

MIT License

Copyright (c) 2016 Gabi Melman.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

---

## {fmt}

**License:** MIT License (with an optional exception for embedded object code)
**Copyright:** Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors
**Website:** https://github.com/fmtlib/fmt
**Version:** 11.2.0 (`FMT_VERSION 110200`), bundled with spdlog v1.15.3

spdlog is built with its bundled copy of {fmt} (`SPDLOG_FMT_EXTERNAL` is off), so {fmt}
is statically compiled into this application as part of spdlog. The license is
installed as `share/doc/PolySeg/licenses/fmt-LICENSE.txt`.

### License Full Text

```
Copyright (c) 2012 - present, Victor Zverovich and {fmt} contributors

Permission is hereby granted, free of charge, to any person obtaining
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

--- Optional exception to the license ---

As an exception, if, as a result of your compiling your source code, portions
of this Software are embedded into a machine-executable object form of such
source code, you may redistribute such embedded portions in such object form
without including the above copyright and permission notices.
```

---

## Standard C++ Library

**License:** Part of the compiler toolchain (typically GPL with GCC Runtime Library Exception)  
**Note:** Dynamic linking ensures no license restrictions on this application

The Windows zip contains the runtime of the compiler it was built with: `libstdc++-6.dll` and
`libgcc_s_seh-1.dll` (GCC, GPL-3.0 with the GCC Runtime Library Exception) and
`libwinpthread-1.dll` (mingw-w64, MIT and BSD licenses). Their license texts are in
`doc/licenses/GCC-runtime-copyright.txt`, `Qt-GPL-3.0.txt` and `mingw-w64-copyright.txt`.

---

## Build Tools (Development Only)

The following tools are used during development but are not distributed with the application:

- **CMake / qmake** - Build system configuration
- **clang-format** - Code formatting (University of Illinois/NCSA Open Source License)
- **clang-tidy** - Static analysis (University of Illinois/NCSA Open Source License)

---

## Repository Assets (Not Distributed)

`tools/screenshots/data/cow_infrared.jpg`, the source of the screenshots in `docs/`, is a public-domain
thermal photo by the USDA Agricultural Research Service (photo: Craig Packer), taken from Wikimedia
Commons; see `tools/screenshots/data/SOURCE.md`. It is not installed and not part of the packages.

---

## License Compatibility

PolySeg's MIT License is fully compatible with Qt's LGPL v3 license through dynamic linking. This combination allows:

- PolySeg source code remains MIT  
- Qt libraries remain LGPL  
- Users can freely use, modify, and distribute PolySeg  
- Users can replace Qt libraries with different versions  

---

## Compliance

To comply with LGPL v3 requirements:

1. **Dynamic Linking:** Qt is linked dynamically (verified with `ldd` on Linux)
2. **User Modification:** Users can replace Qt libraries in their local installation
3. **License Notice:** This file provides notice of Qt usage and its license
4. **Source Availability:** Qt source code is publicly available at https://code.qt.io/

---

## Additional Notes

### Optional Plugin Dependencies

If you use AI plugins with this application, those plugins may have their own licenses:

- **Detectron2** - Apache 2.0 (compatible)
- **SMP (Segmentation Models PyTorch)** - MIT License (compatible)

Plugins are separate processes (subprocess communication) and do not affect PolySeg's licensing.

---

**Last Updated:** December 30, 2026
