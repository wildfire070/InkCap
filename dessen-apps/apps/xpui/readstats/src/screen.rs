//! The screen: the cards cut into pages, the book card and the icons pinned
//! under them, the import from CrossPoint Sync, and what each key, swipe
//! and tap does.

use alloc::boxed::Box;
use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;
use xpui::host::SwipeDir;
use xpui::prelude::*;
use xpui::{
    Alignment2D, ClockFormat, Insets, Key, LoadingView, NavigationScreen, PagedView, Paging, Point,
};

use crate::data::book::current_book;
use crate::data::clock::Clock;
use crate::data::log::Stats;
use crate::data::sync::{Account, ExportLink, Failure, Password};
use crate::model::{CurrentBook, Model};
use crate::views::sizes::{GAP, GUTTER, Sizes};
use crate::views::{
    BookCard, EmptyStats, HOME_SCREENS, HeatmapCard, HomeIcons, HourCard, MostReadCard, TileGrid,
    WeekCard, book_card_least,
};

/// What the reader asked for, or what the import is ready to do next.
#[derive(Clone, Copy)]
pub enum Msg {
    /// Open the book on the card.
    OpenBook,
    /// Open the firmware screen of icon `index`.
    OpenHome(usize),
    NextPage,
    PreviousPage,
    /// Back to the first page.
    FirstPage,
    /// The next page, or the first after the last.
    TurnRound,
    /// Import the history from CrossPoint Sync: ask the password.
    Import,
    /// Ask the server where the history is (sent by `tick`).
    Connect,
    /// Download it (sent by `tick`).
    Download,
}

/// Where an import is: each step blocks, so the screen shows what it is
/// doing, and `tick` starts the step on the frame after.
enum Import {
    Idle,
    Connecting(Password),
    Downloading(ExportLink),
}

/// The screen's state.
pub struct ReadStats {
    stats: &'static mut Stats,
    clock: Clock,
    sizes: Sizes,
    book: Option<CurrentBook>,
    /// What the cards show, made ready when the log is read; on the heap,
    /// so that moving the screen does not copy it on the stack.
    model: Box<Model>,
    paging: Paging,
    /// The time and the battery, for the bar.
    status: String,
    /// The account to import from, while the first page offers it.
    account: Option<Account>,
    /// What the last import attempt had to say.
    note: Failure,
    import: Import,
}

impl ReadStats {
    pub fn new(
        stats: &'static mut Stats,
        clock: Clock,
        sizes: Sizes,
        account: Option<Account>,
    ) -> Self {
        ReadStats {
            model: Model::new(stats, sizes.weeks),
            book: current_book(),
            stats,
            clock,
            sizes,
            paging: Paging::new(),
            status: status_line(),
            account,
            note: "",
            import: Import::Idle,
        }
    }

    /// What the pages show, in the order it flows down them. The first
    /// item is a blank page: the first page is drawn over it, by
    /// `first_page`, in the whole room, so that its book card can take
    /// what the cards above it leave. The rest flow over the pages after
    /// it, in the room left above the icons. With nothing to count the
    /// second page holds only the icons.
    fn items(&self) -> Vec<AnyView<'_, Msg>> {
        let whole_page = NATURAL.max_height(INFINITY);
        let first = Spacer::new().frame(whole_page).boxed();
        if self.stats.sessions == 0 {
            return vec![first, Spacer::new().frame(whole_page).boxed()];
        }
        let (model, wide) = (&self.model, self.sizes.wide);
        let mut items = vec![
            first,
            WeekCard { days: &model.week }.boxed(),
            HourCard {
                hours: &model.hours,
            }
            .boxed(),
        ];
        if !model.most_read.is_empty() {
            items.push(
                MostReadCard {
                    books: &model.most_read,
                }
                .boxed(),
            );
        }
        items.push(
            TileGrid {
                tiles: &model.totals,
                wide,
            }
            .boxed(),
        );
        items
    }

    /// The first page: the summary and the heatmap (or, with nothing to
    /// count, what to do), then the book card at the foot, which grows into
    /// the room they leave, up to a cover at its tallest. The stack keeps
    /// the card its least room: when the cards above leave less, the
    /// heatmap's squares give way.
    fn first_page(&self) -> impl View<Msg> + '_ {
        let (model, wide) = (&self.model, self.sizes.wide);
        let mut page = VStack::new(GAP);
        if self.stats.sessions == 0 {
            page = page.push(self.empty_stats());
        } else {
            page = page
                .push(TileGrid {
                    tiles: &model.summary,
                    wide,
                })
                // Framed to its own height: a card takes the width, which
                // would make it share the height left with the book card.
                .push(
                    HeatmapCard {
                        weeks: model.heatmap.weeks(),
                    }
                    .frame(NATURAL),
                );
        }
        let Some(book) = &self.book else {
            return page.keep_room(0);
        };
        let foot = NATURAL
            .max_width(INFINITY)
            .max_height(INFINITY)
            .alignment(Alignment2D::BOTTOM);
        let card = BookCard {
            book,
            open: Msg::OpenBook,
        };
        page.push(card.frame(foot)).keep_room(book_card_least())
    }

    /// What is pinned under the cards: the icons; on the first page their
    /// room, kept blank, so that every page is cut to the same height.
    fn footer(&self) -> HomeIcons<Msg> {
        let open = (self.paging.page() > 0).then_some(Msg::OpenHome as fn(usize) -> Msg);
        HomeIcons {
            wide: self.sizes.wide,
            open,
        }
    }

    /// The first page with no sessions to count: what to do, and the
    /// import when there is an account.
    fn empty_stats(&self) -> EmptyStats<'_, Msg> {
        let message = if self.stats.error == dessen::DSN_ERR_UNAVAILABLE {
            "Reading stats need newer firmware."
        } else if self.account.is_some() {
            "No reading sessions yet. Read a book, or bring your history from CrossPoint Sync."
        } else {
            "No reading sessions yet. Read a book and come back."
        };
        EmptyStats {
            message,
            import: self.account.as_ref().map(|_| Msg::Import),
            note: self.note,
        }
    }

    /// The pages and what is pinned under them, inside the margins; on the
    /// first page, the first page laid over them.
    fn pages(&self) -> impl View<Msg> + '_ {
        let margins = Insets::symmetric(GUTTER, GAP);
        let first = (self.paging.page() == 0).then(|| self.first_page().padding(margins));
        let pages = vstack![GAP;
            PagedView::new(self.paging.clone(), GAP, self.items()).flexible(),
            self.footer(),
        ]
        .padding(margins);
        ZStack::new()
            .align(Alignment2D::TOP)
            .push(pages)
            .push(first)
    }

    /// Opens the book on the card; the app ends when the reader opens.
    fn open_book(&self) {
        if let Some(book) = &self.book {
            dessen::dsn_open_book(book.path.as_bytes());
        }
    }

    /// Step 1 of the import: the password. A cancelled prompt takes the
    /// offer away until the next launch.
    fn ask_password(&mut self) {
        let Some(account) = &self.account else { return };
        match account.ask_password() {
            Ok(password) => self.import = Import::Connecting(password),
            Err(failure) => self.finish_import(Err(failure)),
        }
    }

    /// Step 2: where the history is.
    fn connect(&mut self) {
        let (Some(account), Import::Connecting(password)) = (&self.account, &self.import) else {
            return;
        };
        match account.export_link(password, self.clock.offset_minutes) {
            Ok(link) => self.import = Import::Downloading(link),
            Err(failure) => self.finish_import(Err(failure)),
        }
    }

    /// Step 3: the download.
    fn download(&mut self) {
        let Import::Downloading(link) = &self.import else {
            return;
        };
        let downloaded = link.download();
        self.finish_import(downloaded);
    }

    /// After the import: the log read again, or what went wrong.
    fn finish_import(&mut self, result: Result<(), Failure>) {
        self.import = Import::Idle;
        match result {
            Ok(()) => {
                self.stats.reload(self.clock.today, self.clock.valid);
                self.model.reload(self.stats);
                self.account = None;
                self.paging.reset();
            }
            Err("") => self.account = None,
            Err(failure) => self.note = failure,
        }
    }
}

