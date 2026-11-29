#!/bin/bash
# Runs a command with a scratch HOME and XDG dirs under <scratch-dir>, offscreen,
# so receipt drivers never see the real profile (spec
# 2026-11-28-scintilla-migration.md section 10). Creates <scratch-dir>/run
# (0700) and <scratch-dir>/work. Used by the P1.11/P1.12 strace receipts; see
# p111_direct_write_driver.cpp and sync_failure_driver.cpp.
#
#   tests/regression/tools/scratch_env.sh <scratch-dir> <command> [args...]
set -euo pipefail
if [ $# -lt 2 ]; then
    echo "usage: scratch_env.sh <scratch-dir> <command> [args...]" >&2
    exit 2
fi
H=$(mkdir -p "$1" && cd "$1" && pwd)
shift
mkdir -p "$H/run" "$H/work"
chmod 700 "$H/run"
export QT_QPA_PLATFORM=offscreen HOME="$H" XDG_CONFIG_HOME="$H/.config" \
    XDG_DATA_HOME="$H/.local/share" XDG_CACHE_HOME="$H/.cache" XDG_RUNTIME_DIR="$H/run"
exec "$@"
