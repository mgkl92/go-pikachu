#!/bin/bash
# Run the bulk decompile + demangle pass over the persisted Ghidra project.
#
# Split out of reverse/CODE_MAP.md so the long command line (positional script
# args, no leading '--') is not retyped.  Refuses to run while a Ghidra analysis
# holds the project lock: two headless processes on one project corrupt it, and
# `pkill -f analyzeHeadless` does NOT stop the analysis (that is only the bash
# wrapper; the work happens in `java ... ghidra.Ghidra`).
#
# Usage:
#   bash tools/decompile_all.sh                 # whole library
#   bash tools/decompile_all.sh TK_RoleData     # one class/namespace prefix
#   THREADS=8 bash tools/decompile_all.sh       # more decompiler instances
set -euo pipefail
cd "$(dirname "$0")/.."
REPO=$(cd .. && pwd)

FILTER="${1:-}"
THREADS="${THREADS:-4}"
GHIDRA="${GHIDRA:-$HOME/tools/ghidra_12.1.4_PUBLIC}"
PROJ="$REPO/reverse/ghidra"
OUT="$REPO/reverse/code"
SO="$REPO/reverse/work/libgame_arm64.so"

export JAVA_HOME="${JAVA_HOME:-/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home}"
export GHIDRA_HEADLESS_MAXMEM="${GHIDRA_HEADLESS_MAXMEM:-12G}"

if [ ! -d "$PROJ" ]; then
  echo "no Ghidra project at $PROJ" >&2
  echo "create it first:" >&2
  echo "  $GHIDRA/support/analyzeHeadless $PROJ libgame -import $SO -noanalysis" >&2
  exit 1
fi

# A stale .lock means either a live process or a crashed one; either way, do not
# start a second writer.  The lock file body carries the owning host/user.
if [ -e "$PROJ/libgame.lock" ]; then
  echo "project is locked ($PROJ/libgame.lock) -- an analysis is probably still running:" >&2
  pgrep -fl "[g]hidra.Ghidra" >&2 || true
  echo "wait for it, or stop it with: pkill -9 -f ghidra.Ghidra && rm -f $PROJ/libgame.lock*" >&2
  exit 1
fi

mkdir -p "$OUT"
if [ ! -f "$OUT/symbol_sizes.tsv" ]; then
  python3 tools/elf_symbol_sizes.py "$SO" --out "$OUT/symbol_sizes.tsv"
fi

echo "decompiling filter='${FILTER}' threads=$THREADS -> $OUT"
"$GHIDRA/support/analyzeHeadless" "$PROJ" libgame -process -noanalysis \
  -max-cpu "$THREADS" \
  -scriptPath tools/../ghidra-scripts \
  -postScript DecompileAll.java "$FILTER" 0 "$THREADS" "$OUT" "$OUT/symbol_sizes.tsv"

python3 tools/decompile_index.py --code "$OUT" --out "$OUT"
