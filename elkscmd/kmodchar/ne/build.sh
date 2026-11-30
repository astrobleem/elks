#!/bin/sh
set -eu
src=$(CDPATH= cd "$(dirname "$0")" && pwd)
top=$(CDPATH= cd "$src/../../.." && pwd)
cd "${1:?usage: build.sh output-directory}"
ia16-elf-gcc -march=i8086 -c "$src/fixture.S" -o fixture.o
ia16-elf-objcopy -O binary -j .provider fixture.o provider.bin
ia16-elf-objcopy -O binary -j .consumer fixture.o consumer.bin
python3 "$src/fixture.py"
flags="-march=i8086 -melks-libc -mregparmcall -Os -Wall -Wextra"
ia16-elf-gcc $flags -mno-callee-assume-ss-data-segment -c "$src/service.c" -o ne-service.o
ia16-elf-gcc $flags -I"$top/include" "$top/elks/lib/ne-loader.c" "$src/check.c" "$src/call.S" ne-service.o -o necheck
ia16-elf-gcc $flags -I"$top/include" "$src/kcheck.c" -o knecheck
ia16-elf-gcc $flags -I"$top/include" "$top/elks/lib/ne-loader.c" "$src/knedll.c" -o knedll
ia16-elf-gcc $flags -I"$top/include" "$src/lptcheck.c" -o lpnecheck
ia16-elf-gcc $flags -I"$top/include" "$src/stagecheck.c" -o nestage
