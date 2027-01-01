# Installing PolySeg

PolySeg is available as an [AppImage](#appimage-ubuntu-and-other-x86_64-linux) for Linux and as a
[zip for Windows](#windows), or you can [build it from source](building.md).

## Requirements

### System

| Component | Requirement |
|-----------|-------------|
| Operating system | Linux, tested on Ubuntu 24.04 (x86_64), or 64-bit Windows 10 or 11 (tested only under Wine) |
| RAM | 4 GB minimum, 8 GB recommended |
| Disk | About 100 MB for the application, plus your data |
| Display | 1280x720 or more |

Other platforms are not tested or supported.

### AppImage

The [AppImage](#appimage-ubuntu-and-other-x86_64-linux) brings its own Qt, so nothing has to be
built or installed. The computer needs:

| Component | Requirement |
|-----------|-------------|
| Processor | 64-bit x86 (`x86_64`, also called amd64); ARM computers are not supported |
| Distribution | Ubuntu 22.04 LTS or 24.04 LTS (supported). The AppImage is built on Ubuntu 22.04, so other distributions with glibc 2.35 or newer (`ldd --version` prints it) usually work but are not tested |
| Desktop | An X11 or Wayland session. Graphics driver (OpenGL/EGL), fontconfig and the core X11 libraries come from the system, as for every AppImage; a desktop installation has them. On a minimal system: `sudo apt install libopengl0 libgl1 libegl1 libfontconfig1 libfreetype6 libx11-6 libx11-xcb1 libxcb1 libwayland-client0` |
| FUSE | `fusermount3` or `fusermount`, used to mount the AppImage; Ubuntu desktops have it. `libfuse2` is not needed. Without FUSE (containers, some minimal systems) start it with `--appimage-extract-and-run` |
| User | A normal user account: PolySeg refuses to run as root (see [Running as root](#running-as-root)) |
| RAM, disk, display | As in [System](#system) above |
| Python | Not needed for annotation, import, Selection Assistant or export; only for [AI plugins](#ai-plugins-optional) |

### AI Plugins (optional)

- Python 3.8 or later, or any other runtime your plugin needs
- An AI framework of your choice (PyTorch, TensorFlow, ONNX Runtime, ...)
- Native Python, virtualenv, conda or Docker

## AppImage (Ubuntu and other x86_64 Linux)

An AppImage is a single file that contains PolySeg and the Qt libraries it needs. It is not
installed with a package manager: you download it, make it executable and start it. Check the
[AppImage requirements](#appimage) first.

### 1. Download

Open the [Releases page](https://gitlab.com/lustachowicz/PolySeg/-/releases) and download the two
files of the newest version `X.Y.Z` into one folder:

- `PolySeg-X.Y.Z-x86_64.AppImage`, the application;
- `PolySeg-X.Y.Z-x86_64.AppImage.sha256`, its checksum.

If the page lists no release yet, [build from source](building.md) instead.

### 2. Verify and start

```bash
sha256sum -c PolySeg-X.Y.Z-x86_64.AppImage.sha256   # must print "OK"
chmod +x PolySeg-X.Y.Z-x86_64.AppImage              # allow it to run
./PolySeg-X.Y.Z-x86_64.AppImage --version           # prints "PolySeg X.Y.Z"
./PolySeg-X.Y.Z-x86_64.AppImage                     # starts the application
```

Do not run a file whose checksum fails: download it again. Instead of `chmod`, a file manager
works too (right click > *Properties* > *Permissions* > *Allow executing file as program*); after
that a double click starts PolySeg.

### 3. Add it to the application menu (optional)

The AppImage runs from any folder. To start it from the desktop menu like an installed
application, give it a fixed place and a desktop entry:

```bash
mkdir -p ~/Applications ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
mv PolySeg-X.Y.Z-x86_64.AppImage ~/Applications/PolySeg.AppImage

# The icon, from inside the AppImage (unpacked into a temporary folder)
tmp=$(mktemp -d)
(cd "$tmp" && ~/Applications/PolySeg.AppImage --appimage-extract 'usr/share/icons/*' > /dev/null)
cp "$tmp/squashfs-root/usr/share/icons/hicolor/256x256/apps/polyseg.png" \
  ~/.local/share/icons/hicolor/256x256/apps/
rm -rf "$tmp"

cat > ~/.local/share/applications/polyseg.desktop <<DESKTOP
[Desktop Entry]
Type=Application
Name=PolySeg
Comment=Offline polygon annotation for instance segmentation datasets
Exec=$HOME/Applications/PolySeg.AppImage
Icon=$HOME/.local/share/icons/hicolor/256x256/apps/polyseg.png
Terminal=false
Categories=Graphics;2DGraphics;ImageProcessing;
StartupWMClass=PolySeg
DESKTOP
```

PolySeg appears in the menu after the next login, or at once on most desktops. Renaming the file
to `PolySeg.AppImage` keeps the entry valid across updates. To start it from a terminal as
`polyseg`, link it into a folder on your `PATH`:
`ln -s ~/Applications/PolySeg.AppImage ~/.local/bin/polyseg`.

[AppImageLauncher](https://github.com/TheAssassin/AppImageLauncher), if you use it, does the same
when you open the AppImage for the first time.

### 4. Update

Download the new version, verify it and replace the old file (keep the name
`~/Applications/PolySeg.AppImage` if you created the desktop entry above):

```bash
chmod +x PolySeg-X.Y.Z-x86_64.AppImage
mv PolySeg-X.Y.Z-x86_64.AppImage ~/Applications/PolySeg.AppImage
```

Projects and settings are not stored in the AppImage, so they stay as they are.

### 5. Uninstall

```bash
rm -f ~/Applications/PolySeg.AppImage ~/.local/bin/polyseg
rm -f ~/.local/share/applications/polyseg.desktop
rm -f ~/.local/share/icons/hicolor/256x256/apps/polyseg.png
```

Your settings (recent projects, shortcuts, view and Selection Assistant display options, trusted plugin
commands) are in `~/.config/PolySeg/PolySeg.conf`, your own palettes in
`~/.config/PolySeg/palettes/`; delete `~/.config/PolySeg` to remove them too. Projects are plain
folders wherever you created them; uninstalling never touches them, and a Python environment
created by the plugin wizard lives in its project (`.venv`).

### Troubleshooting the AppImage

- **Nothing happens on double click.** Start it from a terminal (`./PolySeg-X.Y.Z-x86_64.AppImage`):
  PolySeg writes its log there. Check that the file is executable (`chmod +x`).
- **Error about FUSE, `fusermount` or `libfuse`.** Install FUSE (`sudo apt install fuse3`), or start
  it without mounting: `./PolySeg-X.Y.Z-x86_64.AppImage --appimage-extract-and-run`.
- **`Could not load the Qt platform plugin "xcb"` (or "wayland").** Choose the other display
  protocol: `QT_QPA_PLATFORM=xcb ./PolySeg-X.Y.Z-x86_64.AppImage` (X11, also under XWayland) or
  `QT_QPA_PLATFORM=wayland ...`. `QT_DEBUG_PLUGINS=1` in front of the command prints which system
  library is missing; install it with `apt`.
- **`version 'GLIBC_2.35' not found`.** The distribution is older than Ubuntu 22.04; use a newer
  one or [build from source](building.md).
- **"PolySeg must not be run as root".** Start it as your normal user, not with `sudo`.
- **AI plugin does not start.** Plugins run with the Python of your system or project, not from the
  AppImage; see [AI plugin does not run](troubleshooting.md#ai-plugin-does-not-run). The example
  plugins are inside the AppImage under `usr/share/PolySeg/examples/plugins` (`--appimage-extract`
  unpacks them).

Qt is included as shared libraries under the LGPL v3: the license texts and a notice are in
`usr/share/doc/PolySeg/licenses` inside the AppImage, and the libraries can be replaced after
`--appimage-extract` (see [THIRD-PARTY-LICENSES.md](../THIRD-PARTY-LICENSES.md)).

## Windows

The Windows package is a zip that runs from any folder. It needs 64-bit Windows 10 (1809 or newer)
or Windows 11; Python 3 is needed only for [AI plugins](#ai-plugins-optional). Version 1.0.0 was
tested only under Wine, not on Windows itself.

1. Download `PolySeg-X.Y.Z-win64.zip` and its `.sha256` file from the
   [Releases page](https://gitlab.com/lustachowicz/PolySeg/-/releases).
2. Compare the checksum in PowerShell with the text of the `.sha256` file:

   ```powershell
   Get-FileHash PolySeg-X.Y.Z-win64.zip
   ```

3. Unpack the whole zip to a folder of your choice and start `PolySeg.exe` in it. The program does
   not start from inside the zip, because it needs the libraries next to it.

The program is not signed, so Windows SmartScreen may show a warning. If the checksum matched,
choose **More info**, then **Run anyway**.

To update, unpack the new version to a new folder and delete the old one. To uninstall, delete the
folder; projects and settings are stored elsewhere. The settings are in the registry under
`HKEY_CURRENT_USER\Software\PolySeg`.

In a project that was created on Linux, change the plugin command `python3` to `python` in the
project settings: Python for Windows has no program named `python3`.

## Running as root

On Linux PolySeg refuses to start as root, because plugins would run with full system rights.
CI containers that can only run as root may set `POLYSEG_ALLOW_ROOT=1`.
