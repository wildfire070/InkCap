use alloc::string::String;
use alloc::vec::Vec;

use crate::layout::{
    GUTTER, LIST_GAP, LIST_TOP, MOST_BOOKS, NAV_CELLS, NAV_HEIGHT, ROW_HEIGHT, books_per_page,
    words_room,
};
use crate::model::record::{self, Record};
use crate::model::{BookRow, NOT_STARTED, Pick, Progress, Selection, Shelf, Step};

/// A row for book `number`, opened to `progress` (-1: never opened).
fn book(number: usize, progress: i32) -> BookRow {
    BookRow::new(
        xpui::join!("Book ", number),
        String::from("Author"),
        progress,
        None,
    )
}

/// The page of a shelf of `count` books starting at `start`, `per_page` to
/// a page: what the screen reads, a book at a time.
fn page(start: u32, per_page: usize, count: u32) -> Vec<BookRow> {
    (start..count.min(start + per_page as u32))
        .map(|index| book(index as usize + 1, -1))
        .collect()
}

/// Applies `step` to `shelf` as the screen does, on a shelf of `count`
/// books: a turn to a page the shelf has shows it, else nothing changes.
fn apply(shelf: &mut Shelf, step: Step, count: u32) {
    match step {
        Step::Stay => {}
        Step::Row(index) => shelf.select(Selection::Row(index)),
        Step::Cell(index) => shelf.select(Selection::Cell(index)),
        Step::Turn { start, pick } if start < count => {
            let rows = page(start, shelf.per_page(), count);
            shelf.clear();
            shelf.show(start, rows, pick);
        }
        Step::Turn { .. } => {}
    }
}

/// A shelf of `count` books, `per_page` to a page, on its first page.
fn shelf_of(count: u32, per_page: usize) -> Shelf {
    let mut shelf = Shelf::new(per_page);
    if count > 0 {
        shelf.show(0, page(0, per_page, count), Pick::First);
    }
    shelf
}

/// The selected book's number on the shelf, from 1.
fn selected_book(shelf: &Shelf) -> u32 {
    shelf.index_of(shelf.selected_row().expect("a row selected")) + 1
}

/// Down on a shelf of `count` books, as the screen asks: `has` is whether
/// the shelf has a book there.
fn down(shelf: &mut Shelf, count: u32) {
    let step = shelf.next(|index| index < count);
    apply(shelf, step, count);
}

/// Up on a shelf of `count` books, as the screen asks.
fn up(shelf: &mut Shelf, count: u32) {
    let step = shelf.previous(|index| index < count);
    apply(shelf, step, count);
}

/// The bar's cells.
const FILES: Selection = Selection::Cell(0);
const SETTINGS: Selection = Selection::Cell(NAV_CELLS - 1);

#[test]
fn the_list_starts_where_the_original_does() {
    // home.c: HEADER = 72.
    assert_eq!(LIST_TOP, 72);
}

#[test]
fn books_per_page_fills_the_room_above_the_bar() {
    assert_eq!(books_per_page(480), 2, "800x480");
    assert_eq!(books_per_page(768), 4, "552x768");
    assert_eq!(books_per_page(800), 5, "480x800");
    assert_eq!(books_per_page(1072), 7, "1448x1072");
    let one = LIST_TOP + ROW_HEIGHT + LIST_GAP + NAV_HEIGHT;
    assert_eq!(books_per_page(one), 1);
    assert_eq!(books_per_page(one + 2 * ROW_HEIGHT - 1), 2);
    assert_eq!(books_per_page(one + 2 * ROW_HEIGHT), 3);
}

#[test]
fn books_per_page_is_at_least_one_and_at_most_the_shelf_page() {
    // home.c: perPage is capped at DSN_SHELF_PAGE_MAX, eight.
    assert_eq!(MOST_BOOKS, 8);
    assert_eq!(books_per_page(0), 1);
    assert_eq!(books_per_page(-500), 1);
    assert_eq!(books_per_page(1448), MOST_BOOKS, "1072x1448");
    assert_eq!(books_per_page(10_000), MOST_BOOKS);
}

