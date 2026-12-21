#!/usr/bin/env bash
# AArch64 (ARM64) machine-code JIT test: cross-compile abcc/avm/abcasm statically
# for aarch64, run them under qemu-aarch64, and require JIT output == interpreter output.
# Needs: aarch64-linux-gnu-gcc, qemu-aarch64.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
QEMU="${AARCH64_QEMU:-qemu-aarch64}"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT

S="$ROOT/system"
CFLAGS="-static -O2 -Wall -Wextra -Wno-unused-parameter"
"$CC" $CFLAGS -o "$T/avm" "$S/runtime/avm.c" "$S/runtime/abc.c" "$S/runtime/aetrt.c" "$S/runtime/agp_rt.c" "$S/runtime/jit_x64.c" "$S/runtime/jit_arm64.c"
"$CC" $CFLAGS -o "$T/abcc" "$S/runtime/abcc.c" "$S/runtime/abc.c"
"$CC" $CFLAGS -o "$T/abcasm" "$S/runtime/abcasm.c" "$S/runtime/abc.c"

cat > "$T/j1.a" <<'EOF'
int g = 7;
string gs = "G!";
int fib(int n) { if (n < 2) { return n; } return fib(n - 1) + fib(n - 2); }
int add3(int a, int b, int c) { return a * 100 + b * 10 + c; }
int main() {
  int s = 0;
  for (int i = 1; i <= 200; i = i + 1) {
    if (i % 3 == 0) { continue; }
    if (i == 190) { break; }
    s = s + i;
  }
  g = g + 35;
  int arr[10];
  int k = 0;
  while (k < 10) { arr[k] = k * k; k = k + 1; }
  int x = 0; int y = 0;
  while (x < 5) { if (x == 2) { y = y + arr[x]; } else { y = y + x; } x = x + 1; }
  print(s + fib(15) + add3(4, 5, 6) + g + y);
  print(gs + "ok");
  print((12 & 10) | (1 << 6));
  print((12 ^ 10) + (-17 / 5) * 100 + (-17 % 5));
  print(9 / 0); print(9 % 0);
  print(3 < 5); print(3 <= 3); print(5 > 9); print(9 >= 9); print(3 == 4); print(3 != 4);
  print(!0); print(!5);
  return 0;
}
EOF
cat > "$T/ops.aba" <<'EOF'
.func main 2 0
push 12
push 10
band
calln 1
pop
push 6
push 3
bxor
calln 1
pop
push 5
bnot
calln 1
pop
push 7
dup
add
calln 1
pop
push 5
push 3
shl
calln 1
pop
push -16
push 2
shr
calln 1
pop
push 4
newarr
store 0
load 0
push 2
push 99
astore
load 0
push 2
aload
calln 1
pop
load 0
alen
calln 1
pop
push 2
lnot
calln 1
pop
halt
.end
EOF
"$QEMU" "$T/abcc" "$T/j1.a" -o "$T/j1.abc"
AETHER_JIT=0 "$QEMU" "$T/avm" "$T/j1.abc" > "$T/j1.interp"
"$QEMU" "$T/avm" "$T/j1.abc" > "$T/j1.jit"
diff -u "$T/j1.interp" "$T/j1.jit"
"$QEMU" "$T/abcasm" "$T/ops.aba" -o "$T/ops.abc"
AETHER_JIT=0 "$QEMU" "$T/avm" "$T/ops.abc" > "$T/ops.interp"
"$QEMU" "$T/avm" "$T/ops.abc" > "$T/ops.jit"
diff -u "$T/ops.interp" "$T/ops.jit"

# Also check transpiled-bytecode paths on arm64 (Java/WASM -> .a -> .abc -> JIT)
if [ -f "$ROOT/tools/tests/Features.java" ] && command -v javac >/dev/null 2>&1; then
    javac -d "$T" "$ROOT/tools/tests/Features.java"
    python3 "$ROOT/tools/java2a.py" "$T/Features.class" -o "$T/Features.a"
    "$QEMU" "$T/abcc" "$T/Features.a" -o "$T/Features.abc"
    AETHER_JIT=0 "$QEMU" "$T/avm" "$T/Features.abc" > "$T/F.interp"
    "$QEMU" "$T/avm" "$T/Features.abc" > "$T/F.jit"
    diff -u "$T/F.interp" "$T/F.jit"
fi
cat "$T/j1.jit"
echo "ARM64 JIT: OK (interpreter == machine-code JIT under qemu-aarch64)"
