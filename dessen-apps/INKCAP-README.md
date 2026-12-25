# This folder, for InkCap

Vendored source from [`Free-Ink/dessen-apps`](https://github.com/Free-Ink/dessen-apps)
(as of 2026-12-25, tip `79cff28`), eight [dessen](https://github.com/Free-Ink/dessen) apps
built in Rust on [XPUI](https://github.com/XPUI-Framework/xpui-framework) -- a different
toolchain from `dessen-bookfusion`'s plain C apps (plain C uses this project's existing
`riscv32-esp-elf-gcc`; these need Rust 1.100.1 with the `riscv32im-unknown-none-elf`
target and `llvm-tools`, pinned in `apps/xpui/rust-toolchain.toml`). This is a plain copy,
not a submodule -- nothing here is InkCap-patched, unlike `dessen-bookfusion/common/clix.h`.

**Only `nook` (Book Nook) is actually wired up and shipped.** The other seven --
`hello`, `dice`, `lightsout`, `sudoku`, `minimal`, `home`, `readstats` -- are vendored
only because they're members of the same Cargo workspace (`apps/xpui/Cargo.toml`); none
is built, staged, or referenced by anything InkCap-side. `home`/`minimal`/`readstats` in
particular are Rust re-implementations of Home Launcher apps InkCap already ships via
`dessen-bookfusion`'s C apps (Reading Now, Authors & Series) -- not a second option to
choose between, just unused workspace siblings.

**Built and working, verified both on the desktop runner and in eink-qemu (2026-12-25):**
`nook` needs no new syscalls at all -- no save state (a fresh shelf is dealt every run),
and its dealer's randomness falls back to `dessen`'s own binding RNG when a host doesn't
implement `randomBytes()` (InkCap's `CrosspointServices` doesn't). The existing
`DessenAppActivity`/`CrosspointServices` pair (built for the Home Launcher apps) hosts it
unchanged.

Built at `build/nook_xpui.bin`, 53,312 bytes (matches the app's own README exactly --
52,312 B of flash-equivalent budget, 61,088 B of its 61,440 B memory budget), via:

```sh
cd apps/xpui/nook
cargo build --release --target riscv32im-unknown-none-elf
llvm-objcopy -O binary ../../../build/xpui/nook/riscv32im-unknown-none-elf/release/nook_xpui nook_xpui.bin
```

(or `make build/nook_xpui.bin` from this folder's root, which does the same thing via
the Makefile's own rule). Needs `net.git-fetch-with-cli = true` in `~/.cargo/config.toml`
on this machine -- cargo's bundled libgit2 could not resolve `github.com` for the git
dependencies (`xpui`, `xpui-dessen`, `dessen`'s own Rust SDK crate), while the system
`git` binary (and plain `curl`) resolved it fine; shelling out to `git` for fetches
worked around it.

**Staged as an SD plugin at `/plugins/nook/`** (`app.bin` + a InkCap-side `manifest.json`
-- note this is NOT the app's own `app.json`, which is dessen-cli/dsn tooling's manifest
format, a different schema from InkCap's generic plugin `manifest.json`), launched via
the Plugin Hub's own app-launch mechanism (`PluginCatalogActivity`, ported the same day --
see `~/.claude/CLAUDE.md`), not the Home Launcher picker: Book Nook replaces nothing,
it just runs like any other game when tapped.

**Not done**: a build step that produces/stages `nook_xpui.bin` automatically as part of
`pio run` -- for now, build by hand from this folder (`make build/nook_xpui.bin`, needs a
sibling `dessen` checkout and the Rust toolchain above) and copy the result to
`/plugins/nook/app.bin` on the SD card alongside the InkCap-side `manifest.json`.

See `~/.claude/CLAUDE.md`'s dessen entry for the full investigation and the firmware-side
port this folder pairs with, and the standing instruction to compare against CrossInk's
own eventual version of dessen support before keeping either side, once a future
`crossink-upstream/development` merge brings it over from crosspoint-reader.
