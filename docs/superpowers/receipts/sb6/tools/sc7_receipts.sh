#!/usr/bin/env bash
# SC7 receipts (a)-(d), spec §3.8.8, re-run for SB6 on an invisible X server.
# Run it ONLY under xvfb-run (the owner forbids visible test windows):
#   xvfb-run -a -s "-screen 0 1600x1000x24" sb6-receipts/tools/sc7_receipts.sh BIN OUTDIR
# Needs: xdotool, xclip. Scratch HOME/XDG per launch; kills only its own PIDs.
set -euo pipefail
BIN=$(readlink -f "$1"); OUT=$(mkdir -p "$2" && cd "$2" && pwd)
[[ -n ${DISPLAY:-} ]] || { echo "no DISPLAY: run under xvfb-run" >&2; exit 2; }
case "$DISPLAY" in :0|:1) echo "refusing the desktop display $DISPLAY" >&2; exit 2;; esac
REPO=$(cd "$(dirname "$BIN")/.." && git rev-parse --show-toplevel 2>/dev/null || true)
echo "binary: $BIN"
echo "commit: $(git -C "${REPO:-.}" log --oneline -1 2>/dev/null || echo unknown)"
echo "display: $DISPLAY  platform: xcb  date: $(date -Is)"

MIB=$((1024 * 1024))
gen() {  # gen FILE BYTES  - numbered 80-byte LF lines, cut to exactly BYTES
    python3 -I -c '
import sys
n = int(sys.argv[2]); out = bytearray(); k = 0
while len(out) < n:
    out += (b"line %010d " % k).ljust(79, b"a") + b"\n"; k += 1
open(sys.argv[1], "wb").write(bytes(out[:n]))' "$1" "$2"
}
gen "$OUT/v60m.txt" $((60 * MIB))
gen "$OUT/s4m.txt" $((4 * MIB))
gen "$OUT/s4m1.txt" $((4 * MIB + 1))

APP=""
launch() {  # launch FILE - start the app on FILE, set APP and WIN
    local p; p=$(mktemp -d "$OUT/profile.XXXXXX")
    mkdir -p "$p/c" "$p/d" "$p/k" "$p/r"; chmod 700 "$p/r"
    env HOME="$p" XDG_CONFIG_HOME="$p/c" XDG_DATA_HOME="$p/d" XDG_CACHE_HOME="$p/k" \
        XDG_RUNTIME_DIR="$p/r" QT_QPA_PLATFORM=xcb "$BIN" "$1" > "$p/app.log" 2>&1 &
    APP=$!
    for _ in $(seq 1 100); do
        WIN=$(xdotool search --onlyvisible --pid "$APP" 2>/dev/null | tail -1 || true)
        [[ -n $WIN ]] && break; sleep 0.1
    done
    sleep 3
    xdotool windowfocus --sync "$WIN"
}
stop() { kill -TERM "$APP" 2>/dev/null || true; wait "$APP" 2>/dev/null || true; }
rss() { awk '/VmRSS/ {print $2}' "/proc/$APP/status"; }
primary_bytes() { xclip -o -selection primary 2>/dev/null | wc -c; }

echo "== (d) then (a): 60 MiB LargeView"
launch "$OUT/v60m.txt"
xdotool key --clearmodifiers ctrl+Home
for _ in $(seq 1 10); do xdotool key --clearmodifiers shift+Right; done
sleep 1
echo "(d) after 10-byte selection, PRIMARY bytes: $(primary_bytes) (expect 10)"
before=$(rss)
xdotool key --clearmodifiers ctrl+a
sleep 3
after=$(rss)
if xclip -o -selection primary > /dev/null 2>&1; then d=FAIL; else d=PASS; fi
echo "(d) after Select All, xclip -o -selection primary exit non-zero: $d"
echo "(a) VmRSS before=${before} kB after=${after} kB delta=$((after - before)) kB (expect < 1024)"
stop

echo "== (b) exactly 4 MiB, and 4 MiB + 1"
launch "$OUT/s4m.txt"
xdotool key --clearmodifiers ctrl+a; sleep 2
echo "(b) 4 MiB Select All: PRIMARY bytes $(primary_bytes) (expect 4194304)"
stop
launch "$OUT/s4m1.txt"
xdotool key --clearmodifiers ctrl+a; sleep 2
echo "(b) 4 MiB + 1 Select All: PRIMARY bytes $(primary_bytes) (expect 0, no data)"
echo "== (c) Ctrl+C of 4 MiB + 1"
xdotool key --clearmodifiers ctrl+c; sleep 2
echo "(c) CLIPBOARD bytes $(xclip -o -selection clipboard 2>/dev/null | wc -c) (expect 4194305)"
stop
rm -rf "$OUT"/profile.* "$OUT"/*.txt
