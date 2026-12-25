//! The time-of-day chart's bars.

use crate::data::log::Stats;
use crate::model::Share;

/// Each hour's reading, by the hour its sessions started, as a share of
/// the busiest hour's; `None` for an hour with none. Filled where they are.
pub(crate) fn fill_hours(hours: &mut [Option<Share>; 24], stats: &Stats) {
    let busiest = stats.hour.iter().copied().max().unwrap_or(0);
    for (bar, &seconds) in hours.iter_mut().zip(&stats.hour) {
        *bar = (seconds > 0).then(|| Share::new(seconds / 60, busiest / 60));
    }
}