#[test]
fn words_have_the_list_width() {
    assert_eq!(words_room(480), 480 - 2 * GUTTER);
}

#[test]
fn a_record_gives_its_path_title_and_author() {
    let bytes = b"/books/dune.epub\tDune\tFrank Herbert\t37\n/books/next.epub\tNext\t\n";
    let expected = Record {
        path: "/books/dune.epub",
        title: "Dune",
        author: "Frank Herbert",
    };
    assert_eq!(record::first(bytes), Some(expected));
}

#[test]
fn a_record_without_an_author_has_an_empty_one() {
    let book = record::first(b"/a.epub\tA").unwrap();
    assert_eq!((book.title, book.author), ("A", ""));
}

#[test]
fn a_record_needs_a_path_from_the_root_and_a_title() {
    assert_eq!(record::first(b""), None);
    assert_eq!(record::first(b"/books/no-title.epub\n"), None);
    assert_eq!(record::first(b"books/dune.epub\tDune\tFrank Herbert"), None);
}

#[test]
fn a_damaged_title_is_read_up_to_its_first_bad_byte() {
    let book = record::first(b"/a.epub\tDun\xffe\tFrank").unwrap();
    assert_eq!(book.title, "Dun");
    assert_eq!(book.author, "Frank");
}

/// The progress a row shows for a book at `share`, with its figure.
fn read(share: u32, figure: &str) -> Progress {
    Progress::Read {
        share,
        figure: String::from(figure),
    }
}

#[test]
fn a_row_shows_its_bar_and_figure_for_a_book_opened() {
    assert_eq!(book(1, 37).progress, read(37, "37%"));
    assert_eq!(book(1, 100).progress, read(100, "100%"));
}

#[test]
fn a_book_opened_at_its_start_keeps_its_bar_at_zero() {
    assert_eq!(book(1, 0).progress, read(0, "0%"));
}

#[test]
fn a_book_never_opened_is_not_started() {
    for unknown in [-1, 101, i32::MIN, i32::MAX] {
        assert_eq!(book(1, unknown).progress, Progress::NotStarted, "{unknown}");
    }
    assert_eq!(NOT_STARTED, "Not started");
}

#[test]
fn the_range_names_the_books_on_the_page() {
    assert_eq!(shelf_of(3, 5).range(), "1-3");
    assert_eq!(shelf_of(1, 5).range(), "1");
    assert_eq!(shelf_of(0, 5).range(), "");
    let mut shelf = shelf_of(6, 5);
    let step = shelf.page_forward();
    apply(&mut shelf, step, 6);
    assert_eq!(shelf.range(), "6");
}

#[test]
fn down_walks_the_rows_then_turns_the_page() {
    let mut shelf = shelf_of(12, 5);
    let has = |index| index < 12;
    assert_eq!(shelf.next(has), Step::Row(1));
    for _ in 0..4 {
        down(&mut shelf, 12);
    }
    assert_eq!(selected_book(&shelf), 5);
    assert_eq!(
        shelf.next(has),
        Step::Turn {
            start: 5,
            pick: Pick::First
        }
    );
    down(&mut shelf, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("6-10", 6));
}

#[test]
fn up_walks_back_to_the_last_row_of_the_page_before() {
    let mut shelf = shelf_of(12, 5);
    let step = shelf.page_forward();
    apply(&mut shelf, step, 12);
    assert_eq!(
        shelf.previous(|index| index < 12),
        Step::Turn {
            start: 0,
            pick: Pick::Last
        }
    );
    up(&mut shelf, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("1-5", 5));
}

#[test]
fn a_swipe_past_a_short_last_page_stays() {
    let mut shelf = shelf_of(3, 5);
    shelf.select(Selection::Row(2));
    assert_eq!(shelf.page_forward(), Step::Stay);
}

