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

//! The window driven without a screen, its accessibility tree read: the parts of the dashboard and their names, no
//! control without a name nor with an icon glyph in it, nothing out of the window sideways at the comfortable and at
//! the smallest size, a choice sent to the reader, the window in English without a French word; the actions sent to the
//! reader, grey with why when they cannot be made, confirmed or read before they are sent, their outcome announced. The
//! captures are drawn by the example `captures`.

use cam_console::app::{ConsoleApp, Page, Settings, Source, ThemeChoice};
#[path = "fixtures/site.rs"]
mod fixture;

use cam_console::model::{AgentRow, EnvironmentReading, Lang, Reading};
use cam_console::reader::{self, Act, Command, Names, Outcome};
use cam_protocol::error::{Error, ErrorKind};
use cam_protocol::request::MessageContent;
use eframe::egui::{self, Key, Modifiers, Pos2, Rect};
use egui::accesskit::{Action, Live, Role, Toggled};
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use fixture::{AGENT_IDS, answer, info, site, types};
use serde_json::json;

fn settings(lang: Lang, theme: ThemeChoice) -> Settings {
    Settings { lang, theme, namespace: "site-lyon-nord".into() }
}

fn harness(settings: Settings, size: egui::Vec2) -> Harness<'static, ConsoleApp> {
    let mut harness = Harness::builder().with_size(size).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), site()));
    harness.run_steps(4);
    harness
}

/// An element of the window as AccessKit gives it to a screen reader.
#[derive(Debug)]
struct Element {
    role: Role,
    name: String,
    value: String,
    rect: Rect,
    target: bool,
}

/// The label that says this text: egui puts it in the name or in the value.
fn label<'a>(all: &'a [Element], text: &str) -> &'a Element {
    all.iter().find(|element| element.role == Role::Label && (element.name == text || element.value == text)).unwrap_or_else(|| panic!("no label « {text} »"))
}

const TILES: [&str; 4] = ["Environnements en ligne", "Agents", "Messages reçus par seconde", "Messages perdus (comptés)"];

/// Settings kept in memory, as eframe keeps them on disk.
#[derive(Default)]
struct Kept(std::collections::HashMap<String, String>);

impl eframe::Storage for Kept {
    fn get_string(&self, key: &str) -> Option<String> {
        self.0.get(key).cloned()
    }

    fn set_string(&mut self, key: &str, value: String) {
        self.0.insert(key.into(), value);
    }

    fn remove_string(&mut self, key: &str) {
        self.0.remove(key);
    }

    fn flush(&mut self) {}
}

fn elements(harness: &Harness<'_, ConsoleApp>) -> Vec<Element> {
    let scale = harness.ctx.pixels_per_point();
    harness
        .root()
        .children_recursive()
        .filter_map(|node| {
            let node = node.accesskit_node();
            if node.is_hidden() {
                return None;
            }
            let bounds = node.bounding_box()?;
            Some(Element {
                role: node.role(),
                name: node.label().unwrap_or_default(),
                value: node.value().unwrap_or_default(),
                rect: Rect::from_min_max(Pos2::new(bounds.x0 as f32 / scale, bounds.y0 as f32 / scale), Pos2::new(bounds.x1 as f32 / scale, bounds.y1 as f32 / scale)),
                target: node.data().supports_action(Action::Click) || node.data().supports_action(Action::Focus),
            })
        })
        .collect()
}

#[test]
fn the_dashboard_shows_its_parts_by_their_names() {
    let harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    // The sections, the cards of the environments and of the agents, the copy of the id: buttons, by their names
    for name in ["Vue d'ensemble", "Environnements", "Agents", "Diagnostic", "bornes-recharge", "stockage", "superviseur", "borne-01", "borne-12", "Copier l'id"] {
        harness.get_by_role_and_label(Role::Button, name);
    }
    for (role, name) in [(Role::ComboBox, "Thème"), (Role::ComboBox, "Langue"), (Role::TextInput, "Espace"), (Role::TextInput, "Chercher")] {
        harness.get_by_role_and_label(role, name);
    }
    // The tiles: three environments, sixteen agents, 412 messages per second from the two readings, two lost
    let texts: Vec<String> = elements(&harness).into_iter().map(|element| format!("{} {}", element.name, element.value)).collect();
    for wanted in ["Environnements en ligne", "Messages reçus par seconde", "412", "Messages perdus (comptés)", "dans « stockage »", "Parallèle", "24 tours/s", "2 perdus", "puissance_kw", "22,0"] {
        assert!(texts.iter().any(|text| text.contains(wanted)), "{wanted} not in {texts:?}");
    }
}

#[test]
fn every_control_has_a_name_without_an_icon_glyph() {
    for lang in [Lang::Fr, Lang::En] {
        let harness = harness(settings(lang, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
        for element in elements(&harness) {
            let said = format!("{}{}", element.name, element.value);
            // egui's scroll bars have no name: a screen reader says them by their role and their position, as any scroll bar
            if element.target && element.role != Role::ScrollBar {
                assert!(!said.trim().is_empty(), "{lang:?}: a {:?} without a name at {:?}", element.role, element.rect);
            }
            // Nothing a screen reader reads, control or text, holds an icon of the private area of Unicode
            assert!(!said.chars().any(|c| ('\u{E000}'..='\u{F8FF}').contains(&c)), "{lang:?}: an icon glyph in {said:?}");
        }
    }
}

#[test]
fn nothing_goes_out_of_the_window_sideways_at_the_comfortable_and_at_the_smallest_size() {
    for size in [egui::vec2(1440.0, 900.0), egui::vec2(960.0, 540.0)] {
        for page in ["Vue d'ensemble", "Environnements", "Agents", "Diagnostic"] {
            let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), size);
            harness.get_by_role_and_label(Role::Button, page).click();
            harness.run_steps(4);
            for element in elements(&harness) {
                let shown = element.rect.max.y > 0.0 && element.rect.min.y < size.y;
                assert!(!shown || (element.rect.min.x >= -0.5 && element.rect.max.x <= size.x + 0.5), "{size:?}, {page}: {:?} « {} » at {:?}", element.role, element.name, element.rect);
            }
        }
    }
}

