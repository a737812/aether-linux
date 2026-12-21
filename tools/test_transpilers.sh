#!/usr/bin/env bash
# Host test for the WASM / Java -> Aether-C transpilers (needs python3, javac, a built abcc+avm in $BIN).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${BIN:-$ROOT/out/bin}"
T="$(mktemp -d)"
python3 "$ROOT/tools/wasm2a.py" "$ROOT/tools/tests/add_print.wasm" -o "$T/w.a"
"$BIN/abcc" "$T/w.a" -o "$T/w.abc"
"$BIN/avm" run "$T/w.abc"
python3 "$ROOT/tools/wasm2a.py" "$ROOT/tools/tests/mem_global.wasm" -o "$T/m.a"
"$BIN/abcc" "$T/m.a" -o "$T/m.abc"
"$BIN/avm" run "$T/m.abc"
javac -d "$T" "$ROOT/tools/tests/Hello.java"
python3 "$ROOT/tools/java2a.py" "$T/Hello.class" -o "$T/j.a"
"$BIN/abcc" "$T/j.a" -o "$T/j.abc"
"$BIN/avm" run "$T/j.abc"
rm -rf "$T"
