//! The tiles' figures: today, the last 7 days, the streak and the time in
//! all on top; the sessions, their average, the best streak and the books'
//! worth at the end.

use alloc::string::String;

use crate::data::log::{DAYS, Stats};
use crate::model::week::last_week;
use crate::support::format::{days, duration};

/// A tile's caption and its figure.
pub type Tile = (&'static str, String);

/// The tiles on top of the first page: today, the last 7 days, the current
/// streak and the time read in all.
pub fn summary_tiles(stats: &Stats) -> [Tile; 4] {
    let (current, _) = stats.streaks();
    let week: u32 = last_week(stats).iter().sum();
    [
        ("Today", duration(stats.day[DAYS - 1])),
        ("Last 7 days", duration(week)),
        ("Streak", days(current)),
        ("Total time", duration(stats.total_seconds)),
    ]
}

/// The tiles at the end: sessions, their average, the best streak and how
/// many whole books the reading adds up to.
pub fn totals_tiles(stats: &Stats) -> [Tile; 4] {
    let (_, best) = stats.streaks();
    let average = stats.total_seconds / stats.sessions.max(1);
    [
        ("Sessions", xpui::join!(stats.sessions)),
        ("Average session", duration(average)),
        ("Best streak", days(best)),
        ("Books' worth read", books_worth(stats.progress)),
    ]
}

/// Progress summed in basis points (10000 is one book), as "1.6".
pub(crate) fn books_worth(progress: u32) -> String {
    let tenths = progress / 1000;
    xpui::join!(tenths / 10, ".", tenths % 10)
}
