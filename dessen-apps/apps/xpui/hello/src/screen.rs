//! The app's one screen: two lines of text, and any button, tap or swipe
//! leaves.

use xpui::prelude::*;
use xpui::{Key, Point, SwipeDir, dismiss};

use crate::views::Greeting;

/// What the screen shows, line by line: the C original's words.
const LINES: [&str; 2] = ["Hello from dessen", "Press any button"];

/// What the screen's input asks for.
#[derive(Clone, Copy)]
pub enum Msg {
    /// Any button, tap or swipe arrived: end the app.
    Leave,
}

/// The hello screen. It holds nothing: what it shows never changes.
pub struct Hello;

impl Screen for Hello {
    type Message = Msg;

    fn body(&self) -> impl View<Msg> {
        Greeting::new(&LINES)
    }

    fn update(&mut self, message: Msg) {
        let Msg::Leave = message;
        dismiss();
    }

    /// Every key leaves, Back as well as Confirm, Up and Down.
    fn on_key(&self, _key: Key) -> Option<Msg> {
        Some(Msg::Leave)
    }

    /// A swipe either way leaves.
    fn on_swipe(&self, _direction: SwipeDir) -> Option<Msg> {
        Some(Msg::Leave)
    }

    /// A tap anywhere leaves: the screen has no controls to take it.
    fn on_background_tap(&self, _point: Point) -> Option<Msg> {
        Some(Msg::Leave)
    }
}
