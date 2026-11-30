#!/usr/bin/env bash
# Run one PrimeEdit binary offscreen with the SB6 shim, in a scratch profile.
# Usage: peb_run.sh OUT.jsonl BIN "SCRIPT" [FILE...]
# Env:   PROFILE  profile dir to use (default: a fresh one under the OUT dir;
#                 kept, so a later run can reuse it). Never the real profile.
#        TIMEOUT_S (default 300)
set -euo pipefail
OUT=$1; BIN=$2; SCRIPT=$3; shift 3
HERE=$(cd "$(dirname "$0")" && pwd)
PROFILE=${PROFILE:-$(mktemp -d "$(dirname "$OUT")/profile.XXXXXX")}
case "$PROFILE" in
    "$HOME"/.local/share/PrimeEdit*|"$HOME"/.config/PrimeEdit*|"$HOME") echo "refusing real profile" >&2; exit 2;;
esac
mkdir -p "$PROFILE/home" "$PROFILE/config" "$PROFILE/data" "$PROFILE/cache"
RT=$(mktemp -d /tmp/peb-rt.XXXXXX); chmod 700 "$RT"
: > "$OUT"
T0=$(date +%s%N)
set +e
env -i PATH=/usr/bin:/bin HOME="$PROFILE/home" XDG_CONFIG_HOME="$PROFILE/config" \
    XDG_DATA_HOME="$PROFILE/data" XDG_CACHE_HOME="$PROFILE/cache" XDG_RUNTIME_DIR="$RT" \
    QT_QPA_PLATFORM=offscreen LANG=C.UTF-8 LC_ALL=C.UTF-8 \
    PEB_T0_NS="$T0" PEB_OUT="$OUT" PEB_SCRIPT="$SCRIPT" LD_PRELOAD="$HERE/peb_shim.so" \
    timeout "${TIMEOUT_S:-300}" /usr/bin/time -v -o "$OUT.time" "$BIN" "$@" > "$OUT.log" 2>&1
RC=$?
set -e
rm -rf "$RT"
echo "bin=$BIN rc=$RC profile=$PROFILE"
grep -E 'Maximum resident|Elapsed' "$OUT.time" || true
cat "$OUT"
