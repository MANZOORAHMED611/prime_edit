#!/usr/bin/env bash
# Candidate .deb (spec §3.9, SB6). Usage: build_deb.sh BUILD_DIR OUT_DIR
# Layout follows the shipped 1.0.2 package (usr/bin/prime-edit, the name the
# .desktop Exec line uses) plus the install() rules' licence files.
set -euo pipefail
BUILD=$(cd "$1" && pwd); OUT=$(mkdir -p "$2" && cd "$2" && pwd)
VERSION=$(sed -n 's/^project(PrimeEdit VERSION \([0-9.]*\).*/\1/p' "$BUILD/../CMakeLists.txt")
STAGE="$OUT/stage"
rm -rf "$STAGE"
DESTDIR="$STAGE" cmake --install "$BUILD" --prefix /usr > "$OUT/install.log"
mv "$STAGE/usr/bin/PrimeEdit" "$STAGE/usr/bin/prime-edit"
mkdir -p "$STAGE/DEBIAN"
cat > "$STAGE/DEBIAN/control" << EOF
Package: prime-edit
Version: $VERSION
Section: editors
Priority: optional
Architecture: amd64
Depends: libqt6core6 (>= 6.2), libqt6gui6 (>= 6.2), libqt6widgets6 (>= 6.2), libqt6core5compat6 (>= 6.2), libqt6printsupport6 (>= 6.2), libqt6network6 (>= 6.2), libqt6svg6 (>= 6.2), libqt6concurrent6 (>= 6.2), libicu70
Maintainer: Green Olive Tech LLC <dev@greenolivetech.com>
Homepage: https://github.com/MANZOORAHMED611/prime_edit
Description: A fast native text editor for Linux
 PrimeEdit is a C++ text editor built on Qt 6 with the Scintilla editing
 engine and Lexilla highlighting. Syntax highlighting, LSP integration,
 multi-cursor editing, split views, Git integration, plugins, and
 whole-file read-only views of files over 50 MB.
EOF
find "$STAGE" -type d -exec chmod 755 {} +
dpkg-deb --root-owner-group --build "$STAGE" "$OUT/prime-edit_${VERSION}_amd64.deb"
