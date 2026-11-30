# Building PrimeEdit

## Prerequisites

### Ubuntu/Debian
```bash
# Qt6 (recommended). libgl-dev is required: without GL/gl.h, Qt6Gui's
# CMake config fails and the build falls back to (and errors on) Qt5.
# libqt6core5compat6-dev is required: the vendored Scintilla Qt layer
# (third_party/) links QTextCodec, which Qt 6 moved to Core5Compat.
sudo apt install qt6-base-dev libqt6svg6-dev libqt6core5compat6-dev libgl-dev cmake build-essential
# Ubuntu 24.04 names the Core5Compat dev package qt6-5compat-dev (CI uses it).

# Or Qt5
sudo apt install qtbase5-dev qt5-qmake qttools5-dev cmake build-essential
```

### Fedora
```bash
# Qt6
sudo dnf install qt6-qtbase-devel cmake gcc-c++

# Or Qt5
sudo dnf install qt5-qtbase-devel cmake gcc-c++
```

### Arch Linux
```bash
# Qt6
sudo pacman -S qt6-base cmake base-devel

# Or Qt5
sudo pacman -S qt5-base cmake base-devel
```

## Building

```bash
# Create build directory
mkdir build && cd build

# Configure
cmake ..

# Build
make -j$(nproc)

# Run
./PrimeEdit
```

## Testing

Both suites are built by default (`-DPRIMEEDIT_BUILD_TESTS=OFF` to skip) and
run headless with an isolated HOME, so they never touch your real PrimeEdit
settings, session or unsaved-document cache:

```bash
ctest --output-on-failure
```

## Installing

```bash
sudo make install
```

## Packaging

### AppImage
```bash
# Install linuxdeployqt first
cmake .. -DCMAKE_INSTALL_PREFIX=/usr
make -j$(nproc)
make install DESTDIR=AppDir
linuxdeployqt AppDir/usr/share/applications/prime-edit.desktop -appimage
```

### Debian Package
```bash
# Create package structure
mkdir -p deb/DEBIAN
mkdir -p deb/usr/bin
mkdir -p deb/usr/share/applications
mkdir -p deb/usr/share/icons/hicolor/256x256/apps
mkdir -p deb/usr/share/doc/prime-edit

cp PrimeEdit deb/usr/bin/
cp ../resources/prime-edit.desktop deb/usr/share/applications/
cp ../resources/icons/prime_edit_icon.png deb/usr/share/icons/hicolor/256x256/apps/prime-edit.png
cp ../third_party/scintilla/License.txt deb/usr/share/doc/prime-edit/scintilla-License.txt
cp ../third_party/lexilla/License.txt deb/usr/share/doc/prime-edit/lexilla-License.txt

cat > deb/DEBIAN/control << EOF
Package: prime-edit
Version: 1.0.0
Section: editors
Priority: optional
Architecture: amd64
Depends: libqt6core6 (>= 6.2), libqt6gui6 (>= 6.2), libqt6widgets6 (>= 6.2), libqt6core5compat6 (>= 6.2), libqt6printsupport6 (>= 6.2), libqt6network6 (>= 6.2), libqt6svg6 (>= 6.2), libqt6concurrent6 (>= 6.2), libicu70
Maintainer: Your Name <your@email.com>
Description: The editor for structured knowledge work
 A native editor for structured documents, where content is
 validated, enforced, and executable.
EOF

dpkg-deb --build deb prime-edit_1.0.0_amd64.deb
```