#[test]
fn the_fields_are_as_tall_as_the_lists_beside_them() {
    for size in [egui::vec2(1440.0, 900.0), egui::vec2(960.0, 540.0)] {
        let all = elements(&harness(settings(Lang::Fr, ThemeChoice::Light), size));
        let height = |role: Role, name: &str| all.iter().find(|element| element.role == role && element.name == name).map(|element| element.rect.height()).expect(name);
        let list = height(Role::ComboBox, "Thème");
        for field in ["Espace", "Chercher"] {
            assert!((height(Role::TextInput, field) - list).abs() < 0.5, "{size:?}: « {field} » is {} high, the list {list}", height(Role::TextInput, field));
        }
    }
}

#[test]
fn the_figures_of_a_row_of_tiles_share_their_line() {
    // A title on two lines does not push its figure below the figures of the other tiles of its row
    for size in [egui::vec2(1440.0, 900.0), egui::vec2(960.0, 540.0)] {
        let all = elements(&harness(settings(Lang::Fr, ThemeChoice::Light), size));
        let mut rows: Vec<(f32, f32)> = Vec::new();
        for title in TILES {
            let title = label(&all, title);
            // Its figure: the first label under it, in its column
            let figure = all
                .iter()
                .filter(|element| element.role == Role::Label && (element.rect.min.x - title.rect.min.x).abs() < 0.5 && element.rect.min.y >= title.rect.max.y)
                .min_by(|a, b| a.rect.min.y.total_cmp(&b.rect.min.y))
                .expect("a figure under the title");
            rows.push((title.rect.min.y, figure.rect.min.y));
        }
        for (title, figure) in &rows {
            for (other_title, other_figure) in &rows {
                if (title - other_title).abs() < 0.5 {
                    assert!((figure - other_figure).abs() < 0.5, "{size:?}: figures at {figure} and {other_figure} in the same row: {rows:?}");
                }
            }
        }
    }
}

#[test]
fn no_separator_stands_alone_at_the_end_of_a_line() {
    // A separator stands between two facts of the same line: neither first nor last on it
    for size in [egui::vec2(1440.0, 900.0), egui::vec2(960.0, 540.0)] {
        for (lang, page) in [(Lang::Fr, "Environnements"), (Lang::En, "Environments")] {
            let mut harness = harness(settings(lang, ThemeChoice::Light), size);
            harness.get_by_role_and_label(Role::Button, page).click();
            harness.run_steps(4);
            let texts = texts(&harness);
            assert!(texts.iter().any(|text| text.contains(" · ")), "{size:?}, {lang:?}: {texts:?}");
            for text in texts.iter().map(|text| text.trim()).filter(|text| *text != "·") {
                assert!(!text.starts_with('·') && !text.ends_with('·'), "{size:?}, {lang:?}: « {text} »");
            }
        }
    }
}

#[test]
fn the_smallest_window_shows_the_tiles_in_one_row_and_an_environment_under_them() {
    let size = egui::vec2(960.0, 540.0);
    for (lang, titles) in [(Lang::Fr, TILES), (Lang::En, ["Environments online", "Agents", "Messages received per second", "Messages lost (counted)"])] {
        let all = elements(&harness(settings(lang, ThemeChoice::Light), size));
        let tops: Vec<f32> = titles.iter().map(|title| label(&all, title).rect.min.y).collect();
        assert!(tops.iter().all(|top| (top - tops[0]).abs() < 0.5), "{lang:?}: {tops:?}");
        let name = label(&all, "bornes-recharge").rect;
        // The page stops 24 points above the edge of the window, and fades just before
        assert!(name.max.y <= size.y - 24.0 - 12.0, "{lang:?}: {name:?}");
    }
}

#[test]
fn the_figures_of_the_overview_are_said_by_the_tiles_alone() {
    for (lang, subtitle) in [(Lang::Fr, "Espace site-lyon-nord"), (Lang::En, "Namespace site-lyon-nord")] {
        let all = elements(&harness(settings(lang, ThemeChoice::Light), egui::vec2(1440.0, 900.0)));
        let _ = label(&all, subtitle);
    }
}

#[test]
fn the_tiles_fill_their_rows() {
    // Four tiles: one row of four or two rows of two, never a tile alone on its row
    for size in [egui::vec2(1440.0, 900.0), egui::vec2(960.0, 540.0)] {
        let all = elements(&harness(settings(Lang::Fr, ThemeChoice::Light), size));
        let mut rows: Vec<(f32, usize)> = Vec::new();
        for title in TILES {
            let top = label(&all, title).rect.min.y;
            match rows.iter_mut().find(|(row, _)| (row - top).abs() < 0.5) {
                Some(row) => row.1 += 1,
                None => rows.push((top, 1)),
            }
        }
        assert!(rows.iter().all(|(_, count)| *count == rows[0].1), "{size:?}: {rows:?}");
    }
}

#[test]
fn a_card_chosen_keeps_its_content_in_place() {
    // Its thicker border does not move its content: the name of the chosen environment sits where the others sit
    let all = elements(&harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0)));
    let offset = |name: &str| {
        let card = all.iter().find(|element| element.role == Role::Button && element.name == name).unwrap_or_else(|| panic!("no card {name}"));
        let title = all.iter().find(|element| element.role == Role::Label && (element.name == name || element.value == name) && card.rect.contains_rect(element.rect)).expect("its name");
        title.rect.min - card.rect.min
    };
    let (chosen, other) = (offset("bornes-recharge"), offset("stockage"));
    assert!((chosen - other).length() < 0.25, "chosen {chosen:?}, other {other:?}");
}

