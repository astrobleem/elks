CROSS ?= ia16-elf-
CC16 = $(CROSS)gcc
NM16 = $(CROSS)nm
DUMP16 = $(CROSS)objdump
OBJCOPY16 = $(CROSS)objcopy

all: pmd1.kex pmdctl

pmd1.kex: pmd-policy.c ../../../include/pmdmodule.h
	$(CC16) -Os -Wall -Werror -ffreestanding -fno-asynchronous-unwind-tables -mcmodel=small -mtune=i8086 -c $< -o pmd-policy.o
	test -z "$$($(NM16) -u pmd-policy.o)"
	test "$$($(NM16) -n pmd-policy.o | grep ' T ')" = '00000000 T pmd_policy'
	! $(DUMP16) -r pmd-policy.o | grep 'R_386_'
	$(OBJCOPY16) -j .text -O binary pmd-policy.o pmd-policy.bin
	python3 -c 'import struct,pathlib; d=pathlib.Path("pmd-policy.bin").read_bytes(); assert 0 < len(d) <= 768; pathlib.Path("$@").write_bytes(struct.pack("<HHH",0x4d50,1,len(d))+d)'

pmdctl: pmdctl.c ../../../include/pmdmodule.h
	$(CC16) -Os -Wall -Werror -mcmodel=small -melks-libc -mtune=i8086 -I../../../include $< -o $@

.PHONY: all clean
clean:
	rm -f pmd-policy.o pmd-policy.bin pmd1.kex pmdctl
