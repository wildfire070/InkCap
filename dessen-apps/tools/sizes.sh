#!/bin/sh
# What each XPUI app costs: code, read-only data and bss (the heap is in it)
# from the ELF, and the memory it asks the VM for, from its image header.
# Flags any app that asks for more than 64 KB.
cd "$(dirname "$0")/.."
# INSPECT=1: the test builds instead (build/inspect/, `make cargo-inspect`).
# LLVM_BIN: where llvm-size is (the Makefile passes the toolchain's).
# Each app is built into a target dir of its own (build/xpui/<app>/).
if [ -n "$INSPECT" ]; then ELF=build/xpui-inspect BIN=build/inspect
else ELF=build/xpui BIN=build; fi
SIZE=${LLVM_BIN:?run it through make sizes}/llvm-size
printf '%-10s %7s %7s %7s %7s %8s\n' app text rodata bss image asks
for app in ${*:-hello dice lightsout minimal sudoku nook home readstats}; do
  elf=$ELF/$app/riscv32im-unknown-none-elf/release/${app}_xpui bin=$BIN/${app}_xpui.bin
  [ -f "$bin" ] || { echo "$app: $bin missing (make)"; continue; }
  set -- $("$SIZE" -A "$elf" | awk '$1==".text"{t=$2} $1==".rodata"{r=$2} $1==".bss"{b=$2} END{print t, r, b}')
  asks=$(od -An -t u4 -j 4 -N 4 "$bin" | tr -d ' ')
  flag=; [ "$asks" -gt 65536 ] && flag="  over 64 KB by $((asks - 65536))"
  printf '%-10s %7s %7s %7s %7s %8s%s\n' "$app" "$1" "$2" "$3" "$(wc -c < "$bin" | tr -d ' ')" "$asks" "$flag"
done
