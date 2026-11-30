#!/usr/bin/env bash
#2412700
set -euo pipefail
repo=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
rev=${1:?usage: bash probe.sh REV eager|cow}
case ${2:-} in
    eager) defs='-DTASK_A_EAGER -DLAB5_COW=0' ;;
    cow) defs= ;;
    *) exit 2 ;;
esac
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
git -C "$repo" archive "$rev" code | tar -xf - -C "$scratch"
cd "$scratch/code"
mkdir probe
cp "$repo/report/records/task-a/probe.c" probe/
# Use the real kernel except for the unavailable C2 syscall translation unit.
# Link wrappers start the probe before scheduling and intercept its final ecall.
make -j4 "DEFS=$defs" \
    'KSRCDIR=kern/init kern/libs kern/debug kern/driver kern/trap kern/mm kern/sync kern/fs kern/process kern/schedule probe' \
    'LDFLAGS=-m elf64lriscv -nostdlib --gc-sections --wrap=cpu_idle --wrap=trap'
timeout "${TASK_A_TIMEOUT:-30}" "${QEMU:-qemu-system-riscv64}" \
    -machine virt -smp 1 -m 128M -nographic -bios default \
    -device loader,file=bin/ucore.img,addr=0x80200000 </dev/null | tee serial.log
rg -q '^task A kernel probe pass\.' serial.log
