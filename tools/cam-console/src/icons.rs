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

//! The fonts of the window (Inter for the text, JetBrains Mono for ids and JSON, Lucide for the icons: assets/fonts),
//! and the icons it uses, by their Lucide name and code point.

use eframe::egui::{FontData, FontDefinitions, FontFamily, FontId, RichText};
use std::sync::Arc;

/// The family of the icons.
pub const ICONS: &str = "lucide";

/// The family of the titles (Inter semi-bold).
pub const TITLES: &str = "inter-semibold";

/// An icon of Lucide: its name and its code point in `lucide.ttf`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Icon {
    /// Its name in Lucide.
    pub name: &'static str,
    /// Its code point.
    pub glyph: char,
}

impl Icon {
    /// The icon as a text of a size.
    pub fn text(self, size: f32) -> RichText {
        RichText::new(self.glyph.to_string()).font(FontId::new(size, FontFamily::Name(ICONS.into())))
    }
}

/// The overview.
pub const OVERVIEW: Icon = Icon { name: "layout-grid", glyph: '\u{e0ff}' };
/// An environment.
pub const ENVIRONMENT: Icon = Icon { name: "app-window", glyph: '\u{e426}' };
/// An agent.
pub const AGENT: Icon = Icon { name: "user", glyph: '\u{e19f}' };
/// The diagnostic.
pub const DIAGNOSTIC: Icon = Icon { name: "activity", glyph: '\u{e038}' };
/// Copy.
pub const COPY: Icon = Icon { name: "copy", glyph: '\u{e09e}' };
/// Search.
pub const SEARCH: Icon = Icon { name: "search", glyph: '\u{e151}' };
/// The last reading.
pub const EYE: Icon = Icon { name: "eye", glyph: '\u{e0ba}' };
/// An agent in transit.
pub const TRANSIT: Icon = Icon { name: "arrow-right", glyph: '\u{e049}' };
/// A dead agent.
pub const DEAD: Icon = Icon { name: "x", glyph: '\u{e1b2}' };
/// A process.
pub const PROCESS: Icon = Icon { name: "cpu", glyph: '\u{e0a9}' };
/// A check that passed.
pub const OK: Icon = Icon { name: "circle-check", glyph: '\u{e226}' };
/// A warning.
pub const WARNING: Icon = Icon { name: "triangle-alert", glyph: '\u{e193}' };
/// An error.
pub const ERROR: Icon = Icon { name: "circle-x", glyph: '\u{e084}' };

/// Pause, and an environment paused.
pub const PAUSE: Icon = Icon { name: "pause", glyph: '\u{e12e}' };
/// Resume, and an environment running.
pub const PLAY: Icon = Icon { name: "play", glyph: '\u{e13c}' };
/// One turn.
pub const STEP: Icon = Icon { name: "step-forward", glyph: '\u{e3ea}' };
/// Add, in the window: a zone, a wanderer.
pub const PLUS: Icon = Icon { name: "plus", glyph: '\u{e13d}' };
/// Add an agent.
pub const USER_PLUS: Icon = Icon { name: "user-plus", glyph: '\u{e1a2}' };
/// Add an environment.
pub const SQUARE_PLUS: Icon = Icon { name: "square-plus", glyph: '\u{e173}' };
/// Remove an agent, stop an environment.
pub const TRASH: Icon = Icon { name: "trash-2", glyph: '\u{e18d}' };
/// Move an agent.
pub const MOVE: Icon = Icon { name: "arrow-right-left", glyph: '\u{e417}' };
/// Send a message.
pub const SEND: Icon = Icon { name: "send", glyph: '\u{e152}' };

/// Every icon used.
pub const ALL: [Icon; 22] = [OVERVIEW, ENVIRONMENT, AGENT, DIAGNOSTIC, COPY, SEARCH, EYE, TRANSIT, DEAD, PROCESS, OK, WARNING, ERROR, PAUSE, PLAY, STEP, PLUS, USER_PLUS, SQUARE_PLUS, TRASH, MOVE, SEND];

/// The fonts of the window: Inter first for the text, JetBrains Mono first for the monospace, egui's own behind them
/// for any character they lack, Inter semi-bold for the titles, Lucide for the icons.
pub fn fonts() -> FontDefinitions {
    let mut fonts = FontDefinitions::default();
    for (name, bytes) in [
        ("inter", &include_bytes!("../assets/fonts/Inter-Regular.ttf")[..]),
        (TITLES, &include_bytes!("../assets/fonts/Inter-SemiBold.ttf")[..]),
        ("jetbrains-mono", &include_bytes!("../assets/fonts/JetBrainsMono-Regular.ttf")[..]),
        (ICONS, &include_bytes!("../assets/fonts/lucide.ttf")[..]),
    ] {
        fonts.font_data.insert(name.into(), Arc::new(FontData::from_static(bytes)));
    }
    let proportional = fonts.families.entry(FontFamily::Proportional).or_default();
    proportional.insert(0, "inter".into());
    let fallback = proportional.clone();
    fonts.families.entry(FontFamily::Monospace).or_default().insert(0, "jetbrains-mono".into());
    let mut titles = vec![TITLES.to_string()];
    titles.extend(fallback);
    fonts.families.insert(FontFamily::Name(TITLES.into()), titles);
    fonts.families.insert(FontFamily::Name(ICONS.into()), vec![ICONS.into()]);
    fonts
}