/// The names of the controls Tab reaches, in turn, from the start of the window, until it comes back to the first.
fn tab_order(harness: &mut Harness<'_, ConsoleApp>) -> Vec<String> {
    let mut order: Vec<String> = Vec::new();
    for _ in 0..80 {
        harness.key_press(Key::Tab);
        harness.run_steps(1);
        let Some(focused) = harness.root().children_recursive().find(|node| node.accesskit_node().is_focused()) else {
            continue;
        };
        let node = focused.accesskit_node();
        // A control is named by its label; a label, by its value
        let name = node.label().filter(|label| !label.is_empty()).or_else(|| node.value()).unwrap_or_default();
        if order.first() == Some(&name) {
            break;
        }
        order.push(name);
    }
    order
}

#[test]
fn tab_reaches_every_control_in_the_order_of_reading() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    let order = tab_order(&mut harness);
    // The header from left to right, the sections, the page from top to bottom, then the agent on the right
    let wanted = ["Espace", "Thème", "Langue", "Vue d'ensemble", "Environnements", "Agents", "Diagnostic", "bornes-recharge", "stockage", "superviseur", "Chercher", "borne-01", "borne-12", "Copier l'id"];
    let positions: Vec<Option<usize>> = wanted.iter().map(|name| order.iter().position(|reached| reached == name)).collect();
    assert!(positions.iter().all(Option::is_some), "not reached: {:?} in {order:?}", wanted.iter().zip(&positions).filter(|(_, position)| position.is_none()).map(|(name, _)| name).collect::<Vec<_>>());
    assert!(positions.windows(2).all(|pair| pair[0] < pair[1]), "{order:?}");
}

#[test]
fn the_parts_of_the_header_do_not_overlap() {
    for size in [egui::vec2(1440.0, 900.0), egui::vec2(960.0, 540.0)] {
        let all = elements(&harness(settings(Lang::Fr, ThemeChoice::Light), size));
        let header = if size.x < 1300.0 { 92.0 } else { 56.0 };
        let parts: Vec<&Element> = all.iter().filter(|element| element.rect.max.y <= header && element.rect.area() > 0.0).collect();
        assert!(parts.len() >= 8, "{size:?}: {parts:?}");
        for (index, first) in parts.iter().enumerate() {
            for second in &parts[index + 1..] {
                // A label and the text it holds share their place, within a fraction of a point: only parts side by side are compared
                let nested = first.rect.expand(0.5).contains_rect(second.rect) || second.rect.expand(0.5).contains_rect(first.rect);
                assert!(nested || !first.rect.shrink(0.5).intersects(second.rect.shrink(0.5)), "{size:?}: « {}{} » {:?} over « {}{} » {:?}", first.name, first.value, first.rect, second.name, second.value, second.rect);
            }
        }
    }
}

#[test]
fn the_theme_chosen_is_the_theme_drawn() {
    for (choice, dark) in [(ThemeChoice::Light, false), (ThemeChoice::Dark, true)] {
        let harness = harness(settings(Lang::Fr, choice), egui::vec2(1440.0, 900.0));
        assert_eq!(harness.ctx.global_style().visuals.dark_mode, dark, "{choice:?}");
    }
}

#[test]
fn the_section_shown_is_the_section_selected_for_a_screen_reader() {
    let pages = ["Vue d'ensemble", "Environnements", "Agents", "Diagnostic"];
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    for page in pages {
        harness.get_by_role_and_label(Role::Button, page).click();
        harness.run_steps(2);
        for other in pages {
            // egui says a selected section as a pressed button
            let pressed = if other == page { Toggled::True } else { Toggled::False };
            assert_eq!(harness.get_by_role_and_label(Role::Button, other).accesskit_node().toggled(), Some(pressed), "{page} shown, {other}");
        }
    }
}

#[test]
fn the_settings_are_kept_from_one_launch_to_the_next() {
    let chosen = Settings { lang: Lang::En, theme: ThemeChoice::Dark, namespace: "site-lyon-nord".into() };
    let mut harness = harness(chosen.clone(), egui::vec2(1440.0, 900.0));
    let mut kept = Kept::default();
    eframe::App::save(harness.state_mut(), &mut kept);
    assert_eq!(Settings::load(Some(&kept)), chosen);
    // A namespace kept empty is not used: the default namespace is read
    kept.0.insert("cam-console.namespace".into(), String::new());
    assert_eq!(Settings::load(Some(&kept)).namespace, "default");
    assert_eq!(Settings::load(None), Settings::default());
}

#[test]
fn the_first_launch_speaks_english_and_french_once_chosen_is_kept() {
    assert_eq!(Settings::load(None).lang, Lang::En);
    let chosen = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "site-lyon-nord".into() };
    let mut harness = harness(chosen, egui::vec2(1440.0, 900.0));
    let mut kept = Kept::default();
    eframe::App::save(harness.state_mut(), &mut kept);
    assert_eq!(Settings::load(Some(&kept)).lang, Lang::Fr);
}

#[test]
fn a_namespace_typed_is_read_at_once() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    harness.get_by_role_and_label(Role::TextInput, "Espace").focus();
    harness.run_steps(1);
    harness.key_press_modifiers(Modifiers::COMMAND, Key::A);
    harness.get_by_role_and_label(Role::TextInput, "Espace").type_text("autre-site");
    harness.run_steps(1);
    harness.key_press(Key::Enter);
    harness.run_steps(2);
    assert_eq!(harness.state().commands().last(), Some(&Command::Namespace("autre-site".into())));
}

