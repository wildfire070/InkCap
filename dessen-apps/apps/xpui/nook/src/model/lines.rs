//! Setting a sentence in lines: as many words on each line as fit the width
//! it is given, measured by the face it is drawn in. The help page sets its
//! rules with it, and decides from it where they go.

/// The lines of `text`, each at most `width` wide by `measure`, broken
/// between words. A word wider than `width` has a line of its own.
pub struct Lines<'a, F> {
    rest: &'a str,
    width: i32,
    measure: F,
}

impl<'a, F: Fn(&str) -> i32> Lines<'a, F> {
    /// `text` in lines `width` wide, `measure` giving a run of text's width.
    pub fn new(text: &'a str, width: i32, measure: F) -> Self {
        Lines {
            rest: text.trim_start_matches(' '),
            width,
            measure,
        }
    }
}

impl<'a, F: Fn(&str) -> i32> Iterator for Lines<'a, F> {
    type Item = &'a str;

    fn next(&mut self) -> Option<&'a str> {
        if self.rest.is_empty() {
            return None;
        }
        // The ends of the words, and of the text: the places a line can end.
        // A space is one byte, so each of these is a character boundary.
        let rest = self.rest;
        let ends = rest
            .bytes()
            .enumerate()
            .filter(|&(_, byte)| byte == b' ')
            .map(|(index, _)| index)
            .chain(core::iter::once(rest.len()));
        let mut fits = 0;
        for end in ends {
            let run = rest.get(..end).unwrap_or(rest);
            if fits > 0 && (self.measure)(run) > self.width {
                break;
            }
            fits = end;
        }
        let line = rest.get(..fits).unwrap_or(rest);
        self.rest = rest.get(fits..).unwrap_or("").trim_start_matches(' ');
        Some(line.trim_end_matches(' '))
    }
}

/// How tall `texts` stand set in lines `width` wide, `line` pixels each,
/// with `gap` between one text and the next.
pub fn height(
    texts: &[&str],
    width: i32,
    line: i32,
    gap: i32,
    measure: impl Fn(&str) -> i32,
) -> i32 {
    let lines: usize = texts
        .iter()
        .map(|text| Lines::new(text, width, &measure).count())
        .sum();
    lines as i32 * line + (texts.len() as i32 - 1).max(0) * gap
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Ten pixels a character, as a test face.
    fn measure(text: &str) -> i32 {
        text.len() as i32 * 10
    }

    fn set(text: &str, width: i32) -> [&str; 4] {
        let mut lines = [""; 4];
        for (slot, line) in lines.iter_mut().zip(Lines::new(text, width, measure)) {
            *slot = line;
        }
        lines
    }

    #[test]
    fn words_fill_each_line() {
        assert_eq!(
            set("Plants never touch", 120),
            ["Plants never", "touch", "", ""]
        );
        assert_eq!(
            set("Plants never touch", 180),
            ["Plants never touch", "", "", ""]
        );
        assert_eq!(set("a b c d", 30), ["a b", "c d", "", ""]);
    }

    #[test]
    fn a_long_word_has_a_line_of_its_own() {
        assert_eq!(set("a bookcase b", 40), ["a", "bookcase", "b", ""]);
    }

    #[test]
    fn spaces_never_start_or_end_a_line() {
        assert_eq!(set("  one  two ", 30), ["one", "two", "", ""]);
        assert_eq!(Lines::new("", 100, measure).count(), 0);
    }

    #[test]
    fn height_counts_lines_and_gaps() {
        // Two lines and one, 10 px apart.
        assert_eq!(height(&["ab cd", "ef"], 30, 20, 10, measure), 3 * 20 + 10);
        assert_eq!(height(&[], 30, 20, 10, measure), 0);
    }
}
