use crate::board;
use crate::menu::{self, MENU, Open};
use dessen::{reset, with};

fn labels(has_book: bool) -> Vec<&'static str> {
    menu::entries(has_book)
        .iter()
        .map(|entry| entry.label)
        .collect()
}

#[test]
fn the_menu_opens_firmware_screens_and_an_app() {
    assert_eq!(
        labels(true),
        ["Continue Reading", "Library", "Files", "Dice", "Settings"]
    );
    reset(|_| {});
    for entry in menu::entries(false) {
        board::open(entry.opens);
    }
    let want = [
        format!("home {}", dessen::DSN_HOME_LIBRARY),
        format!("home {}", dessen::DSN_HOME_FILES),
        "app /plugins/dice/app.bin".into(),
        format!("home {}", dessen::DSN_HOME_SETTINGS),
    ];
    assert_eq!(with(|w| w.opened.clone()), want);
}

#[test]
fn continue_reading_comes_first_only_with_a_book() {
    assert_eq!(labels(false), ["Library", "Files", "Dice", "Settings"]);
    assert_eq!(menu::entries(true)[0].opens, Open::Book);
    assert_eq!(menu::entries(true).len(), MENU.len());
}

#[test]
fn the_first_book_is_the_first_records_path() {
    let recents = b"/books/dune.epub\tDune\tFrank Herbert\t37\n/books/h.epub\tHyperion\t\t5\n";
    assert_eq!(menu::first_book(recents), Some("/books/dune.epub"));
    assert_eq!(menu::first_book(b"/only-a-path"), Some("/only-a-path"));
    assert_eq!(menu::first_book(b""), None);
    assert_eq!(menu::first_book(b"dune.epub\tDune\n"), None);
    assert_eq!(menu::first_book(b"\xff\xfe\tx\n"), None);
}

#[test]
fn continue_reading_opens_the_first_recent() {
    reset(|w| {
        w.recents =
            Some(b"/books/dune.epub\tDune\tFrank Herbert\n/books/h.epub\tHyperion\t\n".to_vec())
    });
    assert!(board::has_book());
    board::open(Open::Book);
    assert_eq!(with(|w| w.opened.clone()), ["book /books/dune.epub"]);
}

#[test]
fn a_long_recents_list_still_has_its_book() {
    // Ten books with long paths and titles: about 1 KB, as a reader's list
    // can be.
    let record = |index: usize| {
        format!(
            "/books/a-rather-long-folder/book-{index:02}.epub\tA Title Long Enough To Matter {index}\tAn Author\t5\n"
        )
    };
    let list: String = (0..10).map(record).collect();
    assert!(list.len() <= 1024, "{} bytes", list.len());
    reset(|w| w.recents = Some(list.clone().into_bytes()));
    assert!(board::has_book());
    board::open(Open::Book);
    assert_eq!(
        with(|w| w.opened.clone()),
        ["book /books/a-rather-long-folder/book-00.epub"]
    );
}

#[test]
fn no_book_without_a_path() {
    for recents in [
        None,
        Some(Vec::new()),
        Some(b"dune.epub\tDune\n".to_vec()),
        Some(b"\xff\xfe\tx\n".to_vec()),
        // Longer than the room the launcher keeps: the reader refuses it.
        Some([b"/books/dune.epub\t".as_slice(), &[b'x'; 1100]].concat()),
    ] {
        reset(|w| w.recents = recents.clone());
        assert!(!board::has_book(), "{recents:?}");
        board::open(Open::Book);
        assert!(with(|w| w.opened.is_empty()), "{recents:?}");
    }
}