#[test]
fn the_diagnostic_says_its_checks_in_the_language_of_the_window() {
    // A namespace that cannot be joined: nothing is written on the disk, the check of the links says why
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "Pas Valide".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), site()));
    harness.run_steps(2);
    harness.get_by_role_and_label(Role::Button, "Diagnostic").click();
    harness.run_steps(2);
    harness.get_by_role_and_label(Role::Button, "Vérifier").click();
    let mut texts = Vec::new();
    for _ in 0..500 {
        harness.run_steps(1);
        texts = elements(&harness).into_iter().map(|element| format!("{} {}", element.name, element.value)).collect::<Vec<_>>();
        if texts.iter().any(|text| text.contains(" sur 5 ")) {
            break;
        }
        std::thread::sleep(std::time::Duration::from_millis(10));
    }
    assert!(texts.iter().any(|text| text.contains("Espace invalide « Pas Valide »")), "{texts:?}");
    assert!(texts.iter().any(|text| text.contains("échoue : liens")), "{texts:?}");
    assert!(!texts.iter().any(|text| text.contains("invalid namespace")), "{texts:?}");
}

#[test]
fn choosing_an_agent_sends_the_choice_to_the_reader() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    harness.get_by_role_and_label(Role::Button, "borne-03").click();
    harness.run_steps(2);
    assert_eq!(harness.state().commands().last(), Some(&Command::Select { environment: Some("e1".into()), agent: Some(AGENT_IDS[2].into()) }));
    harness.get_by_role_and_label(Role::Button, "stockage").click();
    harness.run_steps(2);
    assert_eq!(harness.state().commands().last(), Some(&Command::Select { environment: Some("e3".into()), agent: None }));
    harness.get_by_role_and_label(Role::Button, "batterie-02");
}

#[test]
fn the_sections_open_their_pages() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    harness.get_by_role_and_label(Role::Button, "Environnements").click();
    harness.run_steps(2);
    assert_eq!(harness.state().page(), Page::Environments);
    harness.get_by_role_and_label(Role::Label, "Compteurs du transport");
    harness.get_by_role_and_label(Role::Button, "Agents").click();
    harness.run_steps(2);
    assert_eq!(harness.state().page(), Page::Agents);
    harness.get_by_role_and_label(Role::Button, "gestionnaire-site");
    harness.get_by_role_and_label(Role::Button, "Diagnostic").click();
    harness.run_steps(2);
    harness.get_by_role_and_label(Role::Button, "Vérifier");
}

#[test]
fn each_page_says_its_title_once() {
    for page in ["Vue d'ensemble", "Environnements", "Agents", "Diagnostic"] {
        let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
        harness.get_by_role_and_label(Role::Button, page).click();
        harness.run_steps(4);
        let titles = elements(&harness).into_iter().filter(|element| element.role == Role::Label && (element.name == page || element.value == page)).count();
        assert_eq!(titles, 1, "{page}");
    }
}

#[test]
fn a_namespace_that_cannot_be_read_is_said_in_the_language_of_the_window() {
    for (lang, state, why) in [(Lang::Fr, "Espace inaccessible", "Espace invalide « Pas Valide »"), (Lang::En, "Namespace not reachable", "Invalid namespace \"Pas Valide\"")] {
        let failed = Reading { namespace: "Pas Valide".into(), error: Some(Error::new(ErrorKind::InvalidConfiguration, "invalid namespace Pas Valide")), ..Reading::default() };
        let settings = Settings { lang, theme: ThemeChoice::Light, namespace: "Pas Valide".into() };
        let size = egui::vec2(960.0, 540.0);
        let mut harness = Harness::builder().with_size(size).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), vec![failed]));
        harness.run_steps(4);
        let all = elements(&harness);
        let texts: Vec<String> = all.iter().map(|element| format!("{} {}", element.name, element.value)).collect();
        // The state in the header and in the card of the environments, why in the card, never the English message of the library
        let header = 92.0;
        let says = |element: &Element| format!("{}{}", element.name, element.value).contains(state);
        assert!(all.iter().any(|element| says(element) && element.rect.max.y <= header), "{lang:?}: {texts:?}");
        assert!(all.iter().any(|element| says(element) && element.rect.min.y > header), "{lang:?}: {texts:?}");
        // No figure for a namespace not read: no tile, no count in the sections
        for figure in [lang.pick("Environnements en ligne", "Environments online"), lang.pick("Messages perdus", "Messages lost"), "0 agent"] {
            assert!(!texts.iter().any(|text| text.contains(figure)), "{lang:?}: {figure} in {texts:?}");
        }
        assert!(texts.iter().any(|text| text.contains(why)), "{lang:?}: {texts:?}");
        assert!(!texts.iter().any(|text| text.contains("invalid namespace")), "{lang:?}: {texts:?}");
        for element in all.iter().filter(|element| element.rect.min.y < size.y) {
            assert!(element.rect.min.x >= -0.5 && element.rect.max.x <= size.x + 0.5, "{lang:?}: « {} » at {:?}", element.name, element.rect);
        }
    }
}

#[test]
fn every_count_agrees_with_its_noun() {
    // One environment, one agent, one message lost, one process: every noun in the singular, in both languages
    let one = AgentRow::of_answer(&json!({"agents": [{"id": "Gs1xxxxxxxxxxxx", "name": "gestionnaire-site", "type": "Superviseur", "state": "alive"}]}));
    let reading = |at_ms: u64, step: u64| Reading {
        at_ms,
        namespace: "site-lyon-nord".into(),
        network: None,
        processes: 1,
        environments: vec![EnvironmentReading {
            info: info("e2", "superviseur", "4c6a4504-f5cb-4229-8df7-d92be3a54262", 1),
            environment: Some(answer("sequential", 100 + 24 * step, 1_000 + 46 * step, 1)),
            agents: Some(one.clone()),
            types: types(&["Superviseur"]),
        }],
        agent: None,
        error: None,
    };
    for (lang, wanted, wrong) in [
        (Lang::Fr, ["1 agent", "1 processus", "1 vivant,", "1 perdu"], ["1 environnements", "1 agents", "1 vivants", "1 perdus"]),
        (Lang::En, ["1 agent", "1 process", "1 alive,", "1 lost"], ["1 environments", "1 agents", "1 processes", "1 processus"]),
    ] {
        let settings = settings(lang, ThemeChoice::Light);
        let readings = vec![reading(0, 0), reading(1000, 1)];
        let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), readings));
        harness.run_steps(4);
        let texts: Vec<String> = elements(&harness).into_iter().map(|element| format!("{} {}", element.name, element.value)).collect();
        for wanted in wanted {
            assert!(texts.iter().any(|text| text.contains(wanted)), "{lang:?}: {wanted} not in {texts:?}");
        }
        for wrong in wrong {
            assert!(!texts.iter().any(|text| text.contains(wrong)), "{lang:?}: {wrong} in {texts:?}");
        }
    }
}

