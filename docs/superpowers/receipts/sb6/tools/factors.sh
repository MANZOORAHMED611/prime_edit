#!/usr/bin/env bash
# One open per run: B at ~5 s in-process, then open, settle, Ctrl+End, settle.
S=$(cd "$(dirname "$0")/.." && pwd)
BIN=$1; TAG=$2; shift 2
mkdir -p "$S/factors"
for f in "$@"; do
  TIMEOUT_S=400 "$S/tools/peb_run.sh" "$S/factors/${TAG}_$(basename "$f").jsonl" "$BIN" \
    "wait:4700;rss:B;open:$f;settle:2000,120000;sb;measure:Ctrl+End;settle:1000;rss:settled;sb;exit" > /dev/null
  rm -rf "$S"/factors/profile.*
done
