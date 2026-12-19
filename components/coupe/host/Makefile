Z80 := ../../../../esp32emu/components/z80
DEBUGGER := ../../../../esp32emu/components/emudbg
CPPFLAGS += -DCONFIG_Z80_CONTENTION=1 -I../include -I$(Z80)/include -I$(DEBUGGER)/include
CFLAGS ?= -O2 -g -Wall -Wextra

.PHONY: all
all: build/coupe_host

# The debugger too (COUPE_DEBUG=<port>), as the other machines' host builds
build/coupe_host: host_main.c ../coupe.c ../floppy.c ../sound.c $(Z80)/z80.c $(Z80)/z80_dbg.c \
                  $(DEBUGGER)/emudbg.c $(DEBUGGER)/emudbg_posix.c ../include/coupe.h ../floppy.h ../sound.h \
                  ../coupe_lock.h $(DEBUGGER)/include/emudbg.h Makefile
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) $(LDFLAGS) -lpthread -o $@