#[test]
fn the_header_names_the_network_read() {
    let mut readings = site();
    for reading in &mut readings {
        reading.network = Some("Zenoh · tcp/10.0.0.2:7447".into());
    }
    // The field holds the URL; the page says the namespace read, not the text of the field
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "zenoh://10.0.0.2:7447/site-lyon-nord".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), readings));
    harness.run_steps(4);
    let texts: Vec<String> = elements(&harness).into_iter().map(|element| format!("{} {}", element.name, element.value)).collect();
    assert!(texts.iter().any(|text| text.contains("Zenoh · tcp/10.0.0.2:7447 · site-lyon-nord · 2 processus")), "{texts:?}");
    assert!(texts.iter().any(|text| text.contains("Espace site-lyon-nord")), "{texts:?}");
    // The field keeps the URL; no label says it
    let labels: Vec<String> = elements(&harness).into_iter().filter(|element| element.role == Role::Label).map(|element| format!("{}{}", element.name, element.value)).collect();
    assert!(!labels.iter().any(|text| text.contains("Boucle de la machine") || text.contains("zenoh://")), "{labels:?}");
}

#[test]
fn the_window_in_english_has_no_french_word() {
    let french = ['é', 'è', 'ê', 'à', 'ù', 'ç', 'ô', 'û', 'î', '«', '»'];
    let words = [" de ", " le ", " la ", " les ", " des ", " du ", "aucun", "agents de", "processus", "vivant", "perdu", "tours/s"];
    for page in ["Overview", "Environments", "Agents", "Diagnostic"] {
        let mut harness = harness(settings(Lang::En, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
        harness.get_by_role_and_label(Role::Button, page).click();
        harness.run_steps(4);
        for element in elements(&harness) {
            let said = format!("{} {}", element.name, element.value).to_lowercase();
            assert!(!said.contains(french), "{page}: « {said} »");
            assert!(!words.iter().any(|word| said.contains(word)), "{page}: « {said} »");
        }
    }
}

/// The site where every answer `environment` is changed.
fn site_where(change: impl Fn(&mut serde_json::Value)) -> Vec<Reading> {
    let mut readings = site();
    for environment in readings.iter_mut().flat_map(|reading| reading.environments.iter_mut()) {
        if let Some(answer) = environment.environment.as_mut() {
            change(answer);
        }
    }
    readings
}

fn harness_of(settings: Settings, size: egui::Vec2, readings: Vec<Reading>) -> Harness<'static, ConsoleApp> {
    let mut harness = Harness::builder().with_size(size).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), readings));
    harness.run_steps(4);
    harness
}

/// What the window says, name and value of each element.
fn texts(harness: &Harness<'_, ConsoleApp>) -> Vec<String> {
    elements(harness).into_iter().map(|element| format!("{} {}", element.name, element.value)).collect()
}

fn says(harness: &Harness<'_, ConsoleApp>, wanted: &str) -> bool {
    texts(harness).iter().any(|text| text.contains(wanted))
}

/// The actions sent to the reader, in order.
fn acts(harness: &Harness<'_, ConsoleApp>) -> Vec<Act> {
    harness.state().commands().iter().filter_map(|command| if let Command::Act(act) = command { Some(act.clone()) } else { None }).collect()
}

/// The name of the control that has the focus.
fn focused(harness: &Harness<'_, ConsoleApp>) -> String {
    harness.root().children_recursive().find(|node| node.accesskit_node().is_focused()).map(|node| node.accesskit_node().label().unwrap_or_default()).unwrap_or_default()
}

fn disabled(harness: &Harness<'_, ConsoleApp>, button: &str) -> bool {
    harness.get_by_role_and_label(Role::Button, button).accesskit_node().is_disabled()
}

/// A click on a button, brought into view first: the click is made where the button is drawn.
fn click(harness: &mut Harness<'_, ConsoleApp>, button: &str) {
    harness.get_by_role_and_label(Role::Button, button).scroll_to_me();
    harness.run_steps(3);
    harness.get_by_role_and_label(Role::Button, button).click();
    harness.run_steps(3);
}

/// The names the actions on the station 07 are said with.
fn station_07() -> Names {
    Names { environment: "bornes-recharge".into(), agent: "borne-07".into(), ..Names::default() }
}

#[test]
fn the_bar_of_an_environment_pauses_it_and_plays_one_turn() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    assert!(says(&harness, "En marche"));
    click(&mut harness, "Pause");
    let paused = Act { environment: "e1".into(), action: reader::Action::Pause, names: Names { environment: "bornes-recharge".into(), ..Names::default() } };
    assert_eq!(acts(&harness), std::slice::from_ref(&paused));
    // Until its outcome, the actions of that environment are grey, and the window says why
    assert!(disabled(&harness, "Un tour") && disabled(&harness, "Retirer…"));
    assert!(says(&harness, "Action en cours…"));
    harness.state_mut().take_outcome(Outcome { act: paused, result: Ok(json!({"cam-admin": 1, "op": "pause", "paused": true})) });
    harness.run_steps(3);
    assert!(says(&harness, "En pause : bornes-recharge."));
    assert!(!disabled(&harness, "Un tour"));
    click(&mut harness, "Un tour");
    assert_eq!(acts(&harness).last().map(|act| act.action.clone()), Some(reader::Action::Step));
}

