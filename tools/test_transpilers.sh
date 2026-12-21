#!/usr/bin/env bash
# Host test for the WASM / Java -> Aether-C transpilers and the AVM JIT.
# Needs python3, javac, and a built abcc+avm in $BIN (default $ROOT/out/bin).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${BIN:-$ROOT/out/bin}"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT

run_both() {  # run both interpreter and JIT and require identical output
    local abc="$1" out="$2" name="$3"
    AETHER_JIT=0 "$BIN/avm" "$abc" > "$T/$name.interp"
    "$BIN/avm" "$abc" > "$T/$name.jit"
    diff -u "$T/$name.interp" "$T/$name.jit"
    cp "$T/$name.interp" "$out"
    echo "--- $name"; cat "$out"
}

# --- WASM ---
for w in add_print mem_global mem_ops globals_ops if_else; do
    [ -f "$ROOT/tools/tests/$w.wasm" ] || python3 "$ROOT/tools/tests/gen_wasm.py" "$ROOT/tools/tests"
    python3 "$ROOT/tools/wasm2a.py" "$ROOT/tools/tests/$w.wasm" -o "$T/$w.a"
    "$BIN/abcc" "$T/$w.a" -o "$T/$w.abc"
    run_both "$T/$w.abc" "$T/$w.out" "wasm-$w"
done

# --- Java ---
for j in Hello Features; do
    javac -d "$T" "$ROOT/tools/tests/$j.java"
    python3 "$ROOT/tools/java2a.py" "$T/$j.class" -o "$T/$j.a"
    "$BIN/abcc" "$T/$j.a" -o "$T/$j.abc"
    run_both "$T/$j.abc" "$T/$j.out" "java-$j"
done
echo "transpilers + JIT: OK"
