# dessen-apps

Dessen apps built on [XPUI](https://github.com/XPUI-Framework/xpui-framework),
in Rust, for CrossPoint and FreeInk e-paper readers, with their screen and
unit tests.

| App | What |
|---|---|
| `hello` | The smallest XPUI app |
| `dice`, `lightsout`, `sudoku` | Rust versions of dessen's C games |
| `nook` | Book Nook, a touch-only shelf puzzle; the reference for dessen's screen standards |
| `minimal`, `home`, `readstats` | Home launchers: a menu, Recents, Reading Stats |

## How it fits

```
dessen             the runtime: VM, SDK, FreeInk binding, and the runner
Dessen CLI         dsn: builds, tests (on the dessen runtime built into it)
                   and runs apps
dessen-apps        these apps, their walks, goldens and unit tests
```

The apps depend on the dessen SDK crate, XPUI and its dessen backend from
git. The tests need a dessen checkout (its runner) and a Dessen CLI checkout
(`dsn`) beside this one; the Makefile builds both.

## Build and test

```sh
make test     # build every app, run its checks, every walk and the unit tests
make sd       # build/sd/plugins/<app>_xpui/, ready for an SD card
make fmt      # cargo fmt both workspaces (rustfmt.toml)
make lint     # cargo fmt --check and clippy with no warnings, as CI runs them
```

It needs Rust 1.100.1 with the riscv32im target and llvm-tools (rustup reads
`apps/xpui/rust-toolchain.toml`), and what dessen's runner needs (a C++17
compiler, zlib, OpenSSL, the FreeInk SDK). [`AGENTS.md`](AGENTS.md) lists
every target. To build against local checkouts of dessen or xpui, copy
`.cargo/local.toml.example` to `.cargo/local.toml` and fix its paths.

With [`dsn`](https://github.com/Free-Ink/dessen-cli/blob/main/docs/dsn.md)
from the Dessen CLI, one app at a time:

```sh
dsn build --app apps/xpui/nook    # apps/xpui/nook/build/plugin/nook_xpui/ for the card
dsn report --app apps/xpui/nook   # bytes on the card, memory, boards, largest code
dsn run --app apps/xpui/nook --board x4pro   # on CrossPoint's firmware, in eink-qemu
```

Each app's folder holds all of it, as `dsn new` makes one: its manifest
(`app.json`) and icon, its settings (`dsn.toml`) and its tests (`tests/`), so
`dsn build`, `dsn test` and `dsn check` work in it.
`dsn build` cuts the same image as `make`, byte for byte.

## Docs

- [`docs/xpui-apps.md`](docs/xpui-apps.md): writing an XPUI app for dessen:
  the entry point, memory, image size.
- [`tests/xpui/README.md`](tests/xpui/README.md): the screen and unit tests,
  adding an app to them, and changing an app's screens.
- dessen's [`docs/writing-apps.md`](https://github.com/Free-Ink/dessen/blob/master/docs/writing-apps.md):
  the API, the screen standards, and everything every dessen app shares.
- the Dessen CLI's [`docs/scenarios.md`](https://github.com/Free-Ink/dessen-cli/blob/main/docs/scenarios.md):
  walks, goldens and checks.

## License

MIT, as the FreeInk SDK: see [LICENSE](LICENSE).
