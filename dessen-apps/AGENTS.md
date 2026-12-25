# dessen-apps: agent guide

dessen apps built on XPUI, in Rust, with their screen and unit tests. Read
[README.md](README.md) first. The runtime (the VM, the SDK, the runner) is the
**dessen** repository; `dsn`, which runs the screen tests, is the **Dessen
CLI** (the dessen-cli repository). Both are checked out beside this one.

## Map

```
apps/xpui/               the Cargo workspace: one crate per app
  .cargo/config.toml     how an image links: RV32IM, dessen.ld, 64 KB
  rust-toolchain.toml    the pin: 1.100.1, riscv32im, llvm-tools
  <app>/                 one app, all of it, as `dsn new` lays one out:
    app.json             its manifest (title, description, requires), its icon beside it
    dsn.toml             its dsn settings: the golden sizes
    .cargo/config.toml   its own flags (the inline threshold; readstats' APP_MEM)
    tests/               <app>_xpui.scenarios, golden/<app>_xpui/, fixtures/, unit/
    tools/               scripts for this app alone (readstats: its log fixture, its glyphs)
tests/xpui/              unit/ (the host workspace that runs each app's unit crate), README.md
tools/                   sizes.sh, peaks.sh
docs/xpui-apps.md        writing an XPUI app: entry point, memory, image size
.cargo/local.toml.example  build against local checkouts of Dessen and XPUI
rustfmt.toml             how `make fmt` formats both workspaces
```

## Build & test

```sh
make test               # build every app, run its checks, every walk and the unit tests  <- after any change
make                    # build/<app>_xpui.bin, the images a device runs (dsn build's, byte for byte)
make check              # every app on dessen's runner with scripted keys and taps
make screens            # every walk (dsn test): checks at every size, goldens at the app's dsn.toml sizes
make screens APP=nook   # one app's walks
make bless APP=nook     # rewrite its goldens after a deliberate change (look first!)
make standards          # what each app still breaks of the screen standards
make coverage           # per screen, what the checks name of what each app reports
make unit               # the host unit tests
make fmt                # cargo fmt both workspaces (rustfmt.toml)
make lint               # cargo fmt --check and clippy -D warnings on both, as CI runs them
make sizes / make peaks # image sizes; heap and stack high-water marks
make sd                 # build/sd/plugins/<app>_xpui/ for an SD card
```