/// The bar's line: the time and the battery, or "Home" without either.
fn status_line() -> String {
    let status = xpui_dessen::status::status(ClockFormat::TwelveHour);
    match status.text() {
        "" => String::from("Home"),
        text => String::from(text),
    }
}

impl Screen for ReadStats {
    type Message = Msg;

    fn body(&self) -> impl View<Msg> {
        let content = match &self.import {
            Import::Idle => Either::First(self.pages()),
            Import::Connecting(_) => Either::Second(LoadingView::new("Connecting...")),
            Import::Downloading(link) => Either::Second(LoadingView::new(link.progress())),
        };
        NavigationScreen::new(content)
            .title(self.status.as_str())
            .paging(self.paging.clone())
            .bar_rule(false)
    }

    /// Back on a later page goes to the first; on the first it is left to
    /// XPUI, which ends the app. On a reader with keys and no touch, Down
    /// turns every page but the last, where Up and Down are left to XPUI to
    /// walk the icons; Up turns back from a page between the first and the
    /// last. Confirm is XPUI's: it opens what is selected.
    fn on_key(&self, key: Key) -> Option<Msg> {
        let page = self.paging.page();
        let before_last = page + 1 < self.paging.count();
        match key {
            Key::Back if page > 0 => Some(Msg::FirstPage),
            Key::Down if before_last => Some(Msg::NextPage),
            Key::Up if page > 0 && before_last => Some(Msg::PreviousPage),
            Key::PageForward => Some(Msg::NextPage),
            Key::PageBack => Some(Msg::PreviousPage),
            _ => None,
        }
    }

    fn on_swipe(&self, direction: SwipeDir) -> Option<Msg> {
        match direction {
            SwipeDir::Up | SwipeDir::Left => Some(Msg::NextPage),
            SwipeDir::Down | SwipeDir::Right => Some(Msg::PreviousPage),
            SwipeDir::None => None,
        }
    }

    /// A tap on empty space turns to the next page, round to the first.
    fn on_background_tap(&self, _point: Point) -> Option<Msg> {
        Some(Msg::TurnRound)
    }

    fn tick(&self) -> Option<Msg> {
        match self.import {
            Import::Idle => None,
            Import::Connecting(_) => Some(Msg::Connect),
            Import::Downloading(_) => Some(Msg::Download),
        }
    }

    fn update(&mut self, message: Msg) {
        match message {
            Msg::OpenBook => self.open_book(),
            Msg::OpenHome(index) => {
                dessen::dsn_open_home(HOME_SCREENS[index].home);
            }
            Msg::NextPage => {
                self.paging.next();
            }
            Msg::PreviousPage => {
                self.paging.previous();
            }
            Msg::FirstPage => self.paging.reset(),
            Msg::TurnRound => {
                if !self.paging.next() {
                    self.paging.reset();
                }
            }
            Msg::Import => self.ask_password(),
            Msg::Connect => self.connect(),
            Msg::Download => self.download(),
        }
        self.status = status_line();
    }
}
