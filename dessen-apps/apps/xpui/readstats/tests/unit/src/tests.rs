use crate::data::clock::Clock;
use crate::data::log::{self, DAYS, LOG, Stats};
use crate::model::{self, heatmap, tiles, week};
use crate::support::bytes::Bytes;
use crate::support::{format, json};
use dessen::{clock_bytes, reset, with};

// ---- json ----

#[test]
fn json_number_reads_signed_integers() {
    let line = br#"{"start":1764000000,"tz":-60,"secs":0,"big":12345678901234567}"#;
    assert_eq!(json::number(line, b"\"start\":"), 1_764_000_000);
    assert_eq!(json::number(line, b"\"tz\":"), -60);
    assert_eq!(json::number(line, b"\"secs\":"), 0);
    assert_eq!(json::number(line, b"\"missing\":"), 0);
    assert_eq!(
        json::number(line, b"\"big\":"),
        123_456_789_012,
        "twelve digits at most"
    );
}

#[test]
fn json_string_unescapes_and_refuses_what_does_not_fit() {
    let mut out = [0u8; 32];
    let line = br#"{"title": "The \"Left\" Hand","path":"C:\\x","open":"never"#;
    let len = json::string(line, b"\"title\":", &mut out).expect("title");
    assert_eq!(&out[..len], br#"The "Left" Hand"#);
    let len = json::string(line, b"\"path\":", &mut out).expect("path");
    assert_eq!(&out[..len], br"C:\x");
    assert_eq!(
        json::string(line, b"\"open\":", &mut out),
        None,
        "unfinished"
    );
    assert_eq!(json::string(line, b"\"none\":", &mut out), None, "missing");
    assert_eq!(
        json::string(br#"{"n":5}"#, b"\"n\":", &mut out),
        None,
        "not a string"
    );
    assert_eq!(
        json::string(br#"{"t":"abcdef"}"#, b"\"t\":", &mut [0u8; 5]),
        None,
        "longer than out"
    );
}

// ---- bytes ----

#[test]
fn bytes_refuses_a_piece_that_does_not_fit_whole() {
    let mut bytes = Bytes::<8>::new();
    assert!(bytes.push(b"abc"));
    assert!(!bytes.push(b"defghi"));
    assert_eq!(bytes.as_slice(), b"abc");
    assert!(!bytes.push_all(&[b"de", b"fgh", b"i"]));
    assert_eq!(
        bytes.as_slice(),
        b"abcdefgh",
        "the pieces before the one that did not fit stay"
    );
    bytes.trim_end(b'h');
    assert_eq!(bytes.as_slice(), b"abcdefg");
}

#[test]
fn bytes_trims_every_trailing_match() {
    let mut bytes = Bytes::<8>::new();
    bytes.push(b"a//");
    bytes.trim_end(b'/');
    assert_eq!(bytes.as_slice(), b"a");
    bytes.trim_end(b'a');
    assert_eq!(bytes.as_slice(), b"");
}

// ---- format ----

#[test]
fn durations_read_as_hours_and_minutes() {
    assert_eq!(format::duration(0), "0m");
    assert_eq!(format::duration(59), "0m");
    assert_eq!(format::duration(45 * 60), "45m");
    assert_eq!(format::duration(3600), "1h 0m");
    assert_eq!(format::duration(5 * 3600 + 45 * 60), "5h 45m");
    assert_eq!(format::duration(99 * 3600 + 59 * 60), "99h 59m");
    assert_eq!(format::duration(100 * 3600 + 59 * 60), "100h");
}

#[test]
fn days_agree_in_number() {
    assert_eq!(format::days(0), "0 days");
    assert_eq!(format::days(1), "1 day");
    assert_eq!(format::days(12), "12 days");
}

// ---- clock ----

/// 2025-11-24 16:00:00 UTC, the trace goldens' "now".
const NOW: u32 = 1_764_000_000;
const TODAY: u32 = NOW / 86400;

#[test]
fn clock_gives_today_and_no_offset_in_utc() {
    reset(|w| {
        w.clock = Some(clock_bytes(2025, 11, 24, 16, 0, 0));
        w.time = NOW;
    });
    let clock = Clock::read();
    assert!(clock.valid);
    assert_eq!(clock.today, TODAY);
    assert_eq!(clock.offset_minutes, 0);
}

#[test]
fn clock_offset_is_minutes_behind_utc() {
    // Local 17:00 at 16:00 UTC: UTC+1, which JavaScript calls -60.
    reset(|w| {
        w.clock = Some(clock_bytes(2025, 11, 24, 17, 0, 0));
        w.time = NOW;
    });
    assert_eq!(Clock::read().offset_minutes, -60);
    // Local 10:30:07 at 16:00:07 UTC: UTC-5:30. The time is read just after
    // the clock, so it can be a second on, never behind.
    for late in [0, 1] {
        reset(|w| {
            w.clock = Some(clock_bytes(2025, 11, 24, 10, 30, 7));
            w.time = NOW + 7 + late;
        });
        assert_eq!(Clock::read().offset_minutes, 330);
    }
    // Still the 23rd locally at 08:00 UTC on the 24th (UTC-9): today is the local day.
    reset(|w| {
        w.clock = Some(clock_bytes(2025, 11, 23, 23, 0, 0));
        w.time = NOW - 8 * 3600;
    });
    let clock = Clock::read();
    assert_eq!((clock.today, clock.offset_minutes), (TODAY - 1, 9 * 60));
    // Absurd differences are clamped to real zones.
    reset(|w| {
        w.clock = Some(clock_bytes(2025, 11, 20, 0, 0, 0));
        w.time = NOW;
    });
    assert_eq!(Clock::read().offset_minutes, 720);
}

#[test]
fn clock_counts_leap_days() {
    reset(|w| w.clock = Some(clock_bytes(2024, 2, 29, 0, 0, 0)));
    assert_eq!(Clock::read().today, 19782);
    reset(|w| w.clock = Some(clock_bytes(2024, 3, 1, 0, 0, 0)));
    assert_eq!(Clock::read().today, 19783);
    reset(|w| w.clock = Some(clock_bytes(2000, 1, 1, 0, 0, 0)));
    assert_eq!(Clock::read().today, 10957);
}

#[test]
fn clock_without_a_date_is_not_valid() {
    for clock in [
        None,
        Some(clock_bytes(1999, 12, 31, 0, 0, 0)),
        Some(clock_bytes(2025, 13, 1, 0, 0, 0)),
        Some(clock_bytes(2025, 1, 0, 0, 0, 0)),
    ] {
        reset(|w| {
            w.clock = clock;
            w.time = NOW;
        });
        let read = Clock::read();
        assert!(!read.valid, "{clock:?}");
        assert_eq!((read.today, read.offset_minutes), (0, 0));
    }
}

// ---- the log ----

const DUNE: &str = "dddddddddddddddddddddddddddddddd";
const HAND: &str = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";

fn session(doc: &str, title: &str, days_ago: i64, secs: i64) -> String {
    let start = NOW as i64 - days_ago * 86400;
    format!(
        r#"{{"doc":"{doc}","start":{start},"secs":{secs},"tz":0,"from":1000,"to":1500,"title":"{title}","path":"/books/x.epub"}}"#
    )
}

fn write_log(lines: &[String]) {
    let mut text = lines.join("\n");
    text.push('\n');
    with(|w| {
        w.files
            .as_mut()
            .unwrap()
            .insert(LOG.to_vec(), text.into_bytes())
    });
}

/// The log tools/readstats_fixture.py (and the screen tests' fs=readstats) writes, which the goldens draw.
fn fixture() -> Vec<String> {
    let mut lines: Vec<String> = (10..40)
        .rev()
        .map(|d| session(DUNE, "Dune", d, 600))
        .collect();
    lines.push("not json".into());
    lines.push("x".repeat(3000));
    lines.push(session(HAND, r#"The \"Left\" Hand"#, 1, 900));
    lines.push(session(DUNE, "Dune", 0, 1800));
    lines.push(session(DUNE, "Dune", -3, 5000));
    lines
}

fn load(today: u32, clock_valid: bool) -> &'static mut Stats {
    let stats = Stats::new(today);
    stats.load(clock_valid);
    stats
}

#[test]
fn the_fixture_adds_up_to_the_cards() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    assert_eq!(stats.error, 0);
    assert_eq!(stats.sessions, 32);
    assert_eq!(format::duration(stats.total_seconds), "5h 45m");
    assert_eq!(stats.day[DAYS - 1], 1800, "today");
    assert_eq!(stats.day[DAYS - 2], 900, "yesterday");
    assert_eq!(
        stats.day[DAYS - 8..].iter().sum::<u32>(),
        45 * 60,
        "the last 7 days"
    );
    assert_eq!(stats.streaks(), (2, 30));
    assert_eq!(
        stats.hour[16], stats.total_seconds,
        "every session started at 16:00"
    );
    assert_eq!(stats.progress, 32 * 500, "1.6 books' worth");
    let most: Vec<_> = stats
        .most_read(3)
        .map(|b| (b.title().to_owned(), b.seconds))
        .collect();
    assert_eq!(
        most,
        [
            ("Dune".to_owned(), 19800),
            (r#"The "Left" Hand"#.to_owned(), 900)
        ]
    );
}

#[test]
fn a_missing_log_is_nothing_read_yet() {
    reset(|_| {});
    assert!(log::is_empty());
    let stats = load(TODAY, true);
    assert_eq!((stats.sessions, stats.error), (0, 0));
    assert_eq!(stats.streaks(), (0, 0));
    assert_eq!(stats.most_read(3).count(), 0);
}

#[test]
fn a_board_without_files_says_so() {
    reset(|w| w.files = None);
    let stats = load(TODAY, true);
    assert_eq!(stats.error, dessen::DSN_ERR_UNAVAILABLE);
}

#[test]
fn implausible_sessions_are_left_out() {
    reset(|_| {});
    write_log(&[
        session(DUNE, "Dune", 0, 0),                   // no time
        session(DUNE, "Dune", 0, -5),                  // negative
        session(DUNE, "Dune", 0, 7 * 86400 + 1),       // longer than a week
        r#"{"doc":"x","start":100,"secs":60}"#.into(), // before 2000
        session(DUNE, "Dune", 0, 60),
    ]);
    let stats = load(TODAY, true);
    assert_eq!((stats.sessions, stats.total_seconds), (1, 60));
}

#[test]
fn an_unfinished_last_line_is_left_out() {
    reset(|_| {});
    let text = format!(
        "{}\n{}",
        session(DUNE, "Dune", 0, 60),
        session(DUNE, "Dune", 0, 120)
    );
    with(|w| {
        w.files
            .as_mut()
            .unwrap()
            .insert(LOG.to_vec(), text.into_bytes())
    });
    assert_eq!(load(TODAY, true).total_seconds, 60);
}

#[test]
fn a_long_log_streams_through_the_buffer() {
    reset(|_| {});
    // Far more than the 2 KB buffer, with over-long lines among them.
    let mut lines = Vec::new();
    for day in 0..300 {
        lines.push(session(DUNE, "Dune", day, 60));
        if day % 50 == 0 {
            lines.push("y".repeat(5000));
        }
    }
    write_log(&lines);
    let stats = load(TODAY, true);
    assert_eq!(stats.sessions, 300);
    assert_eq!(stats.streaks(), (300, 300));
}

#[test]
fn the_time_zone_moves_a_session_to_its_local_day() {
    reset(|_| {});
    // 23:30 UTC yesterday, in UTC+1: 00:30 today.
    let start = (TODAY as i64) * 86400 - 1800;
    write_log(&[format!(
        r#"{{"doc":"d","start":{start},"secs":60,"tz":60}}"#
    )]);
    let stats = load(TODAY, true);
    assert_eq!(stats.day[DAYS - 1], 60);
    assert_eq!(stats.hour[0], 60);
}

#[test]
fn without_a_clock_today_is_the_newest_session() {
    reset(|_| {});
    write_log(&[session(DUNE, "Dune", 5, 60), session(DUNE, "Dune", -3, 120)]);
    let stats = load(0, false);
    assert_eq!(stats.end, TODAY + 3);
    assert_eq!(stats.day[DAYS - 1], 120);
    assert_eq!(stats.day[DAYS - 1 - 8], 60);
    assert_eq!(stats.sessions, 2);
}

#[test]
fn today_unread_does_not_break_the_streak() {
    reset(|_| {});
    write_log(&[
        session(DUNE, "Dune", 3, 60),
        session(DUNE, "Dune", 2, 60),
        session(DUNE, "Dune", 1, 60),
    ]);
    assert_eq!(load(TODAY, true).streaks(), (3, 3));
    write_log(&[session(DUNE, "Dune", 3, 60), session(DUNE, "Dune", 2, 60)]);
    assert_eq!(load(TODAY, true).streaks(), (0, 2), "a day missed ends it");
}

#[test]
fn most_read_ranks_by_time_then_first_seen() {
    reset(|_| {});
    write_log(&[
        session("b1", "First", 0, 100),
        session("b2", "Second", 0, 300),
        session("b3", "Third", 0, 100),
        session("b4", "", 0, 50),
        session("b1", "First", 0, 100),
    ]);
    let stats = load(TODAY, true);
    let most: Vec<_> = stats
        .most_read(3)
        .map(|b| (b.title().to_owned(), b.seconds))
        .collect();
    assert_eq!(
        most,
        [
            ("Second".into(), 300),
            ("First".into(), 200),
            ("Third".into(), 100)
        ]
    );
    assert_eq!(stats.most_read(1).count(), 1);
    assert_eq!(stats.book_count, 4);
}

#[test]
fn a_book_without_a_title_reads_untitled() {
    reset(|_| {});
    write_log(&[
        r#"{"doc":"z","start":1764000000,"secs":60}"#.to_string(),
        session("y", "", 0, 30),
    ]);
    let titles: Vec<_> = load(TODAY, true)
        .most_read(3)
        .map(|b| b.title().to_owned())
        .collect();
    assert_eq!(titles, ["Untitled", "Untitled"]);
}

#[test]
fn past_64_books_the_least_read_is_dropped() {
    reset(|_| {});
    let mut lines: Vec<String> = (0..64)
        .map(|n| session(&format!("doc{n}"), &format!("Book {n}"), 0, 100 + n))
        .collect();
    lines.push(session("late", "Late", 0, 1000));
    write_log(&lines);
    let stats = load(TODAY, true);
    assert_eq!(stats.book_count, 64);
    assert_eq!(stats.sessions, 65, "the totals keep every session");
    assert_eq!(
        stats
            .most_read(1)
            .next()
            .map(|b| b.title().to_owned())
            .as_deref(),
        Some("Late")
    );
}

#[test]
fn reload_starts_from_scratch() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    write_log(&[session(DUNE, "Dune", 0, 60)]);
    stats.reload(TODAY, true);
    assert_eq!(
        (stats.sessions, stats.total_seconds, stats.progress),
        (1, 60, 500)
    );
    assert_eq!(stats.streaks(), (1, 1));
}

// ---- figures ----

#[test]
fn the_fixture_reads_on_the_tiles_as_on_main() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    let figures = |tiles: [tiles::Tile; 4]| tiles.map(|(_, figure)| figure);
    assert_eq!(
        figures(tiles::summary_tiles(stats)),
        ["30m", "45m", "2 days", "5h 45m"]
    );
    assert_eq!(
        figures(tiles::totals_tiles(stats)),
        ["32", "10m", "30 days", "1.6"]
    );
}

#[test]
fn heat_levels_follow_the_minutes_read() {
    let levels = [
        0,
        59,
        60,
        14 * 60 + 59,
        15 * 60,
        44 * 60 + 59,
        45 * 60,
        86400,
    ];
    assert_eq!(levels.map(heatmap::heat_level), [0, 0, 1, 1, 2, 2, 3, 3]);
}

#[test]
fn days_are_named_back_from_today() {
    // 2025-11-24 was a Monday.
    assert_eq!(week::weekday(TODAY), 1);
    let week: Vec<_> = (0..7).rev().map(|ago| week::day_name(TODAY, ago)).collect();
    assert_eq!(week, ["Tu", "We", "Th", "Fr", "Sa", "Su", "Mo"]);
    assert_eq!(week::weekday(0), 4, "1970-01-01, a Thursday");
}

#[test]
fn the_heatmap_shows_the_weeks_that_fit_and_no_more_than_kept() {
    let (cell, spacing) = heatmap::heat_cell(18);
    assert_eq!((cell, spacing), (13, 3), "three quarters of a line");
    assert_eq!(heatmap::heat_rows(cell), 7 * 16 - 3);
    assert_eq!(heatmap::weeks_that_fit(400, cell, spacing), 25, "480x800");
    assert_eq!(heatmap::weeks_that_fit(10_000, cell, spacing), 53);
    assert_eq!(heatmap::weeks_that_fit(0, cell, spacing), 1);
    // The reader's EEGO A4: a small line of 25, squares of 18.
    assert_eq!(heatmap::heat_cell(25), (18, 4));
}

#[test]
fn the_heatmap_shows_as_many_weeks_as_the_original() {
    // A card is the screen's width less 28 each side, as in the original
    // (apps/readstats.rs), which counts the weeks inside its 12 px padding.
    let card = |screen_wide: i32| screen_wide - 2 * 28;
    assert_eq!(heatmap::weeks_in_card(card(480), 18), 25, "480x800");
    assert_eq!(heatmap::weeks_in_card(card(552), 18), 29, "552x768");
    assert_eq!(heatmap::weeks_in_card(card(800), 18), 45, "800x480");
    assert_eq!(heatmap::weeks_in_card(card(1072), 18), 53, "1072x1448");
    assert_eq!(heatmap::weeks_in_card(card(1448), 18), 53, "1448x1072");
    assert_eq!(heatmap::weeks_in_card(0, 18), 1, "one at least");
}

#[test]
fn the_heatmap_squares_give_way_down_to_six_pixels() {
    let rows = heatmap::heat_rows;
    assert_eq!(
        heatmap::heat_fit(10_000, 18),
        13,
        "never above the legend's"
    );
    assert_eq!(heatmap::heat_fit(rows(13), 18), 13);
    assert_eq!(heatmap::heat_fit(rows(13) - 1, 18), 12);
    assert_eq!(heatmap::heat_fit(rows(9), 18), 9);
    assert_eq!(heatmap::heat_fit(0, 18), 6, "6 at least");
    assert_eq!(heatmap::heat_heights(18), (rows(6), rows(13)));
}

// ---- the model ----

#[test]
fn a_share_scales_to_its_pixels() {
    assert_eq!(model::Share::new(60, 60).of(80), 80, "the whole");
    assert_eq!(model::Share::new(15, 30).of(80), 40);
    assert_eq!(model::Share::new(1, 600).of(80), 0, "the view keeps 2");
    assert_eq!(model::Share::new(5, 0).of(10), 50, "a whole of 0 is 1");
    assert_eq!(model::Share::new(5, 10).of(-4), 0, "no room");
}

#[test]
fn the_week_names_its_days_and_shares_them_against_the_longest() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    let week = week::week_days(stats);
    let names = week.map(|day| day.name);
    assert_eq!(names, ["Tu", "We", "Th", "Fr", "Sa", "Su", "Mo"]);
    assert_eq!(week.map(|day| day.minutes), [0, 0, 0, 0, 0, 15, 30]);
    let bars = week.map(|day| day.bar.map(|share| share.of(80)));
    assert_eq!(
        bars,
        [None, None, None, None, None, Some(40), Some(80)],
        "today was read longest"
    );
}

#[test]
fn a_day_read_under_a_minute_still_has_a_bar() {
    reset(|_| {});
    write_log(&[session(DUNE, "Dune", 0, 30), session(DUNE, "Dune", 1, 3600)]);
    let stats = load(TODAY, true);
    let today = week::week_days(stats)[6];
    assert_eq!(today.minutes, 0);
    assert_eq!(today.bar.map(|share| share.of(80)), Some(0));
}

#[test]
fn the_hours_share_against_the_busiest() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    let hours = model::Model::new(stats, 18).hours;
    assert_eq!(hours[16].map(|share| share.of(54)), Some(54), "16:00");
    assert_eq!(hours.iter().filter(|bar| bar.is_some()).count(), 1);
}

