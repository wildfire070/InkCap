# dessen apps on XPUI (apps/xpui), each in its own folder with its manifest, its
# settings and its screen and unit tests (apps/xpui/<app>/tests).
#
#   make test     build every app, run its checks, every walk and the unit tests
#
# Three things come from outside this repository, each overridable:
#   - DESSEN (../dessen): a dessen checkout. Its runner, build/dessen, runs the
#     checks' scripted keys and taps and the peaks; `make` builds it there
#     (that needs dessen's toolchain: a C++ compiler, the FreeInk SDK, OpenSSL,
#     zlib). RUNNER=<binary> uses a runner you have instead.
#   - DESSEN_CLI (../dessen-cli, else ../dessen-tooling): the Dessen CLI,
#     whose `dsn test` runs the screen tests on the dessen runtime built into
#     it. DSN=<binary> uses a build of it instead.
#   - Rust 1.100.1 with the riscv32im target and llvm-tools (rustup reads
#     apps/xpui/rust-toolchain.toml). The apps fetch XPUI, its Dessen backend
#     and the dessen SDK from git; .cargo/local.toml.example builds them
#     against local checkouts.
DESSEN ?= ../dessen
RUNNER ?= $(DESSEN)/build/dessen
DESSEN_CLI ?= $(firstword $(wildcard ../dessen-cli ../dessen-tooling) ../dessen-cli)
DSN ?= $(DESSEN_CLI)/target/release/dsn

# The apps, each in apps/xpui/<app> and in the workspace's members.
APPS = dice hello home lightsout minimal nook readstats sudoku
# LOCKED=--locked (CI) builds exactly the commits in the committed lockfiles,
# the ones the goldens were drawn with, and fails if a Cargo.toml changed
# without its lockfile.
LOCKED ?=
CARGO = cargo --quiet --color never
TARGET = riscv32im-unknown-none-elf
# llvm-objcopy, llvm-nm and llvm-size, from the apps' own toolchain.
LLVM_BIN := $(shell cd apps/xpui && echo "$$(rustc --print sysroot)/lib/rustlib/$$(rustc -vV | sed -n 's/^host: //p')/bin")
OBJCOPY = $(LLVM_BIN)/llvm-objcopy
export LLVM_BIN RUNNER

all: $(APPS:%=build/%_xpui.bin)

# The apps, each built from its own folder as `dsn build` builds it, so its
# .cargo/config.toml applies (the inline threshold, a PSRAM app's APP_MEM),
# into a target dir of its own (build/xpui/<app>/), then each image cut out
# of its ELF: the same bytes as `dsn build`'s. The link fails past APP_MEM.
cargo-build:
	@for a in $(APPS); do \
	  (cd apps/xpui/$$a && $(CARGO) build $(LOCKED) --release --target-dir $(CURDIR)/build/xpui/$$a) || exit 1; done
	@if [ -f .cargo/local.toml ]; then echo "note: .cargo/local.toml is in place, so the lockfiles now name local paths: do not commit them (.cargo/local.toml.example says how to undo it)"; fi

$(APPS:%=build/%_xpui.bin): build/%_xpui.bin: cargo-build
	$(OBJCOPY) -O binary build/xpui/$*/$(TARGET)/release/$*_xpui $@

# The test builds of the same apps (build/inspect/), each from its own folder
# too: every XPUI component and what an app draws itself reports what it is
# (each app's own `inspect` feature), dsn_describe, so the scenarios' checks
# can name it. They draw the same pictures; shipped images carry none of it.
# A test build may pass 64 KB: it runs on the desktop, which gives an app
# 1 MB, and never on a device. A second APP_MEM after the one in
# .cargo/config.toml wins.
INSPECT_MEM = --config 'target.$(TARGET).rustflags=["-C","link-arg=--defsym=APP_MEM=131072"]'
cargo-inspect:
	@for a in $(APPS); do \
	  (cd apps/xpui/$$a && $(CARGO) build $(LOCKED) --release --features inspect $(INSPECT_MEM) --target-dir $(CURDIR)/build/xpui-inspect/$$a) || exit 1; done

