#!/usr/bin/env bash
set -euo pipefail

# Runs one gsc-tool binary over the local corpus (data/, gitignored) and collects
# everything it writes in a single tree, one directory per corpus entry. Run it once
# with the old binary and once with the new one, then compare with diff -r.
#
#   scripts/reference.sh <gsc-tool binary> <output dir> [mode...]
#
# Modes default to parse, decomp and comp. 'roundtrip' and 'recompile' are asked for by name. Each run also leaves a <mode>.log with
# the tool's own output, so two trees disagree when the set of failing files does.

if [ $# -lt 2 ]; then
  echo "usage: $0 <gsc-tool binary> <output dir> [mode...]" >&2
  exit 2
fi

REPO_ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
TOOL=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
mkdir -p "$2"
OUT=$(cd "$2" && pwd)
shift 2

if [ $# -gt 0 ]; then
  MODES=" $* "
else
  MODES=" parse decomp comp "
fi

# mode, game, system, corpus directory below data/
run() {
  local mode=$1 game=$2 system=$3 input="$REPO_ROOT/data/$4"

  case "$MODES" in *" $mode "*) ;; *) return 0 ;; esac
  [ -d "$input" ] || return 0

  local dir="$OUT/$(basename "$4")"
  mkdir -p "$dir"
  echo "$mode $4"
  (cd "$dir" && "$TOOL" -m "$mode" -g "$game" -s "$system" -w "$input" "$input" > "$mode.log" 2>&1) || true
}

# 'roundtrip' disassembles a corpus entry and assembles what came out. The text
# in between is each build's own, so what two trees are compared on is the binary.
roundtrip() {
  local game=$1 system=$2 input="$REPO_ROOT/data/$3"

  case "$MODES" in *" roundtrip "*) ;; *) return 0 ;; esac
  [ -d "$input" ] || return 0

  local dir="$OUT/$(basename "$3")"
  mkdir -p "$dir"
  echo "roundtrip $3"
  (cd "$dir" && "$TOOL" -m disasm -g "$game" -s "$system" "$input" > disasm.log 2>&1) || true
  [ -d "$dir/disassembled/$game" ] || return 0
  (cd "$dir" && "$TOOL" -m asm -g "$game" -s "$system" "$dir/disassembled/$game" > asm.log 2>&1) || true
}

# 'recompile' compiles what 'decomp' wrote for a corpus entry, into a directory of its
# own. There is original source for two games only, and this is what puts the compiler
# of every other one to work.
recompile() {
  local game=$1 system=$2 dir="$OUT/$(basename "$3")"
  case "$MODES" in *" recompile "*) ;; *) return 0 ;; esac
  [ -d "$dir/decompiled/$game" ] || return 0
  mkdir -p "$dir/recompiled"
  echo "recompile $3"
  (cd "$dir/recompiled" && "$TOOL" -m comp -g "$game" -s "$system" -w "$dir/decompiled/$game" "$dir/decompiled/$game" > comp.log 2>&1) || true
}

run parse iw5 pc raw/iw5
run parse t7 pc raw/t7

run comp iw5 pc raw/iw5
run comp t7 pc raw/t7

roundtrip iw5 pc bin/iw5
roundtrip iw5 xb2 bin/iw5_360
roundtrip iw6 pc bin/iw6
roundtrip iw6 ps3 bin/iw6_ps3
roundtrip iw7 pc bin/iw7
roundtrip iw8 pc bin/iw8
roundtrip iw9 pc bin/iw9
roundtrip s1 pc bin/s1
roundtrip s1 ps3 bin/s1_ps3
roundtrip s2 pc bin/s2
roundtrip s4 pc bin/s4
roundtrip h1 pc bin/h1
roundtrip h2 pc bin/h2
roundtrip t6 pc bin/t6
roundtrip t6 ps3 bin/t6_ps3
roundtrip t7 pc bin/t7

run decomp iw5 pc bin/iw5
run decomp iw5 xb2 bin/iw5_360
run decomp iw6 pc bin/iw6
run decomp iw6 ps3 bin/iw6_ps3
run decomp iw7 pc bin/iw7
run decomp iw8 pc bin/iw8
run decomp iw9 pc bin/iw9
run decomp s1 pc bin/s1
run decomp s1 ps3 bin/s1_ps3
run decomp s2 pc bin/s2
run decomp s4 pc bin/s4
run decomp h1 pc bin/h1
run decomp h2 pc bin/h2
run decomp t6 pc bin/t6
run decomp t6 ps3 bin/t6_ps3
run decomp t7 pc bin/t7

recompile iw5 pc bin/iw5
recompile iw5 xb2 bin/iw5_360
recompile iw6 pc bin/iw6
recompile iw6 ps3 bin/iw6_ps3
recompile iw7 pc bin/iw7
recompile iw8 pc bin/iw8
recompile iw9 pc bin/iw9
recompile s1 pc bin/s1
recompile s1 ps3 bin/s1_ps3
recompile s2 pc bin/s2
recompile s4 pc bin/s4
recompile h1 pc bin/h1
recompile h2 pc bin/h2
recompile t6 pc bin/t6
recompile t6 ps3 bin/t6_ps3
recompile t7 pc bin/t7
