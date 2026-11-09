#!/usr/bin/env bash
# The FPU trap handler (src/platform/fpu_ieee.c) runs while the interrupted
# program's values are live in the FPU registers. It must not use the FPU
# itself, apart from reload_fprs()'s ldc1 instructions (fpu_ieee_init, which
# is not part of the handler, reads and writes FCR31). Fails if the compiled
# object contains any other COP1 instruction, or if the disassembly fails.
set -euo pipefail
obj="$1"
objdump="${N64_INST:-/opt/libdragon}/bin/mips64-elf-objdump"
listing="$("$objdump" -d "$obj")"
[ -n "$listing" ] || { echo "FAIL: no disassembly of $obj" >&2; exit 1; }
functions=$(printf '%s\n' "$listing" | grep -c '^[0-9a-f]* <.*>:$' || true)
[ "$functions" -gt 0 ] || { echo "FAIL: no functions in $obj" >&2; exit 1; }
bad=$(printf '%s\n' "$listing" | awk '
  /^[0-9a-f]+ <.*>:$/ { fn = $2; next }
  /\t(add|sub|mul|div|sqrt|abs|mov|neg|cvt|trunc|round|ceil|floor|c\.[a-z]+)\.(s|d|w|l)[ \t]/ { print fn ": " $0; next }
  /\t(lwc1|swc1|sdc1|mtc1|mfc1|dmtc1|dmfc1)[ \t]/ { print fn ": " $0; next }
  /\t(ctc1|cfc1)[ \t]/ { if (fn != "<fpu_ieee_init>:") print fn ": " $0; next }
  /\tldc1[ \t]/ { if (fn != "<reload_fprs>:") print fn ": " $0; next }
')
if [ -n "$bad" ]; then
  echo "FAIL: FPU instructions in $obj outside reload_fprs / fpu_ieee_init:" >&2
  echo "$bad" >&2
  exit 1
fi
ldc1=$(printf '%s\n' "$listing" | grep -c $'\tldc1' || true)
[ "$ldc1" -eq 32 ] || { echo "FAIL: expected 32 ldc1 in reload_fprs, found $ldc1" >&2; exit 1; }
echo "PASS: $obj ($functions functions) uses the FPU only in reload_fprs (32 ldc1) and fpu_ieee_init"
