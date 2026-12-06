/**************************************************************************
 *                                                                        *
 *  Description: CPPActressMas multi-agent framework                      *
 *  Website:     https://github.com/jferdelyi/CPPActressMAS               *
 *  Copyright:   (c) 2023-Today, Jean-François Erdelyi                    *
 *                                                                        *
 *  CPP version of ActressMAS by Florin Leon                              *
 *  https://github.com/florinleon/ActressMas                              *
 *                                                                        *
 *  This program and the accompanying materials are made available under  *
 *  the terms of the Eclipse Public License 2.0, which is available at    *
 *  https://www.eclipse.org/legal/epl-2.0/ and in the LICENSE file.       *
 *                                                                        *
 *  SPDX-License-Identifier: EPL-2.0                                      *
 *                                                                        *
 **************************************************************************/

//! The tokens of the art direction (`tools/theme/tokens.json`, the single source of the colours and measures of the
//! interfaces): the colours of a theme, the measures, the contrast of two colours (WCAG 2.2, relative luminance).

use serde_json::Value;
use std::collections::BTreeMap;

/// The file of tokens, built into the console.
pub const TOKENS: &str = include_str!("../../theme/tokens.json");

/// A colour of the tokens.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Rgb(pub u8, pub u8, pub u8);

impl Rgb {
    /// A colour written `#rrggbb`, or nothing.
    pub fn parse(hex: &str) -> Option<Self> {
        let digits = hex.strip_prefix('#').filter(|digits| digits.len() == 6 && digits.is_ascii())?;
        let channel = |index: usize| u8::from_str_radix(&digits[index..index + 2], 16).ok();
        Some(Self(channel(0)?, channel(2)?, channel(4)?))
    }

    /// The relative luminance (WCAG 2.2).
    pub fn luminance(self) -> f64 {
        let linear = |channel: u8| {
            let value = f64::from(channel) / 255.0;
            if value <= 0.04045 { value / 12.92 } else { ((value + 0.055) / 1.055).powf(2.4) }
        };
        0.2126 * linear(self.0) + 0.7152 * linear(self.1) + 0.0722 * linear(self.2)
    }

    /// The contrast ratio of two colours, from 1 to 21 (WCAG 2.2).
    pub fn contrast(self, other: Self) -> f64 {
        let (lighter, darker) = if self.luminance() >= other.luminance() { (self, other) } else { (other, self) };
        (lighter.luminance() + 0.05) / (darker.luminance() + 0.05)
    }
}

/// A theme of the tokens.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Theme {
    /// Light.
    Light,
    /// Dark.
    Dark,
}

impl Theme {
    fn key(self) -> &'static str {
        match self {
            Self::Light => "light",
            Self::Dark => "dark",
        }
    }
}

/// The colours of a theme, by token name (`surface`, `text-muted`, `st-transit`...).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Palette {
    colors: BTreeMap<String, Rgb>,
}

impl Palette {
    /// The colours of a theme of the tokens built in.
    pub fn of(theme: Theme) -> Result<Self, String> {
        Self::parse(TOKENS, theme)
    }

    /// The colours of a theme of a file of tokens.
    pub fn parse(tokens: &str, theme: Theme) -> Result<Self, String> {
        let value: Value = serde_json::from_str(tokens).map_err(|error| format!("tokens: {error}"))?;
        let entries = value[theme.key()].as_object().ok_or_else(|| format!("tokens: no theme {}", theme.key()))?;
        let mut colors = BTreeMap::new();
        for (name, color) in entries {
            let hex = color.as_str().unwrap_or_default();
            colors.insert(name.clone(), Rgb::parse(hex).ok_or_else(|| format!("tokens: {name} is not a colour: {hex}"))?);
        }
        Ok(Self { colors })
    }

    /// A colour by its token name, or nothing.
    pub fn get(&self, name: &str) -> Option<Rgb> {
        self.colors.get(name).copied()
    }

    /// The token names.
    pub fn names(&self) -> impl Iterator<Item = &str> {
        self.colors.keys().map(String::as_str)
    }
}

/// The measures of the tokens, in points.
#[derive(Debug, Clone, PartialEq)]
pub struct Measures {
    /// The spacing steps, from the smallest.
    pub space: Vec<f32>,
    /// The size of the text.
    pub font_size: f32,
    /// The size of a small text.
    pub font_size_small: f32,
    /// The size of a title.
    pub font_size_title: f32,
    /// The size of a figure in a tile.
    pub font_size_figure: f32,
    /// The height of a row.
    pub row: f32,
    /// The radius of a card.
    pub radius: f32,
    /// The width of a border.
    pub border_width: f32,
}

impl Measures {
    /// The measures of the tokens built in.
    pub fn of_tokens() -> Result<Self, String> {
        let value: Value = serde_json::from_str(TOKENS).map_err(|error| format!("tokens: {error}"))?;
        let measures = &value["measures"];
        let number = |name: &str| measures[name].as_f64().map(|number| number as f32).ok_or_else(|| format!("tokens: no measure {name}"));
        let space = measures["space"].as_array().ok_or("tokens: no measure space")?.iter().filter_map(Value::as_f64).map(|step| step as f32).collect();
        Ok(Self {
            space,
            font_size: number("font_size")?,
            font_size_small: number("font_size_small")?,
            font_size_title: number("font_size_title")?,
            font_size_figure: number("font_size_figure")?,
            row: number("row")?,
            radius: number("radius")?,
            border_width: number("border_width")?,
        })
    }
}

