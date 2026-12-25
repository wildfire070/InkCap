//! The sizes the bookcase and the help page's pictures are drawn at, for a
//! screen: the sums nook has always laid its table out by, kept as they were
//! so the bookcase keeps its size and place.
//!
//! The cubbies are as large as the content's width and height allow once the
//! case and the numbers have their room, and never under 8 pixels. The
//! bookcase stands a third of the way down the room it leaves free, and in
//! the middle across, unless the numbers beside it would not fit there.

use super::lines;

/// Between a number's plaque and the case.
pub const PLAQUE_GAP: i32 = 6;

/// The boards of the case round the cubbies.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Case {
    /// The side panels' and the top board's thickness.
    pub panel: i32,
    /// The moulding over the top board.
    pub crown: i32,
    /// The base the case stands on.
    pub plinth: i32,
    /// How far the crown and the plinth stand out past the sides.
    pub lip: i32,
}

impl Case {
    /// A case for content `width` wide: thicker boards on a wider screen.
    pub fn for_width(width: i32) -> Case {
        let panel = (width / 50).max(4);
        Case {
            panel,
            crown: panel.max(5),
            plinth: panel * 2 + 2,
            lip: (panel / 2).max(3),
        }
    }

    /// Above the cubbies: the top board and the crown.
    pub fn top(&self) -> i32 {
        self.panel + self.crown
    }

    /// To each side of the cubbies: a side panel and the lip past it.
    pub fn side(&self) -> i32 {
        self.panel + self.lip
    }

    /// Under the cubbies: the plinth and the arch cut from it.
    pub fn bottom(&self) -> i32 {
        self.plinth + self.plinth / 3
    }
}

/// Where the bookcase goes in the content, and its sizes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Shelf {
    /// The case's boards.
    pub case: Case,
    /// A cubby's side.
    pub cell: i32,
    /// The band a column's number takes over the case: as wide as a cubby,
    /// and a plaque tall.
    pub plaque_height: i32,
    /// The band the rows' numbers take beside the case.
    pub plaque_width: i32,
    /// From the content's left edge to the row numbers' band.
    pub left: i32,
    /// From the content's top edge to the column numbers' band.
    pub top: i32,
}

impl Shelf {
    /// The bookcase of `side` × `side` cubbies in content `width` × `height`
    /// pixels, its numbers set in a face whose lines are `line` tall.
    pub fn new(width: i32, height: i32, line: i32, side: usize) -> Shelf {
        let across = side as i32;
        let case = Case::for_width(width);
        let (plaque_width, plaque_height) = (line + 14, line + 4);
        // What the case and the numbers take beyond the cubbies themselves.
        let over = plaque_height + PLAQUE_GAP + case.top();
        let beside = plaque_width + PLAQUE_GAP + case.side();
        let room_width = width - beside - case.side();
        let room_height = height - over - case.bottom();
        let cell = (room_width / across).min(room_height / across).max(8);
        let wide = cell * across;
        let grid_left = ((width - wide) / 2).max(beside);
        Shelf {
            case,
            cell,
            plaque_height,
            plaque_width: plaque_width.min(cell - 4),
            left: grid_left - beside,
            top: (room_height - wide).max(0) / 3,
        }
    }

    /// The cubbies' side, all of them.
    pub fn grid(&self, side: usize) -> i32 {
        self.cell * side as i32
    }

    /// From the numbers' band to the case beside it or under it.
    pub fn gap(&self) -> i32 {
        PLAQUE_GAP
    }

    /// The face the numbers are set in: the body's, unless a plaque in it,
    /// `badge` wide, would crowd a cubby.
    pub fn small_numbers(&self, badge: i32) -> bool {
        self.cell < badge + 4
    }
}

/// A cubby's side in the help page's pictures, for content `width` wide
/// with lines `line` tall.
pub fn picture_cell(width: i32, line: i32) -> i32 {
    (width / 8).min(line * 2).max(24)
}

