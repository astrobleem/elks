#!/bin/sh
# Build the small ELKS guest fixture; the output directory is supplied by the caller.
set -eu
src=$(CDPATH= cd "$(dirname "$0")" && pwd)
headers=$(CDPATH= cd "$src/../../../.." && pwd)/include
cd "${1:?usage: build.sh output-directory}"
ia16-elf-gcc -march=i8086 -Os -Wall -Wextra -ffreestanding \
    -mno-callee-assume-ss-data-segment -I"$headers" \
    -c "$src/module.c" -o native-callback.o
test "$(ia16-elf-nm -n native-callback.o | awk '/ T stateful_entry$/ { print $1 }')" = 00000000
test -z "$(ia16-elf-objdump -r native-callback.o | awk '/R_386_/ { print }')"
ia16-elf-objcopy -O binary -j .text native-callback.o native-callback.bin
ia16-elf-gcc -march=i8086 -I"$headers" -c "$src/header.S" -o native-kmc.o
ia16-elf-objcopy -O binary -j .text native-kmc.o native.kmc
ia16-elf-gcc -march=i8086 -melks-libc -mregparmcall -I"$headers" \
    -Os -Wall -Wextra "$src/check.c" -o cbcheck