INSPECT_BINS = $(APPS:%=build/inspect/%_xpui.bin)
$(INSPECT_BINS): build/inspect/%_xpui.bin: cargo-inspect
	@mkdir -p build/inspect
	$(OBJCOPY) -O binary build/xpui-inspect/$*/$(TARGET)/release/$*_xpui $@

# The runner: dessen's build/dessen, built in the dessen checkout unless
# RUNNER names one. Make there rebuilds only what changed.
runner:
	@if [ "$(RUNNER)" = "$(DESSEN)/build/dessen" ]; then \
	  test -f $(DESSEN)/Makefile || { echo "runner: no dessen checkout at $(DESSEN) (pass DESSEN=<path> or RUNNER=<binary>)"; exit 1; }; \
	  $(MAKE) --no-print-directory -C $(DESSEN) build/dessen >/dev/null; fi

# dsn, built in the Dessen CLI checkout unless DSN names one (it compiles the
# dessen runtime from the dessen checkout beside it). Cargo rebuilds only what
# changed.
dsn:
	@if [ "$(DSN)" = "$(DESSEN_CLI)/target/release/dsn" ]; then \
	  test -f $(DESSEN_CLI)/Cargo.toml || { echo "dsn: no Dessen CLI checkout at $(DESSEN_CLI) (pass DESSEN_CLI=<path> or DSN=<binary>)"; exit 1; }; \
	  DESSEN_DIR=$(abspath $(DESSEN)) $(CARGO) build --release $(LOCKED) --manifest-path $(DESSEN_CLI)/Cargo.toml; fi

# Every app on the runner with scripted keys and taps: check-<app> for each
# app in APPS.
check: $(APPS:%=check-%)
	@echo "checks: PASS"

check-hello: build/hello_xpui.bin runner
	printf b | $(RUNNER) build/hello_xpui.bin | grep -q 'Hello from dessen'

check-lightsout: build/lightsout_xpui.bin runner
	printf ncb | $(RUNNER) build/lightsout_xpui.bin | grep -q 'Moves 1'
	@# A tap is one refresh, after the one that shows the screen.
	printf 't100,100;' | DESSEN_BOARD=touch DESSEN_SCREEN=480x800 $(RUNNER) build/lightsout_xpui.bin | awk '/^refresh/{n++} END{exit n != 2}'

check-dice: build/dice_xpui.bin runner
	printf cb | $(RUNNER) build/dice_xpui.bin | grep -q 'Last:  d20='
	@# A tap is one refresh, after the one that shows the screen.
	printf 't100,100;' | DESSEN_BOARD=touch DESSEN_SCREEN=480x800 $(RUNNER) build/dice_xpui.bin | awk '/^refresh/{n++} END{exit n != 2}'

check-sudoku: build/sudoku_xpui.bin runner
	printf ncb | $(RUNNER) build/sudoku_xpui.bin | grep -q 'cells left'

check-nook: build/nook_xpui.bin runner
	printf 't240,400;' | DESSEN_BOARD=touch DESSEN_MANIFEST=apps/xpui/nook/app.json $(RUNNER) build/nook_xpui.bin | grep -q '[01] of 7 plants'
	@# ? opens the help page; its back arrow returns to the game.
	printf 't448,32;t30,32;' | DESSEN_BOARD=touch DESSEN_SCREEN=480x800 $(RUNNER) build/nook_xpui.bin | awk '/How to Play/{h=1} h&&/ plants$$/{ok=1} END{exit !ok}'

check-minimal: build/minimal_xpui.bin runner
	printf c | $(RUNNER) build/minimal_xpui.bin | grep -q 'launch reader /books/dune.epub'
	printf nnnc | $(RUNNER) build/minimal_xpui.bin | grep -q 'launch app /plugins/dice/app.bin'
	printf b | $(RUNNER) build/minimal_xpui.bin | grep -q 'Library'

