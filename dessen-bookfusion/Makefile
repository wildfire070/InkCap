# BookFusion for CrossPoint: dessen apps ported from KatiePoint.
#
#   make                 build every app into build/<app>.bin
#   make sd              stage build/sd/plugins/<app>/ (copy into /plugins/ on the card)
#   make shots           desktop screenshots into build/shots/
#
# Needs a dessen checkout (DESSEN) for the SDK and the desktop runner, and an
# RV32 GCC (PlatformIO's toolchain-riscv32-esp works).
DESSEN ?= ../dessen
RISCV ?= $(HOME)/.platformio/tools/toolchain-riscv32-esp/bin/riscv32-esp-elf-
MARCH ?= rv32im
APPFLAGS = -march=$(MARCH) -mabi=ilp32 -Os -ffreestanding -nostdlib -mno-relax \
           -fno-tree-loop-distribute-patterns -Wall -Wextra -Icommon -I$(DESSEN)/sdk -T $(DESSEN)/sdk/app.ld \
           -Wl,--no-warn-rwx-segments
APPS = bfsync readingnow groups
RUNNER = $(DESSEN)/build/dessen

# What these leave free is Wi-Fi's: they ask for their own size and some stack.
# Compressed, for the same reason: that takes a firmware built with DVM_RVC=1.
# BookFusion is two programs in one folder, bfsync.c (app.bin) and sync.c.
build/bfsync.bin build/sync.bin: MARCH = rv32imc
build/bfsync.bin: APPFLAGS += -msave-restore -Wl,--defsym=APP_STACK=6144
build/sync.bin: APPFLAGS += -msave-restore -Wl,--defsym=APP_STACK=4096

all: $(APPS:%=build/%.bin) build/sync.bin

BUILD = $(RISCV)gcc $(APPFLAGS) $(DESSEN)/sdk/crt0.S $(DESSEN)/sdk/rt.c
HEADERS = $(wildcard */*.h) $(DESSEN)/sdk/crt0.S $(DESSEN)/sdk/rt.c
build/%.bin: %/*.c $(HEADERS)
	@mkdir -p build
	$(BUILD) $*/$*.c -lgcc -o build/$*.elf
	$(RISCV)objcopy -O binary build/$*.elf $@
	@$(RISCV)size build/$*.elf
build/sync.bin: bfsync/sync.c $(HEADERS)
	@mkdir -p build
	$(BUILD) $< -lgcc -o build/sync.elf
	$(RISCV)objcopy -O binary build/sync.elf $@
	@$(RISCV)size build/sync.elf

sd: all
	@for a in $(APPS); do mkdir -p build/sd/plugins/$$a; \
	  cp build/$$a.bin build/sd/plugins/$$a/app.bin; \
	  cp $$a/manifest.json $$a/README.md build/sd/plugins/$$a/; done
	cp build/sync.bin $(wildcard bfsync/plugin.js) build/sd/plugins/bfsync/
	@echo staged build/sd/plugins/

# Screenshots: portrait and landscape, buttons board with PSRAM (fake covers),
# a C3-style board without PSRAM (no covers), and an empty shelf.
# Keys: n/p = Down/Up, c = Confirm (see dessen docs/building.md).
FULL = DESSEN_FS_ROOT=$(CURDIR)/fixtures/full DESSEN_HINTS=1
LIBRARY = DESSEN_FS_ROOT=$(CURDIR)/fixtures/library DESSEN_HINTS=1
shots: all
	@mkdir -p build/shots
	echo "" | $(FULL) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-portrait.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "<n" | $(FULL) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-nopsram.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "p" | $(FULL) DESSEN_SCREEN=528x792 DESSEN_SNAPSHOT=build/shots/readingnow-x3.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "" | $(FULL) DESSEN_PSRAM=1 DESSEN_COVERS=1 DESSEN_SCREEN=800x480 DESSEN_SNAPSHOT=build/shots/readingnow-landscape.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-empty.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "pppppppp" | $(LIBRARY) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/readingnow-lines.png $(RUNNER) build/readingnow.bin >/dev/null
	echo "" | $(LIBRARY) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/groups-authors.png $(RUNNER) build/groups.bin >/dev/null
	@mkdir -p fixtures/library/app
	printf s > fixtures/library/app/open.txt; echo "nnc" | $(LIBRARY) DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/groups-series.png $(RUNNER) build/groups.bin >/dev/null
	echo "" | DESSEN_FS_ROOT=$(CURDIR)/fixtures/empty DESSEN_SCREEN=480x800 DESSEN_SNAPSHOT=build/shots/groups-empty.png $(RUNNER) build/groups.bin >/dev/null
	@ls build/shots

clean:
	rm -rf build

# BookFusion against a made-up card and server, with every request logged.
build/test-%.bin: bfsync/%.c tests/log_requests.h $(HEADERS)
	@mkdir -p build
	$(BUILD) -march=rv32imc -msave-restore -Wl,--defsym=APP_STACK=$(STACK) -Wl,--defsym=APP_MEM=0x20000 -DLOG_REQUESTS -DSTACK=$(STACK) $< -lgcc -o build/test-$*.elf
	$(RISCV)objcopy -O binary build/test-$*.elf $@
build/test-bfsync.bin: STACK = 6144
build/test-sync.bin: STACK = 4096
test: build/test-bfsync.bin build/test-sync.bin
	python3 tests/test_bfsync.py $(RUNNER)-rvc build/test-bfsync.bin build/test-sync.bin build/test build/shots/bfsync
.PHONY: all sd shots clean test
