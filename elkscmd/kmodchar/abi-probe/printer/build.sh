#!/bin/sh
set -eu
src=$(CDPATH= cd "$(dirname "$0")" && pwd)
headers=$(CDPATH= cd "$src/../../../.." && pwd)/include
cd "${1:?usage: build.sh output-directory}"
for target in direct busy stall; do
    mode=NONE
    case $target in busy) mode=SIMULATE_BUSY;; stall) mode=SIMULATE_STALL;; esac
    ia16-elf-gcc -march=i8086 -Os -Wall -Wextra -ffreestanding \
        -mno-callee-assume-ss-data-segment -I"$headers" -D"$mode" \
        -c "$src/module.c" -o printer.o
    test "$(ia16-elf-nm -n printer.o | awk '/ T lpt_entry$/ { print $1 }')" = 00000000
    test -z "$(ia16-elf-objdump -r printer.o | awk '/R_386_/ { print }')"
    ia16-elf-objcopy -O binary -j .text printer.o printer.bin
    ia16-elf-gcc -march=i8086 -I"$headers" -c "$src/header.S" -o header.o
    ia16-elf-objcopy -O binary -j .text header.o "$target.kmc"
done
ia16-elf-gcc -march=i8086 -melks-libc -mregparmcall -I"$headers" \
    -Os -Wall -Wextra "$src/check.c" -o lpcheck