#[test]
fn a_paused_environment_offers_to_resume() {
    let mut harness = harness_of(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0), site_where(|answer| answer["paused"] = json!(true)));
    assert!(says(&harness, "En pause") && !says(&harness, "En marche"));
    // Its card says it in place of its turns per second
    assert!(says(&harness, "en pause ·") && !says(&harness, "tours/s"));
    assert!(harness.query_by_role_and_label(Role::Button, "Pause").is_none());
    click(&mut harness, "Reprendre");
    assert_eq!(acts(&harness).last().map(|act| (act.environment.clone(), act.action.clone())), Some(("e1".into(), reader::Action::Resume)));
}

#[test]
fn removing_an_agent_asks_first_and_nothing_is_sent_until_it_is_confirmed() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    click(&mut harness, "Retirer…");
    harness.get_by_role_and_label(Role::Label, "Retirer borne-07 ?");
    assert!(says(&harness, "borne-07 s'arrête et quitte « bornes-recharge » à la frontière de tour. Cela ne se défait pas."));
    // Cancel has the focus first; Tab stays in the dialog
    assert_eq!(focused(&harness), "Annuler");
    for _ in 0..4 {
        harness.key_press(Key::Tab);
        harness.run_steps(1);
        assert!(["Annuler", "Retirer"].contains(&focused(&harness).as_str()), "{}", focused(&harness));
    }
    click(&mut harness, "Annuler");
    assert!(harness.query_by_role_and_label(Role::Button, "Annuler").is_none());
    click(&mut harness, "Retirer…");
    harness.key_press(Key::Escape);
    harness.run_steps(3);
    assert!(harness.query_by_role_and_label(Role::Button, "Annuler").is_none());
    assert!(acts(&harness).is_empty());
    click(&mut harness, "Retirer…");
    click(&mut harness, "Retirer");
    assert_eq!(acts(&harness), [Act { environment: "e1".into(), action: reader::Action::Remove { agent: AGENT_IDS[6].into() }, names: station_07() }]);
    assert!(harness.query_by_role_and_label(Role::Button, "Annuler").is_none());
}

#[test]
fn adding_an_agent_says_what_is_wrong_under_its_field_before_anything_is_sent() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    click(&mut harness, "Ajouter un agent…");
    harness.get_by_role_and_label(Role::Label, "Ajouter un agent dans « bornes-recharge »");
    harness.get_by_role_and_label(Role::ComboBox, "Type");
    click(&mut harness, "Ajouter");
    assert!(says(&harness, "Donne un nom à l'agent."));
    harness.get_by_role_and_label(Role::TextInput, "Nom").focus();
    harness.run_steps(1);
    harness.get_by_role_and_label(Role::TextInput, "Nom").type_text("borne-13");
    harness.get_by_role_and_label(Role::MultilineTextInput, "État sauvegardé (JSON, facultatif)").focus();
    harness.run_steps(1);
    harness.get_by_role_and_label(Role::MultilineTextInput, "État sauvegardé (JSON, facultatif)").type_text("{bad");
    harness.run_steps(1);
    click(&mut harness, "Ajouter");
    assert!(says(&harness, "JSON illisible : ") && !says(&harness, "Donne un nom à l'agent."));
    assert!(acts(&harness).is_empty());
    harness.get_by_role_and_label(Role::MultilineTextInput, "État sauvegardé (JSON, facultatif)").focus();
    harness.run_steps(1);
    harness.key_press_modifiers(Modifiers::COMMAND, Key::A);
    harness.get_by_role_and_label(Role::MultilineTextInput, "État sauvegardé (JSON, facultatif)").type_text(r#"{"last": "hi"}"#);
    harness.run_steps(1);
    click(&mut harness, "Ajouter");
    let added = reader::Action::Add { agent_type: "BorneRecharge".into(), name: "borne-13".into(), saved_state: Some(json!({"last": "hi"})) };
    assert_eq!(acts(&harness), [Act { environment: "e1".into(), action: added, names: Names { environment: "bornes-recharge".into(), agent: "borne-13".into(), agent_type: "BorneRecharge".into(), ..Names::default() } }]);
    assert!(harness.query_by_role_and_label(Role::Button, "Annuler").is_none());
}

#[test]
fn adding_an_environment_asks_the_program_of_the_one_chosen_and_refuses_an_empty_name() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    click(&mut harness, "Ajouter un environnement…");
    harness.get_by_role_and_label(Role::Label, "Ajouter un environnement");
    assert!(says(&harness, "Le programme de « bornes-recharge » le crée, s'il en crée."));
    click(&mut harness, "Ajouter");
    assert!(says(&harness, "Donne un nom à l'environnement."));
    assert!(acts(&harness).is_empty());
    harness.get_by_role_and_label(Role::TextInput, "Nom").focus();
    harness.run_steps(1);
    harness.get_by_role_and_label(Role::TextInput, "Nom").type_text("essai");
    harness.run_steps(1);
    click(&mut harness, "Ajouter");
    let created = Act { environment: "e1".into(), action: reader::Action::Create { name: "essai".into() }, names: Names { environment: "bornes-recharge".into(), destination: "essai".into(), ..Names::default() } };
    assert_eq!(acts(&harness), std::slice::from_ref(&created));
    assert!(harness.query_by_role_and_label(Role::Button, "Annuler").is_none());
    harness.state_mut().take_outcome(Outcome { act: created, result: Ok(json!({"cam-admin": 1, "op": "create", "name": "essai"})) });
    harness.run_steps(3);
    assert!(says(&harness, "Créé : « essai »."));
}

