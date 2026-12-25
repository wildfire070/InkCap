# This folder, for InkCap

Vendored source from [`InsiderPhD/dessen-bookfusion`](https://github.com/InsiderPhD/dessen-bookfusion)
(as of 2026-12-24), three [dessen](https://github.com/Free-Ink/dessen) apps built for
crosspoint-reader's own dessen Home Launcher. This is a plain copy, not a submodule --
`common/clix.h` carries two InkCap-specific fixes, documented in full in-line in that
file, needed because this project's `/.crosspoint/library.idx` format has moved on from
the version crosspoint-reader's own copy of this app assumes:

1. `CLX_VERSION` relaxed from a hard `== 2` check to an accepted range (`2`-`10`), since
   InkCap/CrossInk's real format (`CLIX_FORMAT_VERSION`, currently `10`) only ever grows
   by appending fields and bumping this byte -- confirmed field-for-field compatible
   with everything this file actually reads.
2. `clxNewest()` ("the k-th newest book," used for "recently added" shelves/listings)
   read the wrong permutation array for InkCap's current format -- a quiet wrong-order
   bug, not a crash. See the comment at its definition for the full explanation.

**Built and working, verified in eink-qemu (2026-12-24):** `readingnow` (Reading Now,
the Home Launcher itself) and `groups` (Authors & Series), both plain `rv32im`, no
`-DDVM_RVC=1` needed. Real EPUB metadata/covers/library data were confirmed flowing
through correctly, both before and after a real `/.crosspoint/library.idx` existed on
the test card.

**Not built, not usable yet:** `bfsync` (BookFusion for dessen) -- it needs
`dsn_fs_rename`, which isn't in the `dessen` submodule's current pin (confirmed by a
real compile failure, not just reading docs). Per the project's own standing decision:
when BookFusion-for-dessen is eventually built, it should wrap InkCap's own existing
BookFusion sync logic, not adopt this app's `bfsync`/`sync.c` wholesale -- its own docs
claim two-way bookmark sync that contradicts InkCap's own, already-API-verified finding
that BookFusion's real servers reject that exact request.

**Not yet set up anywhere:** a build step that stages `readingnow.bin`/`groups.bin` +
their `manifest.json` onto an SD card automatically. For now, build by hand from this
folder (`make build/readingnow.bin build/groups.bin`, needs a sibling `dessen` checkout
or `make DESSEN=../dessen ...` / `make FREEINK_SDK=...` as this project's own `dessen`
submodule provides) and copy the results into `/.crosspoint/plugins/readingnow/` and
`/plugins/groups/` (the second path is hardcoded at compile time in `readingnow.c`'s
own `GROUPS_DIR` -- not a InkCap choice, don't move it without also patching that).

See `~/.claude/CLAUDE.md`'s dessen/Reading-Now/Authors&Series entry for the full
investigation, the firmware-side port this folder pairs with
(`src/activities/plugins/CrosspointServices.{h,cpp}`, `DessenAppActivity.{h,cpp}`), and
the standing instruction to compare against CrossInk's own eventual version of this
feature before keeping either side, once a future `crossink-upstream/development` merge
brings dessen support over from crosspoint-reader.