#[test]
fn the_heatmap_puts_today_in_the_last_column_and_leaves_the_rest_of_the_week() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    let model = model::Model::new(stats, 18);
    let weeks = model.heatmap.weeks();
    assert_eq!(weeks.len(), 18);
    let this_week = weeks[17];
    // Sunday 15 minutes, Monday (today) 30; Tuesday on is still to come.
    assert_eq!(this_week[..2], [2, 2]);
    assert!(this_week[2..].iter().all(|&level| level == model::LATER));
    assert_eq!(weeks[0], [0; 7], "long ago");
    // 10 minutes a day, 10 to 39 days ago.
    assert_eq!(weeks[13], [1; 7]);
    assert_eq!(
        model::Model::new(stats, 0).heatmap.weeks().len(),
        1,
        "one week at least"
    );
    let all = model::Model::new(stats, 99);
    assert_eq!(all.heatmap.weeks().len(), heatmap::WEEKS, "the weeks kept");
    assert_eq!(all.heatmap.weeks()[52], this_week, "the newest last");
    assert_eq!(all.heatmap.weeks()[52 - 17..], *weeks, "the same days");
}

#[test]
fn most_read_lists_the_books_with_their_time_and_share() {
    reset(|_| {});
    write_log(&fixture());
    let stats = load(TODAY, true);
    let books = model::most_read::most_read(stats);
    let rows: Vec<_> = books
        .iter()
        .map(|book| (book.title.as_str(), book.time.as_str(), book.share.of(300)))
        .collect();
    assert_eq!(
        rows,
        [("Dune", "5h 30m", 300), (r#"The "Left" Hand"#, "15m", 13)]
    );
}

#[test]
fn nothing_read_makes_an_empty_model() {
    reset(|_| {});
    let stats = load(TODAY, true);
    let model = model::Model::new(stats, 53);
    assert!(model.most_read.is_empty());
    assert!(model.week.iter().all(|day| day.bar.is_none()));
    assert!(model.hours.iter().all(Option::is_none));
    assert!(
        model
            .heatmap
            .weeks()
            .iter()
            .flatten()
            .all(|&level| level == 0 || level == model::LATER)
    );
}

#[test]
fn a_reloaded_model_is_the_new_log_s() {
    reset(|_| {});
    let stats = load(TODAY, true);
    let mut model = model::Model::new(stats, 18);
    write_log(&fixture());
    stats.reload(TODAY, true);
    model.reload(stats);
    let fresh = model::Model::new(stats, 18);
    assert_eq!(model.heatmap.weeks(), fresh.heatmap.weeks());
    assert_eq!(
        model.week.map(|day| day.minutes),
        fresh.week.map(|day| day.minutes)
    );
    let shares = |model: &model::Model| model.hours.map(|bar| bar.map(|share| share.of(100)));
    assert_eq!(shares(&model), shares(&fresh));
    assert_eq!(model.most_read.len(), 2);
    assert_eq!(model.summary[0].1, "30m");
}

#[test]
fn a_book_is_read_100_percent_at_most() {
    let book = |percent| {
        let none = alloc::string::String::new;
        model::CurrentBook::new(none(), none(), none(), percent, None).percent
    };
    assert_eq!(book(Some(37)), Some(37));
    assert_eq!(book(Some(100)), Some(100));
    assert_eq!(book(Some(250)), Some(100));
    assert_eq!(book(None), None, "unknown");
}

/// A long history: 1,000 sessions of 150 books. The tally keeps 64 books in
/// a fixed table and the card lists three, so memory does not grow with it.
#[test]
fn a_log_of_150_books_and_1000_sessions_keeps_64_and_ranks_the_top_3() {
    reset(|_| {});
    let lines: Vec<String> = (0..1000)
        .map(|n| {
            let book = n % 150;
            let minutes = 1 + book as i64 % 7;
            session(
                &format!("doc{book}"),
                &format!("Book {book}"),
                n as i64 % 300,
                minutes * 60,
            )
        })
        .collect();
    write_log(&lines);
    let stats = load(TODAY, true);
    assert_eq!(stats.sessions, 1000);
    assert_eq!(stats.book_count, 64);
    let shown: Vec<_> = stats
        .most_read(3)
        .map(|book| book.title().to_owned())
        .collect();
    assert_eq!(shown.len(), 3);
    let seconds: Vec<_> = stats.most_read(3).map(|book| book.seconds).collect();
    assert!(
        seconds.windows(2).all(|pair| pair[0] >= pair[1]),
        "{seconds:?}"
    );
    assert_eq!(
        tiles::summary_tiles(stats)[3].1,
        format::duration(stats.total_seconds)
    );
}
