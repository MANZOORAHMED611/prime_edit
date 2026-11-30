#!/usr/bin/env bash
# Rollback rehearsal, spec §7.3. Usage: rehearsal.sh NAME WRITER_BIN READER_BIN
# WRITER leaves 3 drafts (Arabic, NBSP, CRLF), a session with folds and
# bookmarks, and a changed setting, in a scratch profile; READER then starts on
# that profile, and its restored tabs are dumped and compared.
set -euo pipefail
S=$(cd "$(dirname "$0")/.." && pwd)
NAME=$1; WRITER=$2; READER=$3
D="$S/rehearsal/$NAME"; rm -rf "$D"; mkdir -p "$D/files"
cp "$S/rehearsal/inputs/sample.cpp" "$S/rehearsal/inputs/crlf.txt" "$D/files/"
export PROFILE="$D/profile"
IN="$S/rehearsal/inputs"

WRITE="settle:1500,10000;tab:1;key:Ctrl+End;type: tail;tab:0;key:Ctrl+Home"
WRITE+=";key:Down;key:Down;key:Down;action:Toggle Bookmark"
WRITE+=";key:Down;key:Down;key:Down;key:Down;key:Down;action:Toggle Bookmark"
WRITE+=";action:Word Wrap"
WRITE+=";action:New;wait:300;paste:$IN/arabic.txt;action:New;wait:300;paste:$IN/nbsp.txt"
WRITE+=";settle:800,5000;dump;tab:0;key:Ctrl+Home;action:Fold All;wait:500;close;wait:1500;exit"
"$S/tools/peb_run.sh" "$D/write.jsonl" "$WRITER" "$WRITE" "$D/files/sample.cpp" "$D/files/crlf.txt"
mkdir -p "$D/after_write"
cp -r "$PROFILE/data" "$PROFILE/config" "$D/after_write/"

# Read 1: dump the restored text, then _exit (no quit-time rewrite).
"$S/tools/peb_run.sh" "$D/read.jsonl" "$READER" "settle:1500,10000;dump;exit"
# Read 2: restore again and quit, so the reader rewrites session.json from
# the folds and bookmarks it applied.
"$S/tools/peb_run.sh" "$D/read2.jsonl" "$READER" "settle:1500,10000;close;wait:1500;exit"
mkdir -p "$D/after_read"
cp -r "$PROFILE/data" "$PROFILE/config" "$D/after_read/"
