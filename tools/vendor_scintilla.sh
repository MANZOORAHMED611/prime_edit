#!/usr/bin/env bash
# Reproduce third_party/scintilla and third_party/lexilla from the pinned
# tarballs, and rewrite third_party/MANIFEST.sha256.
#
# Usage: tools/vendor_scintilla.sh <download-dir>
#   <download-dir>  directory outside the repository for the tarballs and the
#                   scratch extraction; tarballs already there are reused
#                   (and re-verified)
#
# Pins (URLs, sha256s) come from third_party/SCINTILLA_PIN. The tarballs are
# untrusted data: each is checked against its pinned hash before extraction.
# Needs: curl, sha256sum, tar, python3 (for upstream WidgetGen.py only).
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "usage: $0 <download-dir>" >&2
    exit 2
fi
REPO=$(cd "$(dirname "$0")/.." && pwd)
DL_DIR=$(realpath -m "$1")
THIRD=$REPO/third_party
PIN=$THIRD/SCINTILLA_PIN

case $DL_DIR/ in
    "$REPO"/*) echo "error: <download-dir> must be outside the repository" >&2; exit 2 ;;
esac
mkdir -p "$DL_DIR"

# Reads KEY from the pin file without executing it.
pin() {
    local value
    value=$(grep -E "^$1=" "$PIN" | head -n 1 | cut -d= -f2-)
    if [[ -z $value ]]; then
        echo "error: $1 missing from $PIN" >&2
        exit 1
    fi
    printf '%s' "$value"
}

# Downloads (unless present) and verifies one tarball; prints its path.
fetch_verified() {
    local url=$1 sha=$2 out
    out=$DL_DIR/$(basename "$url")
    [[ -f $out ]] || curl -sS -fL -m 120 -o "$out" "$url"
    echo "$sha  $out" | sha256sum -c - >&2
    printf '%s' "$out"
}

SCI_TGZ=$(fetch_verified "$(pin SCINTILLA_URL)" "$(pin SCINTILLA_SHA256)")
LEX_TGZ=$(fetch_verified "$(pin LEXILLA_URL)" "$(pin LEXILLA_SHA256)")

SRC=$(mktemp -d "$DL_DIR/extract.XXXXXX")
trap 'rm -rf "$SRC"' EXIT
tar -xzf "$SCI_TGZ" -C "$SRC"
tar -xzf "$LEX_TGZ" -C "$SRC"

# WidgetGen.py resolves its inputs relative to its own directory, so it runs
# from there. -I keeps the current directory and user site-packages off
# sys.path; the script adds ../../scripts itself for Face.py/FileGenerator.py.
( cd "$SRC/scintilla/qt/ScintillaEdit" && python3 -I WidgetGen.py )

copy_subset() {
    local name=$1; shift
    rm -rf "${THIRD:?}/$name"
    mkdir -p "$THIRD/$name"
    ( cd "$SRC/$name" && cp -a --parents "$@" "$THIRD/$name/" )
}
copy_subset scintilla include src qt License.txt version.txt
copy_subset lexilla include lexlib lexers src/Lexilla.cxx License.txt version.txt
find "$THIRD/scintilla" "$THIRD/lexilla" -name __pycache__ -type d -prune -exec rm -rf {} +

# Paths relative to the repository root, sorted byte-wise so the manifest is
# reproducible; the vendor_manifest CTest runs sha256sum -c from the root.
( cd "$REPO" && find third_party/scintilla third_party/lexilla -type f -print0 \
    | LC_ALL=C sort -z | xargs -0 sha256sum ) > "$THIRD/MANIFEST.sha256"

echo "vendored scintilla $(cat "$THIRD/scintilla/version.txt")," \
     "lexilla $(cat "$THIRD/lexilla/version.txt");" \
     "$(wc -l < "$THIRD/MANIFEST.sha256") files in MANIFEST.sha256"