#[test]
fn swipes_turn_whole_pages() {
    let mut shelf = shelf_of(12, 5);
    shelf.select(Selection::Row(3));
    let step = shelf.page_forward();
    apply(&mut shelf, step, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("6-10", 6));
    let step = shelf.page_back();
    apply(&mut shelf, step, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("1-5", 5));
    assert_eq!(shelf.page_back(), Step::Stay);
}

#[test]
fn a_full_last_page_turns_to_nothing() {
    // Ten books, five a page: the screen finds no book at 10 and stays.
    let mut shelf = shelf_of(10, 5);
    let step = shelf.page_forward();
    apply(&mut shelf, step, 10);
    let step = shelf.page_forward();
    assert_eq!(
        step,
        Step::Turn {
            start: 10,
            pick: Pick::First
        }
    );
    apply(&mut shelf, step, 10);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("6-10", 6));
}

#[test]
fn a_tap_selects_only_a_row_the_page_has() {
    let mut shelf = shelf_of(3, 5);
    shelf.select(Selection::Row(2));
    shelf.select(Selection::Row(4));
    assert_eq!(selected_book(&shelf), 3);
    shelf.select(Selection::Cell(NAV_CELLS));
    assert_eq!(selected_book(&shelf), 3, "the bar has no such cell");
}

#[test]
fn a_hundred_and_twenty_books_hold_a_page_at_a_time() {
    let count = 120;
    let mut shelf = shelf_of(count, 5);
    for _ in 1..count {
        down(&mut shelf, count);
        assert!(shelf.rows().len() <= 5, "a page, never the shelf");
    }
    assert_eq!((shelf.range(), selected_book(&shelf)), ("116-120", 120));
    for _ in 1..count {
        up(&mut shelf, count);
        assert!(shelf.rows().len() <= 5);
    }
    assert_eq!((shelf.range(), selected_book(&shelf)), ("1-5", 1));
    for _ in 0..30 {
        let step = shelf.page_forward();
        apply(&mut shelf, step, count);
    }
    assert_eq!((shelf.range(), selected_book(&shelf)), ("116-120", 116));
}

#[test]
fn a_recents_list_gives_each_book_by_its_line() {
    let list = b"/a.epub\tA\tX\n/b.epub\tB\tY\n/c.epub\tC\tZ";
    assert_eq!(record::first(record::line(list, 1)).unwrap().title, "B");
    assert_eq!(record::first(record::line(list, 2)).unwrap().title, "C");
    assert_eq!(record::line(list, 3), b"");
    assert_eq!(record::first(record::line(list, 3)), None);
}

// The keys reach the bar as CrossPoint's home does: one selection, the
// books, then the bar's cells, wrapping at both ends.

#[test]
fn up_from_the_first_book_selects_settings() {
    let mut shelf = shelf_of(12, 5);
    up(&mut shelf, 12);
    assert_eq!(shelf.selection(), SETTINGS);
    assert_eq!(
        (shelf.selected_row(), shelf.selected_cell()),
        (None, Some(4))
    );
}

#[test]
fn down_and_up_walk_along_the_bar() {
    let mut shelf = shelf_of(12, 5);
    shelf.select(FILES);
    for cell in 1..NAV_CELLS {
        down(&mut shelf, 12);
        assert_eq!(shelf.selection(), Selection::Cell(cell));
    }
    for cell in (0..NAV_CELLS - 1).rev() {
        up(&mut shelf, 12);
        assert_eq!(shelf.selection(), Selection::Cell(cell));
    }
    assert_eq!(shelf.range(), "1-5", "the page stays");
}

#[test]
fn down_from_settings_selects_the_first_book() {
    let mut shelf = shelf_of(12, 5);
    shelf.select(SETTINGS);
    assert_eq!(
        shelf.next(|index| index < 12),
        Step::Row(0),
        "page 1 is shown: no page is read"
    );
    down(&mut shelf, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("1-5", 1));
}