/// Whether the help page's rules take the small face: where the content is
/// under twenty of the body's lines tall.
pub fn small_rules(height: i32, line: i32) -> bool {
    height < 20 * line
}

/// Where the help page sets its rules: under the pictures, as wide as the
/// page, or beside them where under them they would run off its foot.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct HelpPlan {
    /// The rules stand beside the pictures, not under them.
    pub beside: bool,
    /// The width the rules are set in.
    pub rules_width: i32,
}

impl HelpPlan {
    /// The plan for a page `width` × `height`, pictures `pictures` (width,
    /// height) and `gap` from the rules, and `rules` set in lines `line`
    /// tall, `paragraph` apart, by `measure`.
    pub fn new(
        (width, height): (i32, i32),
        pictures: (i32, i32),
        gap: i32,
        rules: &[&str],
        (line, paragraph): (i32, i32),
        measure: impl Fn(&str) -> i32,
    ) -> HelpPlan {
        let under = pictures.1 + gap + lines::height(rules, width, line, paragraph, &measure);
        if under <= height {
            HelpPlan {
                beside: false,
                rules_width: width,
            }
        } else {
            HelpPlan {
                beside: true,
                rules_width: width - pictures.0 - gap,
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The sizes nook drew its bookcase at, 6 × 6 at 480 × 800 with the
    /// device's 34 px lines: 61 px cubbies 66 px in.
    #[test]
    fn a_shelf_keeps_its_sizes() {
        let shelf = Shelf::new(448, 664, 34, 6);
        let case = Case {
            panel: 8,
            crown: 8,
            plinth: 18,
            lip: 4,
        };
        assert_eq!(shelf.case, case);
        assert_eq!(
            (shelf.cell, shelf.plaque_width, shelf.plaque_height),
            (61, 48, 38)
        );
        assert_eq!(shelf.left + 48 + PLAQUE_GAP + case.side(), 66);
        assert_eq!(shelf.top, (664 - 60 - 24 - 366) / 3);
    }

    /// On a short wide screen the cubbies shrink to fit the height, and the
    /// numbers' band narrows to keep clear of the next.
    #[test]
    fn a_short_screen_takes_smaller_cubbies() {
        let shelf = Shelf::new(768, 344, 34, 6);
        assert_eq!(shelf.cell, 38, "as on 800 x 480");
        assert_eq!(shelf.plaque_width, shelf.cell - 4);
        assert!(shelf.small_numbers(42));
        // Centred across: wider than the numbers need.
        assert!(shelf.left > 0);
    }

    /// Never under 8 pixels, whatever the room.
    #[test]
    fn a_cubby_is_at_least_eight_pixels() {
        assert_eq!(Shelf::new(40, 40, 34, 8).cell, 8);
    }

    #[test]
    fn the_help_page_follows_the_screen() {
        assert_eq!(picture_cell(448, 34), 56);
        assert_eq!(picture_cell(1416, 34), 68);
        assert_eq!(picture_cell(100, 34), 24);
        assert!(!small_rules(720, 34));
        assert!(small_rules(400, 34));
    }

    /// Rules under the pictures while they fit, beside them on a page too
    /// short, in what the pictures leave.
    #[test]
    fn the_rules_go_beside_the_pictures_when_short() {
        let measure = |text: &str| text.len() as i32 * 10;
        let rules = ["one two three", "four"];
        // Under: 100 + 10 + two lines of 20, 5 apart, at 200 wide: 155.
        let tall = HelpPlan::new((200, 160), (120, 100), 10, &rules, (20, 5), measure);
        assert_eq!(
            tall,
            HelpPlan {
                beside: false,
                rules_width: 200
            }
        );
        let short = HelpPlan::new((200, 120), (120, 100), 10, &rules, (20, 5), measure);
        assert_eq!(
            short,
            HelpPlan {
                beside: true,
                rules_width: 70
            }
        );
    }
}
