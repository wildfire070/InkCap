//! The launcher's sizes and looks: the C original's values (dessen's
//! `apps/minimal.c`), kept as they were.

use xpui::FontStyle;

/// The room one entry takes, from the top of its words to the next entry's
/// (`ITEM_H`).
pub const ENTRY_HEIGHT: i32 = 56;
/// Between an entry's words and their underline.
pub const UNDERLINE_GAP: i32 = 3;
/// The status line's distance from the top of the screen.
pub const STATUS_TOP: i32 = 24;
/// The slot the selection's bullet is centred in, left of the words. The
/// same room is kept on their right, so the words stay centred.
pub const MARK_WIDTH: i32 = 28;
/// Between the bullet's slot and the words.
pub const MARK_GAP: i32 = 12;

/// How an entry's words are drawn: the mark beside them, their weight, and
/// their underline.
#[derive(Clone, Copy)]
pub struct EntryLook {
    /// Shown in the slot left of the words.
    pub mark: &'static str,
    /// The words' weight.
    pub style: FontStyle,
    /// How heavy the underline is.
    pub underline: i32,
    /// From the foot of the words to the foot of the underline. The
    /// original centres the underline's weight on a line `UNDERLINE_GAP`
    /// under the words, so a heavier one reaches a little further down.
    pub below: i32,
}

impl EntryLook {
    const fn new(mark: &'static str, style: FontStyle, underline: i32) -> Self {
        EntryLook {
            mark,
            style,
            underline,
            below: UNDERLINE_GAP + underline - underline / 2,
        }
    }
}

/// Every entry but the selected one: regular words, a hairline under them.
pub const PLAIN: EntryLook = EntryLook::new("", FontStyle::Regular, 1);

/// The selected entry: a bullet on its left, bold words, a heavy underline.
pub const SELECTED: EntryLook = EntryLook::new("\u{2022}", FontStyle::Bold, 3);