#[test]
fn down_from_settings_turns_to_page_one() {
    let mut shelf = shelf_of(12, 5);
    let step = shelf.page_forward();
    apply(&mut shelf, step, 12);
    shelf.select(SETTINGS);
    assert_eq!(
        shelf.next(|index| index < 12),
        Step::Turn {
            start: 0,
            pick: Pick::First
        }
    );
    down(&mut shelf, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("1-5", 1));
}

#[test]
fn down_from_the_last_book_selects_files() {
    // A short last page: 12 books, 5 a page.
    let mut shelf = shelf_of(12, 5);
    for _ in 1..12 {
        down(&mut shelf, 12);
    }
    assert_eq!((shelf.range(), selected_book(&shelf)), ("11-12", 12));
    down(&mut shelf, 12);
    assert_eq!(shelf.selection(), FILES);
    assert_eq!(shelf.range(), "11-12", "the page stays");
}

#[test]
fn down_from_the_last_book_of_a_full_last_page_selects_files() {
    // Ten books, five a page: the page after the last is looked for.
    let mut shelf = shelf_of(10, 5);
    for _ in 1..10 {
        down(&mut shelf, 10);
    }
    assert_eq!((shelf.range(), selected_book(&shelf)), ("6-10", 10));
    down(&mut shelf, 10);
    assert_eq!(shelf.selection(), FILES);
    assert_eq!(shelf.range(), "6-10");
}

#[test]
fn up_from_files_turns_to_the_last_book() {
    for (count, range) in [(12, "11-12"), (10, "6-10"), (120, "116-120")] {
        let mut shelf = shelf_of(count, 5);
        shelf.select(FILES);
        up(&mut shelf, count);
        assert_eq!(
            (shelf.range(), selected_book(&shelf)),
            (range, count),
            "{count} books"
        );
    }
}

#[test]
fn up_from_files_on_the_last_page_reads_no_page() {
    let mut shelf = shelf_of(12, 5);
    for _ in 0..2 {
        let step = shelf.page_forward();
        apply(&mut shelf, step, 12);
    }
    shelf.select(FILES);
    assert_eq!(shelf.previous(|index| index < 12), Step::Row(1));
    // A full last page looks one page past it, and stays.
    let mut shelf = shelf_of(5, 5);
    shelf.select(FILES);
    assert_eq!(shelf.previous(|index| index < 5), Step::Row(4));
}

#[test]
fn the_loop_goes_round_a_one_page_shelf() {
    let mut shelf = shelf_of(3, 5);
    let mut seen = Vec::new();
    for _ in 0..2 * (3 + NAV_CELLS) {
        down(&mut shelf, 3);
        seen.push(shelf.selection());
    }
    let round = [
        Selection::Row(1),
        Selection::Row(2),
        Selection::Cell(0),
        Selection::Cell(1),
        Selection::Cell(2),
        Selection::Cell(3),
        Selection::Cell(4),
        Selection::Row(0),
    ];
    assert_eq!(&seen[..8], &round);
    assert_eq!(&seen[8..16], &round);
    for expected in round.iter().rev().skip(1) {
        up(&mut shelf, 3);
        assert_eq!(shelf.selection(), *expected);
    }
}

#[test]
fn a_one_book_shelf_goes_between_its_book_and_the_bar() {
    let mut shelf = shelf_of(1, 5);
    down(&mut shelf, 1);
    assert_eq!(shelf.selection(), FILES);
    up(&mut shelf, 1);
    assert_eq!(selected_book(&shelf), 1);
    up(&mut shelf, 1);
    assert_eq!(shelf.selection(), SETTINGS);
}

