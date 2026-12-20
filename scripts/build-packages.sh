#!/usr/bin/env bash
# Build the example packages: .asp (software) and .axp (applications: bytecode + native)
# and produce the offline repository index.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${OUT:-$ROOT/out}"
BIN="$OUT/bin"
REPO="$OUT/repo"
TMP="$OUT/.pkgtmp"
mkdir -p "$REPO"
rm -rf "$TMP"; mkdir -p "$TMP"

# ---- hello.axp (bytecode) ----
mkdir -p "$TMP/hello/code"
cp "$ROOT/packages/hello/aether.appinfo" "$TMP/hello/"
"$BIN/abcc" "$ROOT/packages/hello/app.a" -o "$TMP/hello/code/app.abc"
"$BIN/aet" build "$TMP/hello" -o "$REPO/hello.axp"

# ---- fib.axp (bytecode) ----
mkdir -p "$TMP/fib/code"
cp "$ROOT/packages/fib/aether.appinfo" "$TMP/fib/"
"$BIN/abcc" "$ROOT/packages/fib/app.a" -o "$TMP/fib/code/app.abc"
"$BIN/aet" build "$TMP/fib" -o "$REPO/fib.axp"

# ---- counter.axp (bytecode, GUI toolkit demo) ----
mkdir -p "$TMP/counter/code"
cp "$ROOT/packages/counter/aether.appinfo" "$TMP/counter/"
"$BIN/abcc" "$ROOT/packages/counter/app.a" -o "$TMP/counter/code/app.abc"
"$BIN/aet" build "$TMP/counter" -o "$REPO/counter.axp"

# ---- native-hello.axp (native ELF) ----
mkdir -p "$TMP/nativehello/code"
cp "$ROOT/packages/native-hello/aether.appinfo" "$TMP/nativehello/"
gcc -O2 -Wall -o "$TMP/nativehello/code/app" \
  "$ROOT/packages/native-hello/main.c" "$ROOT/system/common/agp_client.c"
"$BIN/aet" build "$TMP/nativehello" -o "$REPO/native-hello.axp"

# ---- aether-welcome.asp (software package) ----
"$BIN/aet" build "$ROOT/packages/aether-welcome" -o "$REPO/aether-welcome.asp"

# ---- offline repository index ----
idx_line() { # name kind version desc file
  local sum
  sum=$(sha256sum "$REPO/$5" | awk '{print $1}')
  echo "$1|$2|$3|$4|$5|$sum"
}
{
  idx_line hello application 1.0.0 "Hello from Aether bytecode (bytecode app)" hello.axp
  idx_line fib application 1.0.0 "Fibonacci numbers via AetherRT bytecode" fib.axp
  idx_line counter application 1.0.0 "GUI toolkit demo: gui_button + gui_click_hit" counter.axp
  idx_line native-hello application 1.0.0 "Native ELF application with AGP window" native-hello.axp
  idx_line aether-welcome software 1.0.0 "Aether Linux welcome command-line tool" aether-welcome.asp
} > "$REPO/index.txt"

# quick host-side verification: bytecode app runs under avm (no GUI -> graceful message)
"$BIN/avm" run "$TMP/hello/code/app.abc" >/dev/null 2>&1 || true
echo "[packages] built:"
ls -la "$REPO"
rm -rf "$TMP"