#[test]
fn stopping_an_environment_asks_first_with_its_agents_and_nothing_is_sent_until_it_is_confirmed() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    click(&mut harness, "Arrêter l'environnement…");
    harness.get_by_role_and_label(Role::Label, "Arrêter « bornes-recharge » ?");
    assert!(says(&harness, "« bornes-recharge » s'arrête avec ses agents (12). Cela ne se défait pas."));
    // Cancel has the focus first: Enter at once does not stop it
    assert_eq!(focused(&harness), "Annuler");
    click(&mut harness, "Annuler");
    assert!(harness.query_by_role_and_label(Role::Button, "Annuler").is_none());
    assert!(acts(&harness).is_empty());
    click(&mut harness, "Arrêter l'environnement…");
    click(&mut harness, "Arrêter");
    let stopped = Act { environment: "e1".into(), action: reader::Action::Stop, names: Names { environment: "bornes-recharge".into(), ..Names::default() } };
    assert_eq!(acts(&harness), std::slice::from_ref(&stopped));
    harness.state_mut().take_outcome(Outcome { act: stopped, result: Ok(json!({"cam-admin": 1, "op": "stop"})) });
    harness.run_steps(3);
    assert!(says(&harness, "Arrêté : bornes-recharge."));
}

#[test]
fn the_bar_of_the_environment_holds_on_one_line_its_icons_named_in_their_tooltip() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    let bar = ["Pause", "Un tour", "Ajouter un agent…", "Ajouter un environnement…", "Arrêter l'environnement…"];
    let all = elements(&harness);
    let tops: Vec<f32> = bar.iter().map(|name| all.iter().find(|element| element.role == Role::Button && element.name == *name).unwrap_or_else(|| panic!("no button « {name} »")).rect.min.y).collect();
    assert!(tops.iter().all(|top| (top - tops[0]).abs() < 0.5), "{tops:?}");
    // Its words in a label shown over the icon, not before the pointer is on it
    let shown = |harness: &Harness<'_, ConsoleApp>, text: &str| elements(harness).iter().any(|element| element.role == Role::Label && (element.name == text || element.value == text));
    assert!(!shown(&harness, "Ajouter un environnement…"));
    harness.get_by_role_and_label(Role::Button, "Ajouter un environnement…").hover();
    harness.run_steps(40);
    assert!(shown(&harness, "Ajouter un environnement…"));
    harness.get_by_role_and_label(Role::Button, "Un tour").hover();
    harness.run_steps(40);
    assert!(shown(&harness, "Un tour : joue un tour, puis met en pause"));
}

#[test]
fn an_agent_is_moved_where_its_type_is_accepted_and_the_selection_follows_it() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    // The storage accepts the stations, the supervisor does not: the storage only
    assert_eq!(harness.get_by_role_and_label(Role::ComboBox, "Déplacer vers").accesskit_node().value().as_deref(), Some("stockage"));
    click(&mut harness, "Déplacer");
    let moved = Act { environment: "e1".into(), action: reader::Action::Move { agent: AGENT_IDS[6].into(), to: "e3".into() }, names: Names { destination: "stockage".into(), ..station_07() } };
    assert_eq!(acts(&harness), std::slice::from_ref(&moved));
    harness.state_mut().take_outcome(Outcome { act: moved, result: Ok(json!({"cam-admin": 1, "op": "move"})) });
    harness.run_steps(3);
    assert_eq!(harness.state().commands().last(), Some(&Command::Select { environment: Some("e3".into()), agent: Some(AGENT_IDS[6].into()) }));
    assert!(says(&harness, "En route : borne-07 de « bornes-recharge » vers « stockage »."));
}

#[test]
fn a_client_that_only_reads_sees_the_actions_grey_and_why() {
    let harness = harness_of(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0), site_where(|answer| answer["role"] = json!("read")));
    for button in ["Pause", "Un tour", "Ajouter un agent…", "Ajouter un environnement…", "Arrêter l'environnement…", "Déplacer", "Retirer…", "Envoyer"] {
        assert!(disabled(&harness, button), "{button}");
    }
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."));
}

#[test]
fn a_message_is_sent_as_a_text_or_as_json_read_first() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    harness.get_by_role_and_label(Role::TextInput, "Message").focus();
    harness.run_steps(1);
    harness.get_by_role_and_label(Role::TextInput, "Message").type_text("bonjour");
    harness.run_steps(1);
    click(&mut harness, "Envoyer");
    let sent = Act { environment: "e1".into(), action: reader::Action::Send { agent: AGENT_IDS[6].into(), content: MessageContent::Text("bonjour".into()) }, names: station_07() };
    assert_eq!(acts(&harness), std::slice::from_ref(&sent));
    harness.state_mut().take_outcome(Outcome { act: sent, result: Ok(json!({"cam-admin": 1, "op": "send"})) });
    harness.run_steps(3);
    assert!(says(&harness, "Envoyé à borne-07 dans « bornes-recharge »."));
    harness.get_by_role_and_label(Role::CheckBox, "JSON").click();
    harness.get_by_role_and_label(Role::TextInput, "Message").focus();
    harness.run_steps(1);
    harness.get_by_role_and_label(Role::TextInput, "Message").type_text("{");
    harness.run_steps(1);
    click(&mut harness, "Envoyer");
    assert!(says(&harness, "JSON illisible : "));
    assert_eq!(acts(&harness).len(), 1);
}

