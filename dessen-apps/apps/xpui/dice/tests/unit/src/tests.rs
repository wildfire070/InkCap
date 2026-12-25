use crate::dice::{DICE, Dice, NAMES, SIDES, columns};
use dessen::reset;

fn roll_with(dice: &mut Dice, random: u32) {
    dessen::with(|w| w.randoms.push(random));
    dice.roll();
}

/// The number the last roll came up with; 0 when nothing is rolled.
fn rolled(dice: &Dice) -> u32 {
    dice.outcome().map_or(0, |outcome| outcome.value)
}

#[test]
fn a_roll_spans_one_to_the_sides_without_bias() {
    reset(|_| {});
    for (index, sides) in SIDES.iter().enumerate() {
        let mut dice = Dice::new(index);
        roll_with(&mut dice, 0);
        assert_eq!(rolled(&dice), 1, "{}", NAMES[index]);
        roll_with(&mut dice, u32::MAX);
        assert_eq!(rolled(&dice), *sides, "{}", NAMES[index]);
        roll_with(&mut dice, 1 << 31);
        assert_eq!(rolled(&dice), sides / 2 + 1, "{}: the middle", NAMES[index]);
    }
}

#[test]
fn many_rolls_stay_on_the_die() {
    reset(|w| w.seed = 12345);
    let mut dice = Dice::new(6); // d100
    let mut seen = [false; 101];
    for _ in 0..5000 {
        dice.roll();
        assert!((1..=100).contains(&rolled(&dice)));
        seen[rolled(&dice) as usize] = true;
    }
    assert!(seen[1..].iter().all(|s| *s), "every face comes up");
}

#[test]
fn only_a_d20_is_critical() {
    reset(|_| {});
    let verdict = |dice: &Dice| dice.outcome().map(|outcome| outcome.verdict.clone());
    let mut d20 = Dice::new(5);
    roll_with(&mut d20, u32::MAX);
    assert_eq!(verdict(&d20).as_deref(), Some("Rolled d20: critical hit!"));
    roll_with(&mut d20, 0);
    assert_eq!(verdict(&d20).as_deref(), Some("Rolled d20: critical fail."));
    roll_with(&mut d20, 1 << 31);
    assert_eq!(verdict(&d20).as_deref(), Some("Rolled d20"));
    let mut d4 = Dice::new(0);
    roll_with(&mut d4, 0);
    assert_eq!(verdict(&d4).as_deref(), Some("Rolled d4"));
}

#[test]
fn history_keeps_the_last_five_newest_first() {
    reset(|_| {});
    let history = |dice: &Dice| dice.outcome().map(|outcome| outcome.history.clone());
    let mut dice = Dice::new(1); // d6
    assert!(dice.outcome().is_none(), "nothing rolled, nothing shown");
    for face in 1..=6u32 {
        // The random number that rolls `face` on a d6.
        roll_with(
            &mut dice,
            (((face - 1) as u64 * (1u64 << 32)) / 6 + 1) as u32,
        );
        assert_eq!(rolled(&dice), face);
    }
    assert_eq!(
        history(&dice).as_deref(),
        Some("Last:  d6=6  d6=5  d6=4  d6=3  d6=2")
    );
    dice.select(5);
    assert!(
        dice.outcome().is_none(),
        "picking a die clears the last roll"
    );
    roll_with(&mut dice, 0);
    assert_eq!(
        history(&dice).as_deref(),
        Some("Last:  d20=1  d6=6  d6=5  d6=4  d6=3"),
        "the rolls before it are kept"
    );
}

#[test]
fn the_keys_step_round_the_dice() {
    reset(|_| {});
    let mut dice = Dice::new(5); // d20
    dice.select_next();
    assert_eq!(dice.selected(), 6, "d100");
    dice.select_next();
    assert_eq!(dice.selected(), 0, "past the last, the first");
    dice.select_previous();
    assert_eq!(dice.selected(), DICE - 1, "before the first, the last");
    roll_with(&mut dice, 0);
    dice.select_previous();
    assert!(dice.outcome().is_none(), "a step clears the last roll");
}

#[test]
fn a_die_past_the_end_is_the_last() {
    reset(|_| {});
    assert_eq!(Dice::new(99).selected(), DICE - 1);
    let mut dice = Dice::new(0);
    dice.select(7);
    assert_eq!(dice.selected(), DICE - 1);
}

#[test]
fn seven_dice_in_a_row_from_700_px() {
    assert_eq!(columns(480), 4);
    assert_eq!(columns(552), 4);
    assert_eq!(columns(699), 4);
    assert_eq!(columns(700), DICE);
    assert_eq!(columns(800), DICE);
    assert_eq!(columns(1448), DICE);
}
