# Optional demo, intentionally not part of default ELKS userspace builds.
CC = ia16-elf-gcc
OBJCOPY = ia16-elf-objcopy
CFLAGS = -I../../include -Os -Wall -Wextra -march=i8086 -melks-libc -mregparmcall

.PHONY: all clean install
all: hello.kmc kmodctl kmodtest vmouse-run

ifeq ($(shell grep -x 'CONFIG_NO_PS2_MOUSE=y' "$(TOPDIR)/.config"),CONFIG_NO_PS2_MOUSE=y)
install: vmaux.kmc
endif
ifeq ($(shell grep -x 'CONFIG_KMOD_DSP=y' "$(TOPDIR)/.config"),CONFIG_KMOD_DSP=y)
install: sb220.kmc
endif
ifeq ($(shell grep -x 'CONFIG_ARCH_PC98=y' "$(TOPDIR)/.config"),CONFIG_ARCH_PC98=y)
install: pc98beep.kmc
endif
install: kmodctl vmouse-run hello.kmc vmkeys.kmc vmpmr.kmc lpt378.kmc lpt278.kmc
	install -d $(DESTDIR)/bin $(DESTDIR)/lib/kmod
	install -m 0755 kmodctl vmouse-run $(DESTDIR)/bin/
	install -m 0644 hello.kmc vmkeys.kmc vmpmr.kmc $(DESTDIR)/lib/kmod/
ifeq ($(shell grep -x 'CONFIG_KMOD_LPT=y' "$(TOPDIR)/.config"),CONFIG_KMOD_LPT=y)
	install -m 0644 lpt378.kmc lpt278.kmc $(DESTDIR)/lib/kmod/
endif
ifeq ($(shell grep -x 'CONFIG_NO_PS2_MOUSE=y' "$(TOPDIR)/.config"),CONFIG_NO_PS2_MOUSE=y)
	install -m 0644 vmaux.kmc $(DESTDIR)/lib/kmod/
endif

ifeq ($(shell grep -x 'CONFIG_KMOD_DSP=y' "$(TOPDIR)/.config"),CONFIG_KMOD_DSP=y)
	install -m 0644 sb220.kmc $(DESTDIR)/lib/kmod/
endif
ifeq ($(shell grep -x 'CONFIG_ARCH_PC98=y' "$(TOPDIR)/.config"),CONFIG_ARCH_PC98=y)
	install -m 0644 pc98beep.kmc $(DESTDIR)/lib/kmod/
endif

pc98beep.o: pc98beep.S ../../include/kmodchar.h
	$(CC) -I../../include -march=i8086 -c -o $@ $<

pc98beep.kmc: pc98beep.o
	$(OBJCOPY) -O binary -j .text $< $@

hello.o: hello.S
	$(CC) -march=i8086 -c -o $@ $<

hello.kmc: hello.o
	$(OBJCOPY) -O binary -j .text $< $@

vmpmr.o vmreplay.o vmkeys.o vmaux.o: %.o: %.S ../../include/kmodchar.h
	$(CC) -I../../include -march=i8086 -c -o $@ $<

lpt378.o lpt278.o: lpt%.o: lpt.S ../../include/kmodchar.h
	$(CC) -I../../include -march=i8086 -DLPT_BASE=0x$* -c -o $@ $<

vmpmr.kmc vmreplay.kmc vmkeys.kmc vmaux.kmc lpt378.kmc lpt278.kmc: %.kmc: %.o
	$(OBJCOPY) -O binary -j .text $< $@

kmodctl: kmodctl.c ../../include/kmodchar.h
	$(CC) $(CFLAGS) -o $@ $<

modpair: modpair.c ../../include/kmodchar.h
	$(CC) $(CFLAGS) -o $@ $<

kmodtest: kmodtest.c ../../include/kmodchar.h
	$(CC) $(CFLAGS) -o $@ $<

clean:
	$(RM) pc98beep.o pc98beep.kmc vmaux.o vmaux.kmc vmouse-run hello.o hello.kmc kmodctl kmodtest vmpmr.o vmpmr.kmc vmreplay.o vmreplay.kmc vmkeys.o vmkeys.kmc lpt378.o lpt278.o lpt378.kmc lpt278.kmc modpair sb220.kmc sbplaytest sbtransport.o sbtransport.bin sbtransport-header.o

vmouse-run: vmouse-run.c
	$(CC) $(CFLAGS) -o $@ $<

sbtransport.o: sbtransport.c ../../include/kmodchar.h ../../elks/include/arch/audio-sb.h ../../elks/include/arch/ports.h
	$(CC) -I../../include -I../../elks/include -march=i8086 -mregparmcall -Os -fno-toplevel-reorder -ffreestanding -c -o $@ $<
	test "$$(ia16-elf-nm -n $@ | awk '/ T sb_transport$$/ { print $$1 }')" = 00000000

sbtransport.bin: sbtransport.o
	ia16-elf-ld -T ../../elks/elks-raw.ld -o $@ $<
	test "$$(wc -c < $@)" -le 640

sbtransport-header.o: sbtransport-header.S sbtransport.bin ../../include/kmodchar.h
	$(CC) -I../../include -march=i8086 -c -o $@ $<

sb220.kmc: sbtransport-header.o
	$(OBJCOPY) -O binary -j .text $< $@

sbplaytest: sbplaytest.c ../../include/kmodchar.h
	$(CC) $(CFLAGS) -I../../elks/include -o $@ $<
