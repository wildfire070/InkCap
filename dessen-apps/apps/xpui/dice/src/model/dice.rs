//! The dice, the one picked, and what has been rolled: plain data, with the
//! words the screen shows worked out when a die is rolled.

use alloc::string::String;

use crate::device;

/// How many dice there are.
pub const DICE: usize = 7;
/// Sides of each die, in the order they are shown.
pub const SIDES: [u32; DICE] = [4, 6, 8, 10, 12, 20, 100];
/// Each die's name.
pub const NAMES: [&str; DICE] = ["d4", "d6", "d8", "d10", "d12", "d20", "d100"];
/// How many past rolls are kept.
const HISTORY: usize = 5;

/// The last roll, ready to show: the number, the line above it and the
/// line of past rolls under it.
pub struct Outcome {
    /// What came up, from 1 to the die's sides.
    pub value: u32,
    /// "Rolled d20", or "Rolled d20: critical hit!".
    pub verdict: String,
    /// "Last:  d20=17  d6=3", newest first.
    pub history: String,
}

/// The die picked, its last roll, and the rolls before it.
pub struct Dice {
    selected: usize,
    /// Past rolls as (die, value), newest first; `kept` of them are filled.
    history: [(usize, u32); HISTORY],
    kept: usize,
    /// The selected die's last roll; none until it is rolled.
    outcome: Option<Outcome>,
}

impl Dice {
    /// The dice with die `selected` picked and nothing rolled.
    pub fn new(selected: usize) -> Self {
        Dice {
            selected: selected.min(DICE - 1),
            history: [(0, 0); HISTORY],
            kept: 0,
            outcome: None,
        }
    }

    /// The die picked.
    pub fn selected(&self) -> usize {
        self.selected
    }

    /// The picked die's last roll, if it has been rolled since it was picked.
    pub fn outcome(&self) -> Option<&Outcome> {
        self.outcome.as_ref()
    }

    /// Picks die `index` (the last one past the end) and clears the last
    /// roll; the rolls before it are kept.
    pub fn select(&mut self, index: usize) {
        self.selected = index.min(DICE - 1);
        self.outcome = None;
    }

    /// Picks the die before the selected one, the last after the first.
    pub fn select_previous(&mut self) {
        self.select((self.selected + DICE - 1) % DICE);
    }

    /// Picks the die after the selected one, the first after the last.
    pub fn select_next(&mut self) {
        self.select((self.selected + 1) % DICE);
    }

    /// Rolls the selected die, keeps the roll and words the outcome.
    pub fn roll(&mut self) {
        // A 32-bit random number scaled into 1..=sides, without modulo bias.
        let sides = u64::from(SIDES[self.selected]);
        let value = ((u64::from(device::dsn_random()) * sides) >> 32) as u32 + 1;
        self.history.copy_within(0..HISTORY - 1, 1);
        self.history[0] = (self.selected, value);
        self.kept = (self.kept + 1).min(HISTORY);
        self.outcome = Some(Outcome {
            value,
            verdict: verdict(self.selected, value),
            history: history(&self.history[..self.kept]),
        });
    }
}

/// "Rolled d20", and on a d20 a critical hit for 20 or a fail for 1.
fn verdict(die: usize, value: u32) -> String {
    let critical = match (SIDES[die], value) {
        (20, 20) => ": critical hit!",
        (20, 1) => ": critical fail.",
        _ => "",
    };
    xpui::join!("Rolled ", NAMES[die], critical)
}

/// "Last:" and each roll as "  d20=17", newest first.
fn history(rolls: &[(usize, u32)]) -> String {
    let mut line = String::from("Last:");
    for (die, value) in rolls {
        line.push_str(&xpui::join!("  ", NAMES[*die], "=", *value));
    }
    line
}

/// How many dice go in a row on a screen `width` wide: all seven on a
/// panel 700 px wide or more, else rows of four.
pub fn columns(width: i32) -> usize {
    if width >= 700 { DICE } else { 4 }
}
