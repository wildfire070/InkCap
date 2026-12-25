# Hello

The smallest dessen app: two lines of text, and any key, tap or swipe closes
it. Its own code is **128 bytes**; the whole app asks for 18,912 B of memory,
under a third of what a board without PSRAM gives.

<p>
  <img src="tests/golden/hello_xpui/root.png" width="240" alt="Hello at 480x800: two lines of text from the top left">
  <img src="tests/golden/hello_xpui/root@528x792.png" width="240" alt="Hello on the Xteink X3, keys only">
</p>

It is a [dessen](https://github.com/Free-Ink/dessen) app: a RISC-V program the
reader's firmware runs in a sandbox, from the SD card. It is written in Rust on
[XPUI](https://github.com/XPUI-Framework/xpui-framework), a UI Framework for
e-paper. Its manifest, [`app.json`](app.json), holds its title, description and
icon. Start here to see what an app is made of.

## In numbers

| | |
|---|---|
| Memory asked for | 18,912 B of the 61,440 B every board gives: runs on the X3 and X4 |
| Image | 16,920 B, of which Hello's own code is 128 B and XPUI's 11,812 B |
| Heap | peaks at 352 B of 512 |
| Stack | peaks at 928 B of 1,280 |
| Source | 80 lines of Rust |
| Tests | 10 walks with 4 checks, run 42 times at five sizes; no unit tests |

## Using it

| | |
|---|---|
| **Any key** | Closes the app: Back, Confirm, Up, Down. |
| **Tap** | Anywhere: closes the app. |
| **Swipe** | Either way: closes the app. |

The screen shows "Hello from dessen" and, under it, "Press any button", in
the small face, where dessen's C original, `apps/hello.c`, writes them: 40 px
from the left, 60 px and 100 px from the top. There is no bar.

## How it works

```
src/main.rs              heap!, stack!, and the start: App::new(Hello)
src/screen.rs            Hello: its two lines; any key, tap or swipe leaves
src/views/greeting.rs    the lines in the small face, one under another
src/views/styles.rs      the original's positions, as plain numbers
```

- **Composed, not placed.** `Greeting` is a `VStack` of `Text`s, padded
  40 px from the left and 60 px from the top, in a frame as large as the
  screen. It never says where a line goes. Each line gets a row at least
  40 px tall, so a taller font grows the row instead of overlapping the next.
- **Leaving is three handlers.** `on_key`, `on_swipe` and
  `on_background_tap` each answer `Msg::Leave`, and `update` calls
  `dismiss()`. The screen holds no state at all.
- **The floor of an XPUI app.** Of the image's code, 128 B is Hello's; the
  rest is mostly XPUI's runtime and layout (11,812 B), dessen's SDK
  (1,496 B) and XPUI's dessen backend (1,184 B). An XPUI app starts from
  about this size.

## Build, run, test

Everything Hello is made of is in this folder, so these run from here (the
repository's [README](../../../README.md) lists the tools):

```sh
dsn build                     # build/hello_xpui.bin and the card folder
dsn run --board x4            # on CrossPoint's firmware, in an emulator
dsn test                      # the screen tests
dsn check                     # manifest, settings, goldens, memory budget
dsn report --peaks            # bytes, memory, the largest functions; peaks
```

- **Screen tests** ([`tests/hello_xpui.scenarios`](tests/hello_xpui.scenarios))
  check that both lines are in the small face, the second under the first,
  their left edges in line, and that Back, Confirm, Up, Down, a tap and two
  swipes each close the app. They run at 480x800, 800x480, 552x768, 528x792
  and 1448x1072. The goldens are kept at 480x800, at the EEGO A4's 552x768
  and at the Xteink X3's 528x792 (keys only).
- **Unit tests:** none; Hello has no logic of its own to test.
