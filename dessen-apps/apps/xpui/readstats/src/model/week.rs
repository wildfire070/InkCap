//! The week chart's days, and the names of the days.

use crate::data::log::{DAYS, Stats};
use crate::model::Share;

/// Two letters per weekday, from Sunday.
const WEEKDAYS: &str = "SuMoTuWeThFrSa";

/// One day of the week chart.
#[derive(Clone, Copy)]
pub struct WeekDay {
    /// Its two-letter name.
    pub name: &'static str,
    pub minutes: u32,
    /// Its bar, a share of the longest day's; `None` when nothing was read.
    pub bar: Option<Share>,
}

impl WeekDay {
    /// A day before any is counted.
    pub(crate) const NONE: WeekDay = WeekDay {
        name: "",
        minutes: 0,
        bar: None,
    };
}

/// The last 7 days, today last, each bar a share of the longest day's.
pub(crate) fn week_days(stats: &Stats) -> [WeekDay; 7] {
    let week = last_week(stats);
    let longest = week.iter().copied().max().unwrap_or(0);
    core::array::from_fn(|index| {
        let seconds = week[index];
        WeekDay {
            name: day_name(stats.end, 6 - index),
            minutes: seconds / 60,
            bar: (seconds > 0).then(|| Share::new(seconds / 60, longest / 60)),
        }
    })
}

/// Seconds read on each of the last 7 days, today last.
pub(crate) fn last_week(stats: &Stats) -> &[u32] {
    &stats.day[DAYS - 7..]
}

/// Today's weekday, 0 for Sunday, from its day number: 1970-01-01, day 0,
/// was a Thursday.
pub(crate) fn weekday(today: u32) -> usize {
    ((today + 4) % 7) as usize
}

/// The two-letter name of the day `days_ago` days before `today`.
pub(crate) fn day_name(today: u32, days_ago: usize) -> &'static str {
    let day = (weekday(today) + 7 - days_ago % 7) % 7;
    &WEEKDAYS[day * 2..day * 2 + 2]
}
