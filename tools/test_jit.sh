#!/usr/bin/env bash
# Host test for the AetherRT x86_64 machine-code JIT: builds abcc/avm/abcasm from
# system/ and checks that JIT output matches the interpreter on a set of programs
# (if $BIN already has binaries they are used instead of building).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BIN="${BIN:-$ROOT/out/bin}"
mkdir -p "$BIN"
make -s -C "$ROOT/system" BUILD="$BIN" "$BIN/avm" "$BIN/abcc" "$BIN/abcasm" >/dev/null
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT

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
"$BIN/abcc" "$T/j1.a" -o "$T/j1.abc"
AETHER_JIT=0 "$BIN/avm" "$T/j1.abc" > "$T/j1.interp"
"$BIN/avm" "$T/j1.abc" > "$T/j1.jit"
diff -u "$T/j1.interp" "$T/j1.jit"
"$BIN/abcasm" "$T/ops.aba" -o "$T/ops.abc"
AETHER_JIT=0 "$BIN/avm" "$T/ops.abc" > "$T/ops.interp"
"$BIN/avm" "$T/ops.abc" > "$T/ops.jit"
diff -u "$T/ops.interp" "$T/ops.jit"
cat "$T/j1.jit"
echo "JIT: OK (interpreter == machine-code JIT)"
