# Tests for the XPUI apps

The safety net for changing how `apps/xpui` draws its screens, above all for
moving them to a new XPUI core: the screens must come out where they were,
whatever draws them. Two layers, both part of `make test`:

| Layer | What it holds still | Where |
| --- | --- | --- |
| **Screen tests** | Every screen's picture and where each text and button is, at the golden sizes; the screen standards and the rules every screen keeps, at every size | each app's `tests/<app>_xpui.scenarios`, `tests/golden/`, `tests/fixtures/`, [`dsn test`](https://github.com/Free-Ink/dessen-cli) |
| **Unit tests** | The logic under the screens: the reading log, the clock, puzzles, dice, menus, the recents shelf | each app's `tests/unit/`, run by the host workspace here, `unit/` |

Each app keeps its tests in its own folder, `apps/xpui/<app>/tests/`, as
`dsn new` lays an app out, so `dsn test` and `dsn check` work there and an app
can leave this repository with them. This folder holds this guide and the
host workspace that runs every app's unit tests.

## Testing a new XPUI app (checklist)

Every XPUI app ships with screen tests, and with unit tests if it has logic
that draws nothing. An app is not done until all of this is in and
`make test` passes. The same list is in `AGENTS.md` for agents.

1. **Build it into the suite.** Add the app to `APPS` in the `Makefile`
   and to the workspace in `apps/xpui/Cargo.toml`, so `make` builds
   `build/<app>_xpui.bin`.
2. **Write `apps/xpui/<app>/tests/<app>_xpui.scenarios`.** Copy nook's, the
   reference, and set `app = <app>_xpui` (plus `manifest = app.json` if the app has
   `requires`, and `board = touch` if it is touch-only).
3. **Add a walk for every screen and state** a user can reach:
   - the first screen, on each board that draws it differently
     (`board=touch`, `board=buttons`);
   - every pushed screen (mark it `pushed`) and the way back from it, by the
     back arrow (`@back`) and by Back (`b`);
   - every dialog, and each of its answers;
   - every empty, error and "needs newer firmware" state (`fs=empty`, no `fs=`);
   - each step of the main loop (a move, a press, a roll), the key path
     (`c` `n` `p`) and the touch path (`@Label`, or pixels);
   - what leaves the app: Back on the root screen, launches (`[launch ...]`).

   Give each walk an `expect="..."` naming text only that screen shows. Tap
   by label wherever there is a label. A pixel tap needs one walk per size
   and an `expect=`.
4. **Declare the standards it meets.** Run `make standards`. Put every
   standard the app passes on its `standards =` line. A new app should meet
   all three (`bar taps actions`); if it cannot yet, say why in a comment.
5. **Make the goldens.** Run `make screens`. The first run writes
   the app's `tests/golden/<app>_xpui/` (a `.png` and an `.elements` per screen, and
   `walks.txt`) and fails on purpose. **Open every new PNG** and check it is
   the screen the walks ending there are named for. Run again: it must pass.
   Commit the whole folder with the app.
6. **Unit-test the logic.** If the app has files that draw nothing (rules,
   parsing, scoring, a generator), add a crate in `apps/xpui/<app>/tests/unit/`
   that includes them with `#[path]` (copy lightsout's, with its
   `.cargo/config.toml` and its `workspace =` line; `unit/Cargo.toml` finds
   it), and test the rules. Run `make unit`.
7. **Run `make test`.** Everything passes before the app is done.

## Changing or migrating an app's screens

When you change how an app draws (a new XPUI core, a new component, a
refactor), its screens must come out the same.

The reference is the committed goldens in
`apps/xpui/<app>/tests/golden/<app>_xpui/`, not an earlier run: every run
compares against those files. They change only when you bless. So there is
nothing to record before you start. If `make test` passed on the
commit you start from, you have a clean baseline.

### One app at a time

Migrating several apps one after another works best app by app:

1. Change one app.
2. Run `make screens APP=<app>` (for example `APP=nook`): only that
   app's walks, a few seconds. `make test` runs every app.
3. For each failure, read what moved (`text 'How to Play' moved +0,+2`) and
   open the diff image in `apps/xpui/<app>/build/screen-diffs/<app>_xpui/`.
   Red is ink that moved more than 1 px, black is ink that held.
   - **Nothing should have moved:** fix the code and run again.
   - **A walk "did not reach its screen":** its tap missed the new layout.
     Re-aim the tap; don't delete the walk.
   - **It moved on purpose** (the new component sits 4 px lower, and that
     is right): run `make bless APP=<app>`, open the PNGs it rewrote in
     `apps/xpui/<app>/tests/golden/<app>_xpui/`, and check they show what
     you meant.
4. Run `make test`; everything passes.
5. Commit the app's code together with any goldens you blessed, so a reviewer
   sees the picture change next to its cause. Then go to the next app.