#[test]
fn the_outcome_of_an_action_is_announced_without_moving_the_focus() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    harness.get_by_role_and_label(Role::TextInput, "Chercher").focus();
    harness.run_steps(2);
    let act = Act { environment: "e1".into(), action: reader::Action::Pause, names: Names { environment: "bornes-recharge".into(), ..Names::default() } };
    harness.state_mut().take_outcome(Outcome { act, result: Ok(json!({"cam-admin": 1, "op": "pause", "error": "not allowed", "role": "read"})) });
    harness.run_steps(3);
    let refused = "« bornes-recharge » refuse pause : ce client n'a que le rôle lecture.";
    let banner = harness.root().children_recursive().find(|node| format!("{}{}", node.accesskit_node().label().unwrap_or_default(), node.accesskit_node().value().unwrap_or_default()).contains(refused)).expect("the banner");
    assert_eq!(banner.accesskit_node().live(), Live::Polite);
    assert_eq!(focused(&harness), "Chercher");
}

#[test]
fn before_the_first_action_the_banner_says_there_is_none_yet() {
    for (lang, none) in [(Lang::Fr, "Aucune action pour l'instant."), (Lang::En, "No action yet.")] {
        let mut harness = harness(settings(lang, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
        assert!(says(&harness, none), "{lang:?}");
        let act = Act { environment: "e1".into(), action: reader::Action::Pause, names: Names { environment: "bornes-recharge".into(), ..Names::default() } };
        harness.state_mut().take_outcome(Outcome { act, result: Ok(json!({"cam-admin": 1, "op": "pause", "paused": true})) });
        harness.run_steps(3);
        assert!(!says(&harness, none), "{lang:?}");
    }
}

#[test]
fn the_page_does_not_move_when_the_banner_comes() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    let search = |harness: &Harness<'_, ConsoleApp>| elements(harness).into_iter().find(|element| element.role == Role::TextInput && element.name == "Chercher").expect("the field Chercher").rect;
    let before = search(&harness);
    // Its place is that of one line: a longer outcome takes the lines it needs
    let act = Act { environment: "e1".into(), action: reader::Action::Pause, names: Names { environment: "bornes-recharge".into(), ..Names::default() } };
    harness.state_mut().take_outcome(Outcome { act, result: Ok(json!({"cam-admin": 1, "op": "pause", "paused": true})) });
    harness.run_steps(3);
    assert!(says(&harness, "En pause : bornes-recharge."));
    assert_eq!(before, search(&harness));
}

#[test]
fn tab_reaches_the_actions_in_the_order_of_reading() {
    let mut harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 900.0));
    let order = tab_order(&mut harness);
    let wanted = ["superviseur", "Pause", "Un tour", "Ajouter un agent…", "Chercher", "borne-12", "Copier l'id", "Déplacer vers", "Déplacer", "Retirer…", "Message", "JSON", "Envoyer"];
    let positions: Vec<Option<usize>> = wanted.iter().map(|name| order.iter().position(|reached| reached == name)).collect();
    assert!(positions.iter().all(Option::is_some), "not reached: {:?} in {order:?}", wanted.iter().zip(&positions).filter(|(_, position)| position.is_none()).map(|(name, _)| name).collect::<Vec<_>>());
    assert!(positions.windows(2).all(|pair| pair[0] < pair[1]), "{order:?}");
}

#[test]
fn the_dialogs_fit_in_the_smallest_window_and_speak_the_language_of_the_window() {
    let french = ['é', 'è', 'ê', 'à', 'ù', 'ç', 'ô', 'û', 'î', '«', '»'];
    let size = egui::vec2(960.0, 540.0);
    for lang in [Lang::Fr, Lang::En] {
        for (opener, cancel) in [(lang.pick("Retirer…", "Remove…"), lang.pick("Annuler", "Cancel")), (lang.pick("Ajouter un agent…", "Add an agent…"), lang.pick("Annuler", "Cancel"))] {
            let mut harness = harness(settings(lang, ThemeChoice::Light), size);
            click(&mut harness, opener);
            let cancel = harness.get_by_role_and_label(Role::Button, cancel).accesskit_node().bounding_box().expect("its place");
            let scale = harness.ctx.pixels_per_point();
            assert!(cancel.x0 as f32 / scale >= 0.0 && cancel.x1 as f32 / scale <= size.x && cancel.y1 as f32 / scale <= size.y, "{lang:?} {opener}: {cancel:?}");
            for element in elements(&harness) {
                let shown = element.rect.max.y > 0.0 && element.rect.min.y < size.y;
                assert!(!shown || (element.rect.min.x >= -0.5 && element.rect.max.x <= size.x + 0.5), "{lang:?} {opener}: {:?} « {} » at {:?}", element.role, element.name, element.rect);
                let said = format!("{} {}", element.name, element.value).to_lowercase();
                assert!(lang == Lang::Fr || !said.contains(french), "{opener}: « {said} »");
            }
        }
    }
}

/// The corners of the box drawn in the check box named so: the radius of each square shape within its bounds.
fn box_corners(harness: &Harness<'_, ConsoleApp>, label: &str) -> Vec<u8> {
    let scale = harness.ctx.pixels_per_point();
    let bounds = harness.get_by_role_and_label(Role::CheckBox, label).accesskit_node().bounding_box().unwrap();
    let within = Rect::from_min_max(Pos2::new(bounds.x0 as f32 / scale, bounds.y0 as f32 / scale), Pos2::new(bounds.x1 as f32 / scale, bounds.y1 as f32 / scale));
    harness
        .output()
        .shapes
        .iter()
        .filter_map(|clipped| match &clipped.shape {
            egui::Shape::Rect(shape) if within.contains_rect(shape.rect) && (shape.rect.width() - shape.rect.height()).abs() < 0.5 => Some(shape.corner_radius.nw),
            _ => None,
        })
        .collect()
}

#[test]
fn the_box_json_is_drawn_square_not_round_as_a_radio_button() {
    // Tall enough for the box, under the agent, to be drawn without scrolling
    let harness = harness(settings(Lang::Fr, ThemeChoice::Light), egui::vec2(1440.0, 1200.0));
    let corners = box_corners(&harness, "JSON");
    assert!(!corners.is_empty() && corners.iter().all(|corner| *corner <= 3), "{corners:?}");
}
