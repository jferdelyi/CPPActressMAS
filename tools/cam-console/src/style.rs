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

//! The tokens of the art direction applied to egui: the colours of each theme, the spacing, the text sizes, the focus
//! ring.

use crate::icons::{self, TITLES};
use crate::theme::{Measures, Palette, Rgb, Theme as Tokens};
use eframe::egui::{self, Color32, CornerRadius, FontFamily, FontId, Stroke, StrokeKind, TextStyle, Theme, Visuals};

/// The colours the window draws, from the tokens.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Colors {
    pub bg: Color32,
    pub surface: Color32,
    pub surface_2: Color32,
    pub border: Color32,
    pub border_strong: Color32,
    pub text: Color32,
    pub text_muted: Color32,
    pub accent: Color32,
    pub on_accent: Color32,
    pub accent_soft: Color32,
    pub focus: Color32,
    pub select: Color32,
    pub accent_2: Color32,
    pub nav_bg: Color32,
    pub nav_text: Color32,
    pub nav_muted: Color32,
    pub nav_hover: Color32,
    pub nav_selected_bg: Color32,
    pub nav_selected_text: Color32,
    pub nav_selected_icon: Color32,
    pub nav_marker: Color32,
    pub good: Color32,
    pub warning: Color32,
    pub critical: Color32,
    pub st_active: Color32,
    pub st_suspended: Color32,
    pub st_transit: Color32,
    pub st_dead: Color32,
}

impl Colors {
    /// The colours of the dark or the light theme.
    pub fn of(dark: bool) -> Self {
        let palette = Palette::of(if dark { Tokens::Dark } else { Tokens::Light }).unwrap_or_else(|error| panic!("{error}"));
        let color = |name: &str| {
            let Rgb(red, green, blue) = palette.get(name).unwrap_or_else(|| panic!("no token {name}"));
            Color32::from_rgb(red, green, blue)
        };
        Self {
            bg: color("bg"),
            surface: color("surface"),
            surface_2: color("surface-2"),
            border: color("border"),
            border_strong: color("border-strong"),
            text: color("text"),
            text_muted: color("text-muted"),
            accent: color("accent"),
            on_accent: color("on-accent"),
            accent_soft: color("accent-soft"),
            focus: color("focus"),
            select: color("select"),
            accent_2: color("accent-2"),
            nav_bg: color("nav-bg"),
            nav_text: color("nav-text"),
            nav_muted: color("nav-muted"),
            nav_hover: color("nav-hover"),
            nav_selected_bg: color("nav-selected-bg"),
            nav_selected_text: color("nav-selected-text"),
            nav_selected_icon: color("nav-selected-icon"),
            nav_marker: color("nav-marker"),
            good: color("good"),
            warning: color("warning"),
            critical: color("critical"),
            st_active: color("st-active"),
            st_suspended: color("st-suspended"),
            st_transit: color("st-transit"),
            st_dead: color("st-dead"),
        }
    }

    /// The colours of the theme a widget is drawn in.
    pub fn of_ui(ui: &egui::Ui) -> Self {
        Self::of(ui.visuals().dark_mode)
    }
}

/// The measures of the tokens.
pub fn measures() -> Measures {
    Measures::of_tokens().unwrap_or_else(|error| panic!("{error}"))
}

/// The width of the focus ring.
pub const FOCUS_RING: f32 = 2.0;

/// The focus ring, around the widget that has the keyboard's focus, on its layer, the same for every control (WCAG
/// 2.4.7): the focus token stands at 3:1 at least against the page, a card and a field (1.4.11).
pub fn focus_ring(ctx: &egui::Context) {
    let Some(response) = ctx.memory(|memory| memory.focused()).and_then(|id| ctx.read_response(id)) else {
        return;
    };
    let focus = Colors::of(ctx.global_style().visuals.dark_mode).focus;
    ctx.layer_painter(response.layer_id).rect_stroke(response.interact_rect.expand(FOCUS_RING), CornerRadius::same(6), Stroke::new(FOCUS_RING, focus), StrokeKind::Outside);
}

/// The style of both themes, and the fonts.
pub fn install(ctx: &egui::Context) {
    let measures = measures();
    for theme in [Theme::Dark, Theme::Light] {
        ctx.style_mut_of(theme, |style| {
            style.spacing.item_spacing = egui::vec2(measures.space[1], measures.space[1]);
            style.spacing.button_padding = egui::vec2(measures.space[2], 6.0);
            style.spacing.interact_size.y = 32.0;
            style.text_styles = [
                (TextStyle::Heading, FontId::new(measures.font_size_title, FontFamily::Name(TITLES.into()))),
                (TextStyle::Body, FontId::proportional(measures.font_size)),
                (TextStyle::Button, FontId::proportional(measures.font_size)),
                (TextStyle::Small, FontId::proportional(measures.font_size_small)),
                (TextStyle::Monospace, FontId::monospace(13.0)),
            ]
            .into();
            paint(&mut style.visuals, theme == Theme::Dark);
        });
    }
    ctx.set_fonts(icons::fonts());
}

fn paint(visuals: &mut Visuals, dark: bool) {
    let colors = Colors::of(dark);
    visuals.panel_fill = colors.bg;
    visuals.window_fill = colors.surface;
    visuals.window_stroke = Stroke::new(1.0, colors.border);
    visuals.extreme_bg_color = colors.surface;
    visuals.faint_bg_color = colors.surface_2;
    visuals.hyperlink_color = colors.accent;
    visuals.selection.bg_fill = colors.accent_soft;
    visuals.selection.stroke = Stroke::new(1.0, colors.text);
    visuals.warn_fg_color = colors.warning;
    visuals.error_fg_color = colors.critical;
    visuals.weak_text_color = Some(colors.text_muted);
    visuals.override_text_color = Some(colors.text);
    for widget in [&mut visuals.widgets.noninteractive, &mut visuals.widgets.inactive, &mut visuals.widgets.hovered, &mut visuals.widgets.active, &mut visuals.widgets.open] {
        widget.corner_radius = CornerRadius::same(8);
        widget.fg_stroke.color = colors.text;
        widget.bg_fill = colors.surface;
        widget.weak_bg_fill = colors.surface;
        widget.bg_stroke = Stroke::new(1.0, colors.border);
    }
    // A control at rest is told by its edge (WCAG 1.4.11): the strong border, 3:1 against the page and a card
    visuals.widgets.inactive.bg_stroke = Stroke::new(1.0, colors.border_strong);
    visuals.widgets.hovered.weak_bg_fill = colors.surface_2;
    visuals.widgets.hovered.bg_fill = colors.surface_2;
    visuals.widgets.hovered.bg_stroke = Stroke::new(1.0, colors.accent);
    visuals.widgets.active.bg_stroke = Stroke::new(1.0, colors.accent);
    visuals.widgets.open.bg_stroke = Stroke::new(1.0, colors.accent);
}