#[test]
fn the_keys_go_round_the_whole_shelf_and_the_bar() {
    let count = 12;
    let mut shelf = shelf_of(count, 5);
    for _ in 0..2 {
        for _ in 1..count {
            down(&mut shelf, count);
        }
        assert_eq!((shelf.range(), selected_book(&shelf)), ("11-12", 12));
        for _ in 0..NAV_CELLS {
            down(&mut shelf, count);
        }
        assert_eq!(shelf.selection(), SETTINGS);
        down(&mut shelf, count);
        assert_eq!((shelf.range(), selected_book(&shelf)), ("1-5", 1));
    }
}

#[test]
fn a_swipe_from_the_bar_turns_the_page_and_selects_a_book() {
    let mut shelf = shelf_of(12, 5);
    shelf.select(Selection::Cell(2));
    let step = shelf.page_forward();
    apply(&mut shelf, step, 12);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("6-10", 6));
    // On the last page a swipe up finds nothing, and the cell stays.
    let step = shelf.page_forward();
    apply(&mut shelf, step, 12);
    shelf.select(Selection::Cell(2));
    assert_eq!(shelf.page_forward(), Step::Stay);
}

#[test]
fn the_empty_shelf_selects_files() {
    let shelf = shelf_of(0, 5);
    assert_eq!(shelf.selection(), FILES);
    assert_eq!(shelf.selected_row(), None);
    let mut shown = shelf_of(3, 5);
    shown.clear();
    shown.show(0, Vec::new(), Pick::First);
    assert_eq!(shown.selection(), FILES, "a page read with no rows");
}

#[test]
fn the_empty_shelf_keys_walk_the_bar_and_wrap() {
    let mut shelf = shelf_of(0, 5);
    down(&mut shelf, 0);
    assert_eq!(shelf.selection(), Selection::Cell(1), "Down from Files");
    up(&mut shelf, 0);
    up(&mut shelf, 0);
    assert_eq!(shelf.selection(), SETTINGS, "Up from Files wraps");
    up(&mut shelf, 0);
    assert_eq!(shelf.selection(), Selection::Cell(3));
    down(&mut shelf, 0);
    down(&mut shelf, 0);
    assert_eq!(shelf.selection(), FILES, "Down from Settings wraps");
    for _ in 0..2 * NAV_CELLS {
        down(&mut shelf, 0);
        assert_eq!(shelf.selected_row(), None, "never a row");
    }
    assert_eq!(shelf.selection(), FILES, "twice round");
}

#[test]
fn the_empty_shelf_keys_never_look_again() {
    let shelf = shelf_of(0, 5);
    // Books that came since the launcher looked are not looked for.
    assert_eq!(shelf.next(|index| index < 3), Step::Cell(1));
    assert_eq!(shelf.previous(|index| index < 3), Step::Cell(NAV_CELLS - 1));
}

#[test]
fn a_swipe_up_on_the_empty_shelf_looks_again() {
    let mut shelf = shelf_of(0, 5);
    let look_again = Step::Turn {
        start: 0,
        pick: Pick::First,
    };
    assert_eq!(shelf.page_forward(), look_again, "from Files");
    shelf.select(Selection::Cell(3));
    assert_eq!(
        shelf.page_forward(),
        look_again,
        "from a cell the keys reached"
    );
    assert_eq!(shelf.page_back(), Step::Stay, "a swipe down");
}

#[test]
fn the_empty_shelf_selects_only_cells() {
    let mut shelf = shelf_of(0, 5);
    shelf.select(Selection::Row(0));
    assert_eq!(shelf.selection(), FILES, "no row to select");
    shelf.select(Selection::Cell(2));
    assert_eq!(shelf.selection(), Selection::Cell(2), "a tap on Plugins");
}

#[test]
fn books_found_by_looking_again_are_selected_from_the_first() {
    let mut shelf = shelf_of(0, 5);
    shelf.select(SETTINGS);
    let step = shelf.page_forward();
    apply(&mut shelf, step, 3);
    assert_eq!((shelf.range(), selected_book(&shelf)), ("1-3", 1));
}
