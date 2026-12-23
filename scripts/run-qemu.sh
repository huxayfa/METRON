#!/usr/bin/env bash
# Run a METRON RISC-V ELF under qemu-system-riscv32 (virt machine).
#
# Usage: scripts/run-qemu.sh <elf> [timeout-seconds]
# Env:   QEMU_RISCV32  qemu binary (default: qemu-system-riscv32)
#
# The guest exits through the SiFive test finisher. QEMU always exits
# with status 0 on guest shutdown, so success is determined from the
# guest output: a line containing "TARGET ...: PASS" means success,
# "FAIL" means failure. 124 = timeout.
set -u

ELF=${1:?usage: run-qemu.sh <elf> [timeout-seconds]}
TIMEOUT=${2:-20}
QEMU=${QEMU_RISCV32:-qemu-system-riscv32}
OUT=$(mktemp)

timeout "$TIMEOUT" "$QEMU" \
    -M virt -m 128M -nographic -bios none \
    -kernel "$ELF" >"$OUT" 2>&1
rc=$?

cat "$OUT"
if grep -q 'FAIL' "$OUT"; then
    rm -f "$OUT"
    exit 1
fi
if grep -q 'PASS' "$OUT"; then
    rm -f "$OUT"
    exit 0
fi
rm -f "$OUT"
if [ "$rc" -eq 124 ]; then
    echo "QEMU TIMEOUT after ${TIMEOUT}s: $ELF" >&2
fi
exit "$rc"
