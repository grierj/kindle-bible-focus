SRCS = app/main.c app/liturgical.c app/fb.c app/font.c app/db.c app/sync.c app/kindle_input.c app/ui.c

HOST_CC = gcc
HOST_CFLAGS = -O2 -Wall -Wextra -Wno-unused-result $(shell pkg-config --cflags freetype2)
HOST_LIBS = $(shell pkg-config --libs freetype2) -lsqlite3 -lpng -lm

ARM_CC = .toolchain/arm-linux-musleabi-cross/bin/arm-linux-musleabi-gcc
ARM_SYSROOT = .toolchain/arm-sysroot
ARM_CFLAGS = -O2 -Wall -Wextra -Wno-unused-result -DKINDLE_BUILD \
             -I$(ARM_SYSROOT)/include -I$(ARM_SYSROOT)/include/freetype2
ARM_LIBS = $(ARM_SYSROOT)/lib/sqlite3.o $(ARM_SYSROOT)/lib/libfreetype.a -lm -static

.PHONY: all desktop arm preview clean

all: desktop arm

desktop: bible-focus-desktop

bible-focus-desktop: $(SRCS) app/*.h
	$(HOST_CC) $(HOST_CFLAGS) $(SRCS) -o $@ $(HOST_LIBS)

arm: bible-focus-arm

bible-focus-arm: $(SRCS) app/*.h
	$(ARM_CC) $(ARM_CFLAGS) $(SRCS) -o $@ $(ARM_LIBS)
	.toolchain/arm-linux-musleabi-cross/bin/arm-linux-musleabi-strip $@
	ls -lh $@

preview: bible-focus-desktop
	mkdir -p build/preview
	./bible-focus-desktop --db data/broadsheet.db --state build/preview_state.db --test-sync --preview build/preview

clean:
	rm -f bible-focus-desktop bible-focus-arm
	rm -rf build/preview build/preview_state.db*
