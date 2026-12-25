//! The plants a player puts in the cubbies, each in a squat pot: an agave,
//! a cactus, an echeveria or a snake plant.

use xpui::{Ink, Pen, Point, Rect, Shape};

use super::{block, disc};

/// A pointed leaf from `base` to its tip `across` and `up` from there,
/// `half` wide either side at its widest, edged in paper so that it stands
/// apart from the leaves behind it.
fn leaf(pen: &Pen, base: Point, across: i32, up: i32, half: i32) {
    let tip = Point::new(base.x + across, base.y - up);
    // The length, near enough, without a square root.
    let (long, short) = (across.abs().max(up), across.abs().min(up));
    let length = (long + short * 3 / 8).max(1);
    for (half, ink) in [(half + 2, Ink::White), (half, Ink::Black)] {
        let (side_x, side_y) = (up * half / length, across * half / length);
        let (mid_x, mid_y) = (base.x + across * 2 / 5, base.y - up * 2 / 5);
        for way in [-1, 1] {
            let edge = Point::new(mid_x + way * side_x, mid_y + way * side_y);
            pen.fill_triangle(base, edge, tip, ink);
        }
    }
    if half >= 3 {
        let from = Point::new(base.x + across / 4, base.y - up / 4);
        let to = Point::new(base.x + across * 3 / 4, base.y - up * 3 / 4);
        pen.line(from, to, 1, Ink::White);
    }
}

/// A squat ceramic pot `width` wide and `height` tall, its foot's middle at
/// `foot`: pale and speckled, with a clay band round its foot.
fn pot(pen: &Pen, foot: Point, width: i32, height: i32) {
    let (left, top) = (foot.x - width / 2, foot.y - height);
    let radius = (height / 7).max(2);
    let band = height * 3 / 10;
    let whole = Rect::new(left, top, width, height);
    pen.fill(whole, Shape::Rounded(radius), Ink::LightGrey);
    block(pen, Rect::new(left, top, width, height - band), Ink::White);
    // Speckles in the glaze, in twentieths of the pale part.
    for (across, down) in [(3, 7), (6, 14), (9, 5), (12, 12), (15, 8), (17, 15), (5, 3)] {
        let speckle = Rect::new(
            left + width * across / 20,
            top + (height - band) * down / 20,
            1,
            1,
        );
        block(pen, speckle, Ink::Black);
    }
    let rim = foot.y - band;
    pen.line(
        Point::new(left + 1, rim),
        Point::new(left + width - 2, rim),
        1,
        Ink::Black,
    );
    pen.stroke(whole, Shape::Rounded(radius), 2, Ink::Black);
}

/// An agave: a burst of thin, stiff leaves.
fn agave(pen: &Pen, root: Point, width: i32, height: i32) {
    let half = (width / 12).max(2);
    // Tips in twentieths of the width across and the height up, from the
    // lowest leaves in, so the upright ones lie over the others.
    let tips = [(10, 3), (9, 7), (7, 10), (5, 12), (2, 14)];
    for (across, up) in tips {
        leaf(pen, root, -width * across / 20, height * up / 20, half);
        leaf(
            pen,
            root,
            width * (across - 1) / 20,
            height * (up + 1) / 20,
            half,
        );
    }
    leaf(pen, root, 0, height * 12 / 20, half);
}

/// A snake plant: a few broad blades standing nearly straight.
fn blades(pen: &Pen, root: Point, width: i32, height: i32) {
    let half = (width / 8).max(2);
    leaf(pen, root, -width * 3 / 10, height * 2 / 5, half);
    leaf(pen, root, width * 3 / 10, height * 7 / 20, half);
    leaf(pen, root, width / 7, height / 2, half);
    leaf(pen, root, -width / 10, height * 11 / 20, half);
}

/// A cactus: three ribbed columns, each with knobs down its sides and pale
/// spines down its middle.
fn cactus(pen: &Pen, root: Point, width: i32, height: i32) {
    let wide = (width / 5).max(5);
    let knob = 1;
    // The outer columns, then the tall one between and in front of them.
    for (across, tall) in [
        (-wide, height * 9 / 20),
        (wide, height * 7 / 20),
        (0, height * 23 / 40),
    ] {
        let (middle, top) = (root.x + across, root.y - tall);
        let round = Shape::Rounded(wide / 2);
        let edge = Rect::new(middle - wide / 2 - 1, top - 1, wide + 2, tall + 1);
        pen.fill(edge, round, Ink::White);
        pen.fill(
            Rect::new(middle - wide / 2, top, wide, tall),
            round,
            Ink::Black,
        );
        let mut down = top + wide / 2;
        while down < root.y - knob {
            disc(pen, middle - wide / 2, down, knob, Ink::Black);
            disc(pen, middle + wide / 2, down, knob, Ink::Black);
            block(pen, Rect::new(middle, down, knob, knob), Ink::White);
            down += 4;
        }
    }
}

/// An echeveria: a rosette of round leaves spilling over the pot's rim.
fn rosette(pen: &Pen, root: Point, width: i32) {
    let leaf = (width / 6).max(3);
    // Leaf centres in tenths of a leaf's radius, back to front.
    let leaves = [
        (0, -22),
        (-13, -16),
        (13, -16),
        (-23, -6),
        (23, -6),
        (-7, -10),
        (7, -10),
        (-14, 1),
        (14, 1),
        (0, -1),
    ];
    for (across, down) in leaves {
        let lobe = Point::new(root.x + leaf * across / 10, root.y + leaf * down / 10);
        disc(pen, lobe.x, lobe.y, leaf + 1, Ink::White);
        disc(pen, lobe.x, lobe.y, leaf, Ink::Black);
    }
    // The bud at the heart of it.
    let heart = root.y - leaf * 11 / 10;
    disc(pen, root.x, heart, leaf * 2 / 3 + 1, Ink::White);
    disc(pen, root.x, heart, leaf * 2 / 3, Ink::Black);
}

/// The plant in its pot, standing on the shelf with its pot's foot's middle
/// at `foot`, `width` wide and `height` tall: one of four, picked by `kind`.
pub fn potted(pen: &Pen, foot: Point, width: i32, height: i32, kind: u32) {
    let tall = height * 2 / 5;
    pot(pen, foot, width * 7 / 10, tall);
    let root = Point::new(foot.x, foot.y - tall + 2);
    match kind % 4 {
        0 => agave(pen, root, width, height),
        1 => cactus(pen, root, width, height),
        2 => rosette(pen, root, width),
        _ => blades(pen, root, width, height),
    }
}