Apps you have not touched keep passing against their own goldens the whole
time. `APP=` matters for blessing. Without it, `make bless` rewrites
every golden that differs, in every app, and could hide a change you did not
mean in an app you did not look at.

When an app meets another screen standard after the change, add it to its
`standards =` line, so it cannot regress.

### Rules

- Never edit a golden by hand.
- Never bless without looking at the pictures.
- Never raise `SCREEN_TOLERANCE` to make a failure go away: a screen that
  moved more than 1 px moved.

### In a pull request

CI runs `make test` on every pull request (see [In CI](#in-ci)). When a
screen test fails there, open the run's summary page and download the
`screen-diffs` artifact: the same diff images as `build/screen-diffs/`
locally. The goldens are made on macOS and CI runs on Linux. Both draw the
same pixels, so a golden blessed on a Mac passes in CI.

## Screen tests

Each app has a `tests/<app>_xpui.scenarios` file of *walks*. A walk is a list of events
that brings the app to one screen or state. **`dsn test`**, from the
[Dessen CLI](https://github.com/Free-Ink/dessen-cli), runs every walk at 480×800,
800×480 and 1448×1072, on the dessen runtime built into dsn: dessen's
interpreter, FreeInk binding and runner, which draws with FreeInk's own
framebuffer target and real fonts, in a fixed world: the clock
stopped at 2025-11-24 16:00 UTC, the zone UTC, and the random numbers seeded
with 7.

The scenario format, the goldens, the checks (`check "Hyperion" below
"Dune"`), coverage and the standards are documented there, in
[`docs/scenarios.md`](https://github.com/Free-Ink/dessen-cli/blob/main/docs/scenarios.md). In short:

- **Goldens are at the sizes the app's `dsn.toml` names** (`[test] goldens`:
  480×800, the EEGO A4's 552×768, and the Xteink X3's 528×792 in the apps
  that run on it: not touch-only or PSRAM apps). The screen a
  walk ends on is compared with `tests/golden/<app>_xpui/<screen>.png` (ink within
  1 px) and `<screen>.elements` (each text and button within 1 px), named
  `<screen>@<size>` past 480×800; `walks.txt` records how each walk ends. A
  diff image goes to the app's `build/screen-diffs/<app>_xpui/`. The other sizes'
  pictures go to its `build/screens/<app>_xpui/`, for a look.
- **Every frame, at every size**, draws nothing off the screen, gives every
  text a box at least a line tall, and keeps texts apart.
- **An app's `standards =` line** (`bar taps actions`) and its checks hold on
  the screen each walk ends on, at every size.

### The Makefile targets

| Target | Runs |
| --- | --- |
| `make screens` | Every walk; `APP=nook` one app's, `SIZES=480x800` one size |
| `make bless APP=<app>` | The same with `--update`: rewrites the app's goldens that changed |
| `make standards` | What each app still breaks of the screen standards |
| `make coverage` | Per screen, what the app reports (`dsn_describe`) that no check names |

Each runs `dsn test` in every app's folder on its scenario file with the
app's **test build**, `build/inspect/<app>_xpui.bin`: the same app built with
its own `inspect` feature, so every
xpui component and what the app draws itself reports what it is. It draws the
same pictures as the shipped `build/<app>_xpui.bin`, which carries none of it
(`make sizes`; `INSPECT=1 tools/sizes.sh` shows the test builds). A test
build may pass 64 KB: it only runs on the desktop.

The Makefile builds `dsn` in a Dessen CLI checkout beside this one
(`../dessen-cli`, else `../dessen-tooling`), which compiles the runtime from
the dessen checkout beside it (`../dessen`). `DESSEN_CLI=<path>` and
`DESSEN=<path>` name other checkouts; `DSN=<binary>` names a build of dsn.
One walk, with its draw calls:

```sh
cd apps/xpui/nook && dsn test --show --walk help
```

### When a screen fails

- **It moved and you meant it** (the new component looks better 4 px lower):
  look at the diff image and the element list, then `make bless APP=<app>`. Commit
  the goldens with the change, so a reviewer sees the picture change next to
  the code that made it. A bless rewrites only the screens that changed, and
  drops the screens no walk ends on any more.
- **It moved and you did not mean it**: that is the regression this is for.
  The element list says what moved and by how much.

A new walk that ends on a new screen writes its golden on the first run and
**fails**, so nobody commits a picture they never looked at. Open the PNG,
then run again. One that ends on a screen already recorded is added to
`walks.txt` and passes.

## Unit tests

`unit/` is a host-only Cargo workspace (outside `apps/xpui`, so the riscv
default target does not apply), whose members are `dessen-host` and every
app's `tests/unit/` crate (each names this workspace with `workspace =`, and
builds for the host when run from its folder: its `.cargo/config.toml`). Each
crate compiles its app's own source files
with `#[path]`, so nothing is copied and the apps are not changed. They build
against `dessen-host`, a stand-in for the dessen SDK. Its constants are the
real SDK's, and its calls answer from a `World` each test scripts: files, the
clock, the time, random numbers, recents, the shelf, the battery, and a record
of what the app asked to open.

```sh
make unit                 # or: cd tests/xpui/unit && cargo test
cd apps/xpui/<app>/tests/unit && cargo test   # one app's
```

Only files that draw nothing are here; the screens cover the rest. To test
another file, add a `#[path]` module to its crate's `lib.rs` and, if it needs a
call `dessen-host` lacks, add the call there.

## In CI

`.github/workflows/test.yml` runs `make test` on every pull request, every
push to `main`, and on demand. `make test` runs the checks, the screen tests
and the unit tests, and exits non-zero on any failure. When a screen test
fails, the workflow uploads the diff images as the `screen-diffs` artifact.
Open it from the run's summary page.

The workflow runs on Ubuntu with `LOCKED=--locked` (Cargo `--locked` for both
workspaces). The goldens are made on macOS. That is fine: FreeInk's renderer
is integer-only and the pictures are compared pixel by pixel, not byte by
byte. To run CI elsewhere, it needs:

| Need | Why |
| --- | --- |
| dessen checked out (`../dessen`, or `DESSEN=<path>`), with what its runner needs: a C++17 compiler, zlib, OpenSSL (libcrypto) and the FreeInk SDK it pins | The runner, `build/dessen`, for `make check` and `make peaks`; and the runtime dsn compiles in, which draws with FreeInk's `DisplayTarget` and fonts |
| The Dessen CLI checked out (`../dessen-cli`, or `DESSEN_CLI=<path>`) | `dsn test`, the screen tests |
| Rust 1.100.1 with the `riscv32im-unknown-none-elf` target and `llvm-tools` (rustup reads `apps/xpui/rust-toolchain.toml`) | The apps, `llvm-objcopy` for their images, and the unit tests on the host |
| Network for the first Cargo build | xpui, xpui-backends and the dessen SDK are git dependencies |
| Python 3 (standard library only) | `apps/xpui/readstats/tools/readstats_fixture.py` and a few `make check` one-liners; not the screen tests |

```sh
make test       # everything
make screens    # only the screen tests
make unit       # only the unit tests
```

On failure, keep `build/screen-diffs/`: it holds a diff image for every
screen that changed. The log says what moved.

The results do not depend on the machine: the clock, the time zone and the
random numbers are fixed by the tool, and the pictures come from the SDK's own
renderer, not the OS's fonts. Three things do change them:

- **The dessen runner.** It draws the pictures with the FreeInk SDK commit
  dessen pins (`abi/.freeink-sync` there). A dessen change that moves the
  pictures must come with `make screens` run here, and with the goldens
  re-blessed if they moved.
- **xpui and xpui-backends.** They are git dependencies on `main`, pinned to a
  commit by the committed `apps/xpui/Cargo.lock`. A framework bump is a change
  of its own: `cd apps/xpui && cargo update -p XPUI -p xpui-dessen -p xpui-chrome`,
  then `make screens`, then commit the lockfile with any re-blessed goldens
  and say which commits it moves to. CI builds `--locked`, so it fails if a
  `Cargo.toml` changes without its lockfile.
- **The dessen SDK crate**, a git dependency on dessen's `master`, pinned the
  same way (`cargo update -p dessen`).

A build with `.cargo/local.toml` (local checkouts) rewrites the lockfiles to
point at them: do not commit them from such a build.

A golden that is missing fails in CI as it does locally ("new golden
written"), so a walk added without its goldens cannot pass.

### Which runner drew a golden

Each app's golden folder holds `version`, the runner that drew it
(`dessen 0.1.0`; `../dessen/build/dessen --version`). A new screen and
`--update` write it. When a picture differs from a golden another version
drew, the failure says so: a renderer change, not necessarily a broken
screen. A runner whose pictures change (a FreeInk SDK bump, a renderer fix)
gets a new version.

### Where the desktop differs from the device

The runner draws with FreeInk's desktop target, not the firmware's renderer:
greys, thick lines, some corners and above all the fonts differ on a device.
dessen's [`docs/renderer-differences.md`](https://github.com/Free-Ink/dessen/blob/master/docs/renderer-differences.md)
lists each difference, what it changes and what closing it would take. A
screen test proves layout measured from the screen and line heights, and the
app's logic; the simulator or a device shows the pixels.

## What this cannot catch

- **The firmware's own fonts.** The pictures use FreeInk's bundled fonts:
  Noto Sans at 34 px for body text (a device's body size), its 18 px for small
  and the 43 px gallery font for titles. Those are real glyph metrics, so text
  that stops fitting shows, but they are not CrossPoint's typefaces. The
  bitmap fonts have no bold, so bold text draws regular, and they cover ASCII
  only.
- **The panel.** The picture is the framebuffer, before the e-paper refresh.
- **Unreached screens.** A solved puzzle (sudoku, Lights Out, nook's next
  shelf) is not walked to. Its logic is unit-tested, but not its screen.
