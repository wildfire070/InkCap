//! The two bar charts: minutes per day over the last week, and reading by
//! the hour it started. A day's bar is a `Rectangle`, the hours' 24 bars
//! are drawn; every label is a `Text`.

use xpui::prelude::*;
use xpui::{Alignment, Alignment2D, Canvas, Divider, Edges, Font, GroupBox, Pen, Rect, Rectangle};

use crate::model::{Share, WeekDay};
use crate::views::styles::SECTION;

/// How far the labels under a chart are from its baseline: 4 pixels below
/// the bars, the baseline's own pixel counted.
const LABEL_GAP: i32 = 3;

/// "Last 7 days (minutes)": a bar per day, its minutes over it, its name
/// under the baseline.
pub struct WeekCard<'a> {
    pub days: &'a [WeekDay; 7],
}

impl<M: 'static> View<M> for WeekCard<'_> {
    fn body(self) -> impl View<M> {
        // Seven equal shares of the row: a day's minutes are four figures
        // at most (1,440), which fit a seventh of the card.
        let columns = self.days.iter().map(|&day| DayColumn { day });
        let chart = HStack::new(0).extend(columns.map(Modifiers::<M>::flexible));
        GroupBox::new("Last 7 days (minutes)", chart).box_style(SECTION)
    }
}

/// One day of the week chart.
struct DayColumn {
    day: WeekDay,
}

impl<M: 'static> View<M> for DayColumn {
    fn body(self) -> impl View<M> {
        let small = Font::ui_small();
        let line = small.line_height();
        // Four lines for the bars, and one over the tallest for its minutes.
        let area = 4 * line;
        let day = self.day;
        let height = bar_length(day.bar, area);
        let minutes = day
            .bar
            .map(|_| Text::new(xpui::join!(day.minutes)).font(small));
        // The column less half a line on each side.
        let bar = Rectangle::new()
            .fill(Ink::Black)
            .frame(NATURAL.height(height))
            .padding_edges(Edges::HORIZONTAL, line / 2);
        let bars = VStack::new(0)
            .align(Alignment::Center)
            .push(Spacer::new())
            .push(minutes)
            .push(bar)
            .frame(NATURAL.height(line + area));
        VStack::new(0)
            .align(Alignment::Center)
            .push(bars)
            .push(baseline())
            .push(
                Text::new(day.name)
                    .font(small)
                    .padding_edges(Edges::TOP, LABEL_GAP),
            )
    }
}

/// "Time of day": a bar for each hour of the day, by the hour each session
/// started in, labelled every six hours.
pub struct HourCard<'a> {
    /// Each hour's bar, a share of the busiest hour's.
    pub hours: &'a [Option<Share>; 24],
}

impl<M: 'static> View<M> for HourCard<'_> {
    fn body(self) -> impl View<M> {
        let small = Font::ui_small();
        // Three lines for the bars.
        let area = 3 * small.line_height();
        let hours = self.hours;
        let bars = Canvas::new(move |pen: &Pen, bounds: Rect| {
            let column = bounds.width() / 24;
            // The 24 columns centred in the box.
            let left = bounds.x() + (bounds.width() - 24 * column) / 2;
            for (hour, &bar) in hours.iter().enumerate() {
                let height = bar_length(bar, bounds.height());
                let x = left + hour as i32 * column + 1;
                let bar = Rect::new(x, bounds.bottom() - height, (column - 2).max(1), height);
                pen.fill(bar, Shape::Rect, Ink::Black);
            }
        });
        let label = |hour: &'static str| {
            Text::new(hour).font(small).frame(
                NATURAL
                    .min_width(0)
                    .max_width(INFINITY)
                    .alignment(Alignment2D::LEADING),
            )
        };
        let labels = hstack![0; label("0:00"), label("6:00"), label("12:00"), label("18:00")];
        let chart = vstack![0;
            bars.frame(NATURAL.height(area)),
            baseline(),
            labels.padding_edges(Edges::TOP, LABEL_GAP),
        ];
        GroupBox::new("Time of day", chart).box_style(SECTION)
    }
}

/// A bar's length in a chart `area` long: none for no reading, else at
/// least 2 pixels, so a short day still shows.
fn bar_length(bar: Option<Share>, area: i32) -> i32 {
    bar.map_or(0, |share| share.of(area).clamp(2, area))
}

/// The dark line a chart's bars stand on.
fn baseline() -> Divider {
    Divider::new().ink(Ink::Grey)
}