check-home: build/home_xpui.bin runner
	printf c | $(RUNNER) build/home_xpui.bin | grep -q 'launch reader /books/dune.epub'
	printf nc | $(RUNNER) build/home_xpui.bin | grep -q 'launch reader /books/hyperion.epub'
	printf nnc | $(RUNNER) build/home_xpui.bin | grep -q 'launch reader /books/neuromancer.epub'
	$(RUNNER) build/home_xpui.bin </dev/null | grep -q '37%'

check-readstats: build/readstats_xpui.bin runner
	@# readstats: the cards from a generated session log (apps/xpui/readstats/tools/readstats_fixture.py),
	@# the empty state, an import from CrossPoint Sync, and launching from the
	@# book card and an app icon.
	@fs=$$(mktemp -d); python3 apps/xpui/readstats/tools/readstats_fixture.py $$fs; \
	  out=$$(printf nnbb | DESSEN_FS_ROOT=$$fs $(RUNNER) build/readstats_xpui.bin); rc=$$?; rm -rf $$fs; \
	  test $$rc -eq 0 || { echo "readstats: exit $$rc"; exit 1; }; \
	  for want in ' 30m$$' ' 45m$$' ' 2 days$$' ' 5h 45m$$' ' 32$$' ' 5h 30m$$' ' Dune$$' ' The "Left" Hand$$' ' 1\.6$$' ' Continue reading$$' ' Settings$$'; do \
	    echo "$$out" | grep -q -- "$$want" || { echo "readstats: missing '$$want'"; echo "$$out"; exit 1; }; done; \
	  empty=$$(mktemp -d); printf b | DESSEN_FS_ROOT=$$empty $(RUNNER) build/readstats_xpui.bin | grep -q 'No reading sessions yet'; rc=$$?; \
	  rm -rf $$empty; test $$rc -eq 0 || { echo "readstats: no empty state"; exit 1; }
	@# Import: an empty reader with a sync account downloads its history (fixture server: sync.test).
	@fs=$$(mktemp -d); net=$$(mktemp -d); api=$$net/sync.test/api/v1/stats/sessions; \
	  mkdir -p $$fs/.crosspoint $$api; \
	  printf '{"username":"reader","password_obf":"","serverUrl":"https://sync.test/"}' > $$fs/.crosspoint/koreader.json; \
	  tz=$$(python3 -c 'import time; print(-time.localtime().tm_gmtoff // 60)'); \
	  printf '{"path":"/api/v1/stats/sessions/export?export_token=t","sessions":32}' > "$$api/export-link%3Ftz=$$tz"; \
	  python3 apps/xpui/readstats/tools/readstats_fixture.py $$net; mv $$net/.crosspoint/reading_sessions.jsonl "$$api/export%3Fexport_token=t"; \
	  out=$$(printf 'csecret\nb' | DESSEN_FS_ROOT=$$fs DESSEN_NET_ROOT=$$net $(RUNNER) build/readstats_xpui.bin); \
	  test -s $$fs/.crosspoint/reading_sessions.jsonl; rc=$$?; rm -rf $$fs $$net; \
	  echo "$$out" | grep -q 'Import from CrossPoint Sync' && echo "$$out" | grep -q -- ' 5h 45m$$' && test $$rc -eq 0 \
	    || { echo "readstats: import failed"; echo "$$out"; exit 1; }
	printf c | $(RUNNER) build/readstats_xpui.bin | grep -q 'launch reader /books/dune.epub'
	printf nnc | $(RUNNER) build/readstats_xpui.bin | grep -q 'launch home 0'