/// The pairs drawn by the console: foreground, background, the ratio needed, the criterion of WCAG 2.2.
pub const PAIRS: &[(&str, &str, f64, &str)] = &[
    ("text", "bg", 4.5, "1.4.3"),
    ("text", "surface", 4.5, "1.4.3"),
    ("text", "surface-2", 4.5, "1.4.3"),
    ("text", "accent-soft", 4.5, "1.4.3"),
    ("text-muted", "bg", 4.5, "1.4.3"),
    ("text-muted", "surface", 4.5, "1.4.3"),
    ("text-muted", "surface-2", 4.5, "1.4.3"),
    ("on-accent", "accent", 4.5, "1.4.3"),
    ("on-accent", "accent-hover", 4.5, "1.4.3"),
    ("link", "surface", 4.5, "1.4.3, link"),
    ("warning", "surface", 4.5, "1.4.3, lost messages"),
    ("warning", "bg", 4.5, "1.4.3, lost messages"),
    ("critical", "surface", 4.5, "1.4.3, an error said under its field"),
    ("on-accent", "critical", 4.5, "1.4.3, the button that removes an agent"),
    ("accent", "surface", 3.0, "1.4.11, mark"),
    ("select", "surface", 3.0, "1.4.11, selected card"),
    ("accent", "accent-soft", 3.0, "1.4.11"),
    ("accent-2", "surface", 3.0, "1.4.11, secondary mark"),
    ("nav-text", "nav-bg", 4.5, "1.4.3"),
    ("nav-muted", "nav-bg", 4.5, "1.4.3"),
    ("nav-text", "nav-hover", 4.5, "1.4.3"),
    ("nav-selected-text", "nav-selected-bg", 4.5, "1.4.3"),
    ("nav-selected-icon", "nav-selected-bg", 3.0, "1.4.11"),
    ("nav-focus", "nav-bg", 3.0, "1.4.11"),
    ("border-strong", "surface", 3.0, "1.4.11, field border"),
    ("border-strong", "bg", 3.0, "1.4.11, field border"),
    ("focus", "surface", 3.0, "1.4.11"),
    ("focus", "bg", 3.0, "1.4.11"),
    ("focus", "surface-2", 3.0, "1.4.11"),
    ("good", "surface", 3.0, "1.4.11"),
    ("warning", "surface", 3.0, "1.4.11"),
    ("critical", "surface", 3.0, "1.4.11"),
    ("info", "surface", 3.0, "1.4.11"),
    ("st-active", "surface", 3.0, "1.4.11, agent state"),
    ("st-suspended", "surface", 3.0, "1.4.11, agent state"),
    ("st-transit", "surface", 3.0, "1.4.11, agent state"),
    ("st-dead", "surface", 3.0, "1.4.11, agent state"),
];

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_contrast_of_black_on_white_is_21_and_a_known_grey_falls_short() {
        assert!((Rgb(0, 0, 0).contrast(Rgb(255, 255, 255)) - 21.0).abs() < 1e-9);
        // #777777 on white: 4.48, just under the 4.5 of a text (the witness that the formula can fail a pair)
        let grey = Rgb::parse("#777777").unwrap().contrast(Rgb(255, 255, 255));
        assert!(grey > 4.47 && grey < 4.49, "{grey}");
    }

    #[test]
    fn both_themes_have_the_same_tokens_and_every_one_is_a_colour() {
        let light = Palette::of(Theme::Light).unwrap();
        let dark = Palette::of(Theme::Dark).unwrap();
        assert_eq!(light.names().collect::<Vec<_>>(), dark.names().collect::<Vec<_>>());
        assert_eq!(light.names().count(), 32);
        assert_eq!(Palette::parse(r##"{"light": {"text": "#12"}}"##, Theme::Light).unwrap_err(), "tokens: text is not a colour: #12");
    }

    #[test]
    fn every_pair_drawn_meets_its_contrast_in_both_themes() {
        let mut failures = Vec::new();
        for theme in [Theme::Light, Theme::Dark] {
            let palette = Palette::of(theme).unwrap();
            for (foreground, background, needed, criterion) in PAIRS {
                let ratio = palette.get(foreground).unwrap().contrast(palette.get(background).unwrap());
                if ratio < *needed {
                    failures.push(format!("{theme:?}: {foreground} on {background} {ratio:.2} < {needed} ({criterion})"));
                }
            }
        }
        assert!(failures.is_empty(), "{failures:#?}");
    }

    #[test]
    fn the_focus_is_the_orange_that_signals_never_the_blue_of_the_selection() {
        // A chosen card and the card that has the focus of the keyboard must not look alike
        for theme in [Theme::Light, Theme::Dark] {
            let palette = Palette::of(theme).unwrap();
            assert_ne!(palette.get("focus"), palette.get("select"), "{theme:?}");
            assert_eq!(palette.get("focus"), palette.get("accent-2"), "{theme:?}");
        }
    }

    #[test]
    fn the_measures_are_read() {
        let measures = Measures::of_tokens().unwrap();
        assert_eq!(measures.space, [4.0, 8.0, 12.0, 16.0, 24.0, 32.0]);
        assert_eq!((measures.row, measures.radius), (38.0, 10.0));
    }
}