The Dessen CLI's `dsn` works on one app: `dsn build --app apps/xpui/nook`
(its card folder), `dsn report --app …` (memory, boards, largest code) and
`dsn run --app … --board x4pro` (CrossPoint's firmware in eink-qemu). It reads
the app's manifest from `app.json` in its folder, so a new app gets one too,
and its memory budget from `[package.metadata.dessen.budget]` in its
`Cargo.toml` (`dsn report --update-budget` writes it). `dsn check` and
`dsn test` work in each app's folder; `make screens` runs every app's walks.

`DESSEN=<path>` and `DESSEN_CLI=<path>` name the checkouts if they are not
`../dessen` and `../dessen-cli` (or `../dessen-tooling`); `RUNNER=` and
`DSN=` name builds.

## Rules

1. **Screens follow dessen's screen standards**
   ([`docs/writing-apps.md`](https://github.com/Free-Ink/dessen/blob/master/docs/writing-apps.md#screen-standards)
   in dessen). nook is the reference implementation; game graphics follow
   dessen's `docs/drawing-icons.md`.
2. **No `unsafe`.** Every app carries `#![forbid(unsafe_code)]`, and
   both workspaces forbid it in `[workspace.lints]` (all but `dessen-host`).
3. **64 KB.** A release image must fit; the link fails past it. Check
   `make sizes` after a change that adds code or data, and `make peaks`
   after one that adds memory.
4. **Never bless a golden you have not opened**, bless one app at a time, and
   never raise the tolerance to make a test pass.
5. **Do not commit a lockfile written while `.cargo/local.toml` is in place.**
   It names local paths; CI builds `--locked` from the git sources.
6. **Done means `make test` and `make lint` pass**: every file formatted
   (`make fmt`) and clippy clean in both workspaces.

## Recipe: test an XPUI app

Every XPUI app (new or changed) is covered by **screen tests**
(`dsn test`, from the Dessen CLI, on the dessen runtime built into it): walks that
drive it to each screen, drawn with FreeInk's real renderer and fonts at the
sizes its scenarios list (480×800, 800×480, 552×768, 1448×1072) and checked
there (on screen, text fits and stays apart, the standards). At the golden
sizes its `dsn.toml` names (480×800, the EEGO A4's 552×768, and the X3's
528×792 in apps that run on the X3) each screen is also compared with its
committed PNG golden and element positions within 1 px; the other sizes'
pictures go to `build/screens/` for a look. Pure logic gets **unit tests** on
the host.
How this repository runs them: [`tests/xpui/README.md`](tests/xpui/README.md);
the scenario format, goldens and checks: the Dessen CLI's
[`docs/scenarios.md`](https://github.com/Free-Ink/dessen-cli/blob/main/docs/scenarios.md).

For a **new** app:

1. Add it to `APPS` in the `Makefile` and to `apps/xpui/Cargo.toml` (its
   own `Cargo.toml` has `[lints] workspace = true`, as the others'), and
   give it a manifest, `apps/xpui/<app>/app.json` (`title`, `description`),
   and a `dsn.toml` with the golden sizes (copy another app's).
2. Write `apps/xpui/<app>/tests/<app>_xpui.scenarios`, copying nook's
   (`apps/xpui/nook/tests/nook_xpui.scenarios`).
   One walk per reachable screen and state: the root screen (per board if it
   differs), every pushed screen (`pushed`) and both ways back (`@back`, `b`),
   every dialog and each answer, empty/error/old-firmware states, a step of
   the main loop by keys and by touch, and leaving the app.
3. Give every walk `expect="..."`: text only its final screen shows. Tap by
   label (`@New`, `@"Keep Playing"`); a pixel tap (`t173,291`) only where
   nothing is labelled, one walk per size (`sizes=480x800`).
   Under a walk, `check` lines say what must be true in words (`check "Hyperion"
   below "Dune"`, `check toggle "Wi-Fi" is state=on`); `make coverage`
   lists what an app reports (`dsn_describe`) that no check names
   ([`docs/scenarios.md`](https://github.com/Free-Ink/dessen-cli/blob/main/docs/scenarios.md#checks-what-is-where) in the Dessen CLI). The
   screen tests run the app's test build (`build/inspect/`), where every XPUI
   component reports itself; what the app draws itself it reports with
   `xpui::describe!` (nook does). Aim for `coverage = full`, as nook has.
4. Run `make standards` and list what it passes on `standards =` (a new
   app should pass `bar taps actions`).
5. Run `make screens`. The first run writes the goldens (one PNG and
   `.elements` per screen, `walks.txt`) and **fails on purpose**. Open every
   new PNG in `apps/xpui/<app>/tests/golden/<app>_xpui/` and confirm it shows the screen the
   walks ending there name; run again, it must pass.
6. If the app has files that draw nothing, add a crate in
   `apps/xpui/<app>/tests/unit/` (copy lightsout's; it `#[path]`-includes the
   app's files). The host workspace in `tests/xpui/unit` finds it.
7. `make test`. Commit the scenarios, the goldens and the unit tests with the
   app.

For a **change** to how an app draws (a refactor, a new XPUI component, a
framework migration), work one app at a time. The committed goldens are the
reference, so there is nothing to record first.

1. Change one app, then run `make screens APP=<app>`.
2. Each failure names what moved (`text 'How to Play' moved +0,+2`) and
   writes a diff image to `build/screen-diffs/<app>/` (red = moved beyond
   tolerance). Look at it.
3. Unintended: fix the code. Intended: tell the user what moved and why, then
   `make bless APP=<app>` (never bless all apps for a one-app change)
   and open the rewritten PNGs. If the change could look different in
   landscape or on a large panel, open its pictures in `build/screens/<app>/`
   too.
4. A walk that now fails "did not reach its screen" means its tap missed the
   new layout: re-aim the tap, don't delete the walk.
5. `make test`, then commit the app with its blessed goldens before the next
   app.