# The screen tests (tests/xpui/README.md): each app's walks,
# apps/xpui/<app>/tests/<app>_xpui.scenarios, run from the app's folder, whose
# dsn.toml names the golden sizes, on its test build here (build/inspect/), by
# dsn's dessen runtime with FreeInk's fonts and checked against the screen
# standards the app declares; at each golden size also compared with its
# committed picture and element positions in tests/golden/ (1 px of
# tolerance), the other sizes' pictures left in the app's build/screens/ for a
# look. After a deliberate change, look at the app's build/screen-diffs/, then
# `make bless APP=<app>`. `make standards` lists what each app still breaks of
# the screen standards.
# APP=nook runs (or blesses) one app's walks only; SIZES=480x800 one size.
SCREEN_APPS = $(or $(APP),$(APPS))
# dsn by its absolute path, as the walks run from each app's folder (a bare
# name is looked up on PATH).
DSN_BIN = $(if $(findstring /,$(DSN)),$(abspath $(DSN)),$(DSN))
# $(call SCREEN_TEST,<flags>): every app's walks, all run even after a failure.
SCREEN_TEST = rc=0; for a in $(SCREEN_APPS); do echo "$$a:"; \
	  (cd apps/xpui/$$a && $(DSN_BIN) test $(1) $(if $(SIZES),--sizes $(SIZES)) \
	    $(CURDIR)/build/inspect/$${a}_xpui.bin tests/$${a}_xpui.scenarios) || rc=1; done; exit $$rc
screens: $(INSPECT_BINS) dsn
	@$(call SCREEN_TEST)
bless: $(INSPECT_BINS) dsn
	@$(call SCREEN_TEST,--update)
standards: $(INSPECT_BINS) dsn
	@$(call SCREEN_TEST,--standards)
# What the scenarios' checks name of what each screen reports (dsn_describe),
# per screen and per app (tests/xpui/README.md, "Checks").
coverage: $(INSPECT_BINS) dsn
	@$(call SCREEN_TEST,--coverage)

# The apps' pure logic, unit-tested on the host: the workspace in tests/xpui/unit
# runs each app's own crate, apps/xpui/<app>/tests/unit.
unit:
	cd tests/xpui/unit && $(CARGO) test $(LOCKED) --target-dir ../../../build/xpui-unit

# Rust style and lints (rustfmt.toml): `make fmt` formats both workspaces,
# `make lint` checks them and runs clippy, with no warnings (CI runs the same).
fmt:
	cd apps/xpui && cargo fmt
	cd tests/xpui/unit && cargo fmt

lint:
	cd apps/xpui && cargo fmt --check
	cd tests/xpui/unit && cargo fmt --check
	cd apps/xpui && cargo clippy --quiet --color never $(LOCKED) --release --target-dir ../../build/xpui-lint -- -D warnings
	cd tests/xpui/unit && cargo clippy --quiet --color never $(LOCKED) --all-targets --target-dir ../../../build/xpui-unit -- -D warnings
	@echo "lint: PASS"

test: check screens unit
	@echo "dessen-apps: PASS"

# What each app costs in code, data and memory (flags any over 64 KB), and the
# heap and stack peaks its heap!/stack! are sized from.
sizes: $(APPS:%=build/%_xpui.bin)
	@tools/sizes.sh $(APPS)
peaks: $(APPS:%=build/%_xpui.bin) runner
	@APPS="$(APPS)" tools/peaks.sh

# Plugin folders ready to copy into /plugins on the SD card.
sd: $(APPS:%=build/%_xpui.bin)
	@for a in $(APPS); do p=build/sd/plugins/$${a}_xpui; mkdir -p $$p && cp build/$${a}_xpui.bin $$p/app.bin \
	  && cp apps/xpui/$$a/app.json $$p/manifest.json \
	  && { [ ! -f apps/xpui/$$a/$${a}_xpui.png ] || cp apps/xpui/$$a/$${a}_xpui.png $$p/; }; done; ls build/sd/plugins

clean:
	rm -rf build

.PHONY: all cargo-build cargo-inspect runner dsn check $(APPS:%=check-%) screens bless standards coverage unit fmt lint test sizes peaks sd clean
