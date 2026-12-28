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

//! The window of the wanderers driven without a screen, its accessibility tree read: each zone and each agent by its
//! name, a drag that asks a move, a wanderer drawn where it was dropped and sent its place, in another zone or in its
//! own, the same move from the keyboard, a drop refused and why, the map frozen, the outcome announced, a wanderer
//! added, an agent removed once confirmed; a wanderer under the pointer or carried held at each reading where the
//! pointer found it; the box of the walls, what it shows and the messages it sends, drawn square; a scenario saved (the
//! zones paused, the states read, the file written, the zones let run again) and loaded once confirmed; no control
//! without a name, nothing out of the window sideways, no French word in English; the window woken by a reading.
//! The captures are drawn by the example `wanderers-captures`.

#[path = "fixtures/zones.rs"]
mod fixture;
#[path = "fixtures/states.rs"]
mod saved;
#[path = "../../../../tools/support/temporary_folder.rs"]
mod temporary_folder;

use cam_console::app::{Settings, ThemeChoice};
use cam_console::model::Lang;
use cam_console::reader::{Act, Action, Command, Names, Outcome, ReaderConfig};
use cam_protocol::error::{Error, ErrorKind};
use cam_protocol::network::Network;
use cam_protocol::request::MessageContent;
use cam_wanderers::app::{Source, WanderersApp};
use cam_wanderers::scenario::{SavedAgent, SavedEnvironment, Scenario};
use cam_wanderers::scene::{HEADER, INSET, UNPLACED, WanderersReading};
use eframe::egui::{self, Key, Modifiers, Pos2, Rect, Vec2, vec2};
use egui::accesskit::{Live, Role, Toggled};
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use fixture::{agent_id, moved, wanderer, with_zone, zone_id, zones};
use saved::states;
use serde_json::json;
use std::path::Path;
use temporary_folder::TemporaryFolder;

const COMFORTABLE: Vec2 = vec2(1440.0, 900.0);
const SMALLEST: Vec2 = vec2(960.0, 540.0);

fn harness_of(lang: Lang, size: Vec2, reading: WanderersReading) -> Harness<'static, WanderersApp> {
    let settings = Settings { lang, theme: ThemeChoice::Light, namespace: "wanderers".into() };
    let mut harness = Harness::builder().with_size(size).build_eframe(move |cc| WanderersApp::new(cc, settings, Source::Given(Vec::new()), vec![reading]));
    harness.run_steps(4);
    harness
}

fn harness(lang: Lang) -> Harness<'static, WanderersApp> {
    harness_of(lang, COMFORTABLE, zones("act"))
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

fn elements(harness: &Harness<'_, WanderersApp>) -> Vec<Element> {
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
                target: node.data().supports_action(egui::accesskit::Action::Click) || node.data().supports_action(egui::accesskit::Action::Focus),
            })
        })
        .collect()
}

/// Where an element named so is, on the screen.
fn centre(harness: &Harness<'_, WanderersApp>, name: &str) -> Pos2 {
    elements(harness).into_iter().find(|element| element.name == name).unwrap_or_else(|| panic!("no « {name} »")).rect.center()
}

/// True when the window says this text, in a name or a value.
fn says(harness: &Harness<'_, WanderersApp>, text: &str) -> bool {
    elements(harness).iter().any(|element| element.name.contains(text) || element.value.contains(text))
}

/// Drag with the pointer from a place to another, a frame for each step, as a hand does.
fn drag(harness: &mut Harness<'_, WanderersApp>, from: Pos2, to: Pos2) {
    harness.hover_at(from);
    harness.run_steps(1);
    harness.drag_at(from);
    harness.run_steps(1);
    for step in 1..=4 {
        harness.hover_at(from + (to - from) * step as f32 / 4.0);
        harness.run_steps(1);
    }
    harness.drop_at(to);
    harness.run_steps(2);
}

/// The actions sent to the reader.
fn acts(harness: &Harness<'_, WanderersApp>) -> Vec<Act> {
    harness
        .state()
        .commands()
        .iter()
        .filter_map(|command| match command {
            Command::Act(act) => Some(act.clone()),
            _ => None,
        })
        .collect()
}

/// The move of wanderer-2 from zone-1 to zone-4.
fn wanderer_2_to_zone_4() -> Act {
    let names = Names { environment: "zone-1".into(), agent: "wanderer-2".into(), destination: "zone-4".into(), ..Names::default() };
    Act { environment: zone_id(1), action: Action::Move { agent: agent_id(2), to: zone_id(4) }, names }
}

fn click(harness: &mut Harness<'_, WanderersApp>, name: &str) {
    harness.get_by_label(name).click();
    harness.run_steps(3);
}

/// A point of the field of a zone, x and y from 0 to 1, from where the zone is on the screen.
fn point_in(harness: &Harness<'_, WanderersApp>, zone: &str, (x, y): (f32, f32)) -> Pos2 {
    let rect = elements(harness).into_iter().find(|element| element.name == zone).unwrap_or_else(|| panic!("no « {zone} »")).rect;
    let field = Rect::from_min_max(rect.min + vec2(INSET, HEADER), rect.max - vec2(INSET, UNPLACED));
    field.min + vec2(x * field.width(), y * field.height())
}

/// The places sent to the wanderers: the zone, the wanderer, x and y.
fn places(harness: &Harness<'_, WanderersApp>) -> Vec<(String, String, (f64, f64))> {
    acts(harness)
        .into_iter()
        .filter_map(|act| match act.action {
            Action::Send { agent, content: MessageContent::Json(content) } => Some((act.environment, agent, (content["place"]["x"].as_f64()?, content["place"]["y"].as_f64()?))),
            _ => None,
        })
        .collect()
}

/// The pointer away from the map, in the corner of the panel: no dot is held under it.
fn pointer_away(harness: &mut Harness<'_, WanderersApp>) {
    harness.hover_at(Pos2::new(1400.0, 860.0));
    harness.run_steps(2);
}

/// The answer of zone-1 to the move of wanderer-2.
fn on_its_way() -> Outcome {
    Outcome { act: wanderer_2_to_zone_4(), result: Ok(json!({"cam-admin": 1, "op": "move", "agent": agent_id(2), "to": zone_id(4)})) }
}

#[test]
fn a_paused_zone_says_so_and_a_map_without_a_zone_says_why() {
    let mut reading = zones("act");
    reading.reading.environments[1].environment.as_mut().unwrap()["paused"] = json!(true);
    let harness = harness_of(Lang::En, COMFORTABLE, reading);
    harness.get_by_role_and_label(Role::Button, "zone-1, 3 agents");
    harness.get_by_role_and_label(Role::Button, "zone-2, 3 agents, paused");

    let mut nobody = zones("act");
    nobody.reading.environments.clear();
    assert!(says(&harness_of(Lang::En, COMFORTABLE, nobody.clone()), "No environment in \"wanderers\"."));
    nobody.reading.error = Some(Error::new(ErrorKind::Unreachable, "no answer"));
    assert!(says(&harness_of(Lang::En, COMFORTABLE, nobody), "Network not reached: no answer"));
}

#[test]
fn the_map_shows_each_zone_and_each_agent_by_its_name() {
    let harness = harness(Lang::Fr);
    for zone in 1..=4 {
        harness.get_by_role_and_label(Role::Button, &format!("zone-{zone}, 3 agents"));
        for wanderer in 3 * zone - 2..=3 * zone {
            harness.get_by_role_and_label(Role::Button, &format!("wanderer-{wanderer}, zone-{zone}"));
        }
    }
    harness.get_by_role_and_label(Role::Button, "Figer l'affichage");
    assert!(says(&harness, "« wanderers » · 4 environnements · 12 agents"));
    // The agents are drawn where they are: wanderer-1 above and left of wanderer-3, zone-1 left of zone-2
    let (first, third) = (centre(&harness, "wanderer-1, zone-1"), centre(&harness, "wanderer-3, zone-1"));
    assert!(first.x < third.x && first.y < third.y, "{first:?} {third:?}");
    assert!(centre(&harness, "zone-1, 3 agents").x < centre(&harness, "zone-2, 3 agents").x);
}

#[test]
fn every_control_has_a_name_without_an_icon_glyph() {
    for lang in [Lang::Fr, Lang::En] {
        let mut harness = harness(lang);
        // With the panel of an agent open: its list of destinations, its buttons, the field of the name
        click(&mut harness, "wanderer-2, zone-1");
        for element in elements(&harness) {
            let said = format!("{}{}", element.name, element.value);
            if element.target && element.role != Role::ScrollBar {
                assert!(!said.trim().is_empty(), "{lang:?}: a {:?} without a name at {:?}", element.role, element.rect);
            }
            assert!(!said.chars().any(|c| ('\u{E000}'..='\u{F8FF}').contains(&c)), "{lang:?}: an icon glyph in {said:?}");
        }
    }
}

#[test]
fn nothing_goes_out_of_the_window_sideways_at_the_comfortable_and_at_the_smallest_size() {
    for size in [COMFORTABLE, SMALLEST] {
        let mut harness = harness_of(Lang::Fr, size, zones("act"));
        click(&mut harness, "wanderer-2, zone-1");
        for element in elements(&harness) {
            let shown = element.rect.max.y > 0.0 && element.rect.min.y < size.y;
            assert!(!shown || (element.rect.min.x >= -0.5 && element.rect.max.x <= size.x + 0.5), "{size:?}: {:?} « {} » at {:?}", element.role, element.name, element.rect);
        }
    }
}

#[test]
fn the_window_in_english_has_no_french_word() {
    let french = ['é', 'è', 'ê', 'à', 'ù', 'ç', 'ô', 'û', 'î', '«', '»'];
    let words = [" de ", " le ", " la ", " les ", " des ", " du ", "aucun", "errant", "zone de", "figer", "déposer"];
    let mut harness = harness(Lang::En);
    click(&mut harness, "wanderer-2, zone-1");
    for element in elements(&harness) {
        let said = format!("{} {}", element.name, element.value).to_lowercase();
        assert!(!said.contains(french), "« {said} »");
        assert!(!words.iter().any(|word| said.contains(word)), "« {said} »");
    }
}

#[test]
fn dragging_wanderer_2_to_zone_4_asks_its_move_and_the_outcome_is_announced() {
    let mut harness = harness(Lang::Fr);
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), centre(&harness, "zone-4, 3 agents"));
    drag(&mut harness, from, to);
    assert_eq!(acts(&harness), [wanderer_2_to_zone_4()]);

    // The banner says it, in a polite live region: a screen reader reads it without the focus moving
    let outcome = Outcome { act: wanderer_2_to_zone_4(), result: Ok(json!({"cam-admin": 1, "op": "move", "agent": agent_id(2), "to": zone_id(4)})) };
    harness.state_mut().take_outcome(outcome);
    harness.run_steps(3);
    let said = "En route : wanderer-2 de « zone-1 » vers « zone-4 ».";
    let banner = harness.root().children_recursive().find(|node| format!("{}{}", node.accesskit_node().label().unwrap_or_default(), node.accesskit_node().value().unwrap_or_default()) == said).expect("the banner");
    assert_eq!(banner.accesskit_node().live(), Live::Polite);
}

#[test]
fn the_dot_drawn_on_top_is_the_one_caught_when_two_overlap() {
    let mut reading = zones("act");
    let first = reading.positions[&(zone_id(1), agent_id(1))];
    reading.positions.insert((zone_id(1), agent_id(2)), first);
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, reading);
    let (from, to) = (centre(&harness, "wanderer-1, zone-1"), centre(&harness, "zone-4, 3 agents"));
    assert_eq!(from, centre(&harness, "wanderer-2, zone-1"));
    drag(&mut harness, from, to);
    assert_eq!(acts(&harness), [wanderer_2_to_zone_4()]);
}

#[test]
fn every_dot_is_a_target_of_24_points_at_least() {
    // WCAG 2.5.8 met by the dot itself, the list of the zone chosen besides
    let harness = harness(Lang::Fr);
    let dots: Vec<Element> = elements(&harness).into_iter().filter(|element| element.name.starts_with("wanderer-") && element.name.contains(", zone-")).collect();
    assert_eq!(dots.len(), 12, "{dots:?}");
    for dot in dots {
        assert!(dot.rect.width() >= 24.0 && dot.rect.height() >= 24.0, "{dot:?}");
    }
}

#[test]
fn a_dot_under_the_pointer_stays_still_until_the_pointer_leaves_it() {
    let mut harness = harness(Lang::Fr);
    let (before, other) = (centre(&harness, "wanderer-2, zone-1"), centre(&harness, "wanderer-1, zone-1"));
    harness.hover_at(before);
    harness.run_steps(2);
    let mut moved = zones("act");
    moved.positions.insert((zone_id(1), agent_id(2)), (0.9, 0.9));
    moved.positions.insert((zone_id(1), agent_id(1)), (0.1, 0.9));
    harness.state_mut().take_reading(moved);
    harness.run_steps(3);
    // The one under the pointer waits there, easy to catch; the others walk on
    assert_eq!(centre(&harness, "wanderer-2, zone-1"), before);
    assert_ne!(centre(&harness, "wanderer-1, zone-1"), other);

    // The pointer gone, it is drawn at its place again
    harness.hover_at(Pos2::new(1400.0, 860.0));
    harness.run_steps(3);
    assert_ne!(centre(&harness, "wanderer-2, zone-1"), before);
}

#[test]
fn a_drop_where_the_agent_cannot_go_says_why_and_sends_nothing() {
    let mut reading = zones("act");
    reading.reading.environments[2].types = Some(vec!["Thermometer".into()]);
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, reading);
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), centre(&harness, "zone-3, 3 agents"));
    drag(&mut harness, from, to);
    assert!(acts(&harness).is_empty());
    assert!(says(&harness, "« zone-3 » n'accepte pas le type « Wanderer »."));

    // Dropped back in its own zone: no move; its place waits for the next reading
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, zones("act"));
    let from = centre(&harness, "wanderer-2, zone-1");
    drag(&mut harness, from, from + vec2(60.0, 40.0));
    assert!(acts(&harness).is_empty());

    // Over a network that only reads: the reason of the console
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, zones("read"));
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), centre(&harness, "zone-4, 3 agents"));
    drag(&mut harness, from, to);
    assert!(acts(&harness).is_empty());
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."));
}

#[test]
fn from_the_keyboard_the_panel_asks_the_same_move() {
    let mut harness = harness(Lang::Fr);
    // Tab: the button that freezes the map, zone-1, wanderer-1, wanderer-2
    for _ in 0..4 {
        harness.key_press(Key::Tab);
        harness.run_steps(1);
    }
    assert!(harness.get_by_label("wanderer-2, zone-1").accesskit_node().is_focused());
    harness.key_press(Key::Enter);
    harness.run_steps(3);
    // The panel: the agent, where it can go
    harness.get_by_role_and_label(Role::Label, "wanderer-2");
    click(&mut harness, "Déplacer vers");
    harness.get_by_role_and_label(Role::Button, "zone-4").click();
    harness.run_steps(3);
    assert_eq!(harness.get_by_role_and_label(Role::ComboBox, "Déplacer vers").accesskit_node().value().as_deref(), Some("zone-4"));
    click(&mut harness, "Déplacer");
    assert_eq!(acts(&harness), [wanderer_2_to_zone_4()]);
}

#[test]
fn a_frozen_map_stays_still_while_the_readings_go_on() {
    let mut harness = harness(Lang::Fr);
    let before = centre(&harness, "wanderer-2, zone-1");
    click(&mut harness, "Figer l'affichage");
    assert_eq!(harness.get_by_role_and_label(Role::Button, "Figer l'affichage").accesskit_node().toggled(), Some(Toggled::True));
    assert!(says(&harness, "Affichage figé : le système continue."));
    let mut moved = zones("act");
    moved.positions.insert((zone_id(1), agent_id(2)), (0.9, 0.9));
    harness.state_mut().take_reading(moved.clone());
    harness.run_steps(3);
    assert_eq!(centre(&harness, "wanderer-2, zone-1"), before);

    // Free again, the next reading moves it
    click(&mut harness, "Figer l'affichage");
    harness.state_mut().take_reading(moved);
    harness.run_steps(3);
    assert_ne!(centre(&harness, "wanderer-2, zone-1"), before);
}

#[test]
fn a_wanderer_is_added_to_the_zone_chosen_with_the_next_free_name() {
    let mut harness = harness(Lang::Fr);
    click(&mut harness, "zone-2, 3 agents");
    // The agents of the zone in buttons, then the name proposed
    for name in ["wanderer-4", "wanderer-5", "wanderer-6"] {
        harness.get_by_role_and_label(Role::Button, name);
    }
    assert_eq!(harness.get_by_role_and_label(Role::TextInput, "Nom de l'errant").accesskit_node().value().as_deref(), Some("wanderer-13"));
    click(&mut harness, "Ajouter un errant");
    let names = Names { environment: "zone-2".into(), agent: "wanderer-13".into(), agent_type: "Wanderer".into(), ..Names::default() };
    let added = Act { environment: zone_id(2), action: Action::Add { agent_type: "Wanderer".into(), name: "wanderer-13".into(), saved_state: None }, names };
    assert_eq!(acts(&harness), [added]);
}

#[test]
fn an_agent_is_removed_once_confirmed_and_over_a_network_that_reads_the_buttons_say_why_not() {
    let mut harness = harness(Lang::Fr);
    click(&mut harness, "wanderer-2, zone-1");
    click(&mut harness, "Retirer…");
    assert!(says(&harness, "wanderer-2 s'arrête et quitte « zone-1 » à la frontière de tour. Cela ne se défait pas."));
    assert!(acts(&harness).is_empty());
    click(&mut harness, "Retirer");
    let names = Names { environment: "zone-1".into(), agent: "wanderer-2".into(), ..Names::default() };
    assert_eq!(acts(&harness), [Act { environment: zone_id(1), action: Action::Remove { agent: agent_id(2) }, names }]);

    let mut harness = harness_of(Lang::Fr, COMFORTABLE, zones("read"));
    click(&mut harness, "wanderer-2, zone-1");
    for button in ["Déplacer", "Retirer…", "Ajouter un errant"] {
        assert!(harness.get_by_role_and_label(Role::Button, button).accesskit_node().is_disabled(), "{button}");
    }
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."));
}

#[test]
fn a_zone_is_created_with_the_next_free_name_by_the_first_zone_that_acts_and_over_a_network_that_reads_the_button_says_why_not() {
    let mut harness = harness(Lang::Fr);
    assert_eq!(harness.get_by_role_and_label(Role::TextInput, "Nom de la zone").accesskit_node().value().as_deref(), Some("zone-5"));
    click(&mut harness, "Ajouter une zone");
    let names = Names { environment: "zone-1".into(), destination: "zone-5".into(), ..Names::default() };
    let created = Act { environment: zone_id(1), action: Action::Create { name: "zone-5".into() }, names };
    assert_eq!(acts(&harness), std::slice::from_ref(&created));
    harness.state_mut().take_outcome(Outcome { act: created, result: Ok(json!({"cam-admin": 1, "op": "create", "name": "zone-5"})) });
    harness.run_steps(2);
    assert!(says(&harness, "Créé : « zone-5 »."));

    let harness = harness_of(Lang::Fr, COMFORTABLE, zones("read"));
    assert!(harness.get_by_role_and_label(Role::Button, "Ajouter une zone").accesskit_node().is_disabled());
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."));
}

#[test]
fn a_zone_is_stopped_once_confirmed_with_its_agents_and_over_a_network_that_reads_the_button_says_why_not() {
    let mut harness = harness(Lang::Fr);
    click(&mut harness, "zone-3, 3 agents");
    click(&mut harness, "Arrêter la zone…");
    assert!(says(&harness, "Arrêter « zone-3 » ?"));
    assert!(says(&harness, "« zone-3 » s'arrête avec ses agents (3). Cela ne se défait pas."));
    assert!(harness.get_by_role_and_label(Role::Button, "Annuler").accesskit_node().is_focused());
    assert!(acts(&harness).is_empty());
    click(&mut harness, "Arrêter");
    let names = Names { environment: "zone-3".into(), ..Names::default() };
    assert_eq!(acts(&harness), [Act { environment: zone_id(3), action: Action::Stop, names }]);

    let mut harness = harness_of(Lang::Fr, COMFORTABLE, zones("read"));
    click(&mut harness, "zone-3, 3 agents");
    assert!(harness.get_by_role_and_label(Role::Button, "Arrêter la zone…").accesskit_node().is_disabled());
}

#[test]
fn an_agent_on_its_way_is_drawn_and_says_why_it_cannot_move_again() {
    let mut reading = zones("act");
    wanderer(&mut reading, 2).state = cam_console::model::AgentState::Transit;
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, reading);
    // Its state is said with its name: the ring that draws it is not read
    click(&mut harness, "wanderer-2, zone-1, en transit");
    assert!(harness.get_by_role_and_label(Role::Button, "Déplacer").accesskit_node().is_disabled());
    assert!(says(&harness, "wanderer-2 est déjà en route."));
}

/// The colours the map draws, each on what is beside it, with the contrast it needs (WCAG 1.4.3 for words, 1.4.11 for
/// marks); the others are those of the console, tested with it.
const MAP_PAIRS: &[(&str, &str, f64, &str)] = &[
    ("accent", "surface", 3.0, "1.4.11, a disk on its zone"),
    ("st-transit", "surface", 3.0, "1.4.11, a disk on its way"),
    ("st-dead", "surface", 3.0, "1.4.11, a disk of a dead agent"),
    ("select", "surface", 3.0, "1.4.11, the ring of the agent chosen"),
    ("border-strong", "surface", 3.0, "1.4.11, the edge of a zone, the place of the disk dragged"),
    ("border-strong", "bg", 3.0, "1.4.11, the edge of a zone on the page"),
    ("accent", "bg", 3.0, "1.4.11, the edge of a zone that takes the agent dragged"),
    ("accent", "surface", 4.5, "1.4.3, the words that say where to drop"),
    ("text", "surface-2", 4.5, "1.4.3, the name of an agent on its tag"),
    ("text-muted", "surface", 4.5, "1.4.3, the agents of a zone counted"),
];

#[test]
fn the_marks_of_the_map_meet_their_contrast_in_both_themes() {
    use cam_console::theme::{Palette, Theme};
    let mut failures = Vec::new();
    for theme in [Theme::Light, Theme::Dark] {
        let palette = Palette::of(theme).unwrap();
        for (foreground, background, needed, criterion) in MAP_PAIRS {
            let ratio = palette.get(foreground).unwrap().contrast(palette.get(background).unwrap());
            if ratio < *needed {
                failures.push(format!("{theme:?}: {foreground} on {background} {ratio:.2} < {needed} ({criterion})"));
            }
        }
    }
    assert!(failures.is_empty(), "{failures:#?}");
}

#[test]
fn a_wanderer_dropped_is_drawn_where_it_was_dropped_and_sent_its_place_once_in_its_zone() {
    let mut harness = harness(Lang::Fr);
    let from = centre(&harness, "wanderer-2, zone-1");
    let to = point_in(&harness, "zone-4, 3 agents", (0.8, 0.25));
    drag(&mut harness, from, to);
    pointer_away(&mut harness);
    // At once where it was dropped, before any reading
    assert!(centre(&harness, "wanderer-2, zone-4").distance(to) < 0.5, "{:?}", elements(&harness));
    assert!(!says(&harness, "wanderer-2, zone-1"));
    assert_eq!(acts(&harness), [wanderer_2_to_zone_4()]);
    harness.state_mut().take_outcome(on_its_way());

    // Come to zone-4 at the place it had: its place, to zone-4; drawn where it was dropped still
    let mut came = zones("act");
    moved(&mut came, 2, 4, (0.5, 0.5));
    harness.state_mut().take_reading(came);
    harness.run_steps(2);
    let sent = places(&harness);
    assert_eq!(sent.len(), 1, "{sent:?}");
    let (environment, agent, (x, y)) = sent[0].clone();
    assert!(environment == zone_id(4) && agent == agent_id(2) && (x - 0.8).abs() < 0.001 && (y - 0.25).abs() < 0.001, "{sent:?}");
    assert!(centre(&harness, "wanderer-2, zone-4").distance(to) < 0.5);

    // The message sent says nothing: the banner says the move still
    let place = acts(&harness).pop().unwrap();
    harness.state_mut().take_outcome(Outcome { act: place, result: Ok(serde_json::Value::Null) });
    harness.run_steps(2);
    assert!(says(&harness, "En route : wanderer-2 de « zone-1 » vers « zone-4 »."), "{:?}", elements(&harness));

    // Shown there: drawn where the readings show it from then on
    let mut there = zones("act");
    moved(&mut there, 2, 4, (x, y));
    harness.state_mut().take_reading(there);
    harness.run_steps(2);
    let mut walked = zones("act");
    moved(&mut walked, 2, 4, (0.6, 0.6));
    harness.state_mut().take_reading(walked);
    harness.run_steps(2);
    assert!(centre(&harness, "wanderer-2, zone-4").distance(to) > 20.0);
    assert_eq!(places(&harness).len(), 1);
}

#[test]
fn a_wanderer_dropped_on_a_frozen_map_is_sent_its_place_still() {
    let mut harness = harness(Lang::Fr);
    click(&mut harness, "Figer l'affichage");
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), point_in(&harness, "zone-4, 3 agents", (0.8, 0.25)));
    drag(&mut harness, from, to);
    let mut came = zones("act");
    moved(&mut came, 2, 4, (0.5, 0.5));
    harness.state_mut().take_reading(came);
    harness.run_steps(2);
    assert_eq!(places(&harness).len(), 1, "{:?}", acts(&harness));
}

#[test]
fn a_wanderer_dropped_in_its_own_zone_is_drawn_where_it_was_dropped_and_sent_its_place() {
    let mut harness = harness(Lang::Fr);
    let from = centre(&harness, "wanderer-2, zone-1");
    let to = point_in(&harness, "zone-1, 3 agents", (0.8, 0.25));
    drag(&mut harness, from, to);
    pointer_away(&mut harness);
    // At once where it was dropped, before any reading; no move asked
    assert!(centre(&harness, "wanderer-2, zone-1").distance(to) < 0.5, "{:?}", elements(&harness));
    assert!(acts(&harness).is_empty());

    // The next reading: its place, to zone-1, once; drawn where it was dropped still
    harness.state_mut().take_reading(zones("act"));
    harness.run_steps(2);
    harness.state_mut().take_reading(zones("act"));
    harness.run_steps(2);
    let sent = places(&harness);
    assert_eq!((sent.len(), acts(&harness).len()), (1, 1), "{:?}", acts(&harness));
    let (environment, agent, (x, y)) = sent[0].clone();
    assert!(environment == zone_id(1) && agent == agent_id(2) && (x - 0.8).abs() < 0.001 && (y - 0.25).abs() < 0.001, "{sent:?}");
    assert!(centre(&harness, "wanderer-2, zone-1").distance(to) < 0.5);
}

#[test]
fn a_wanderer_moved_from_the_keyboard_keeps_its_place_and_is_sent_none() {
    let mut harness = harness(Lang::Fr);
    for _ in 0..4 {
        harness.key_press(Key::Tab);
        harness.run_steps(1);
    }
    harness.key_press(Key::Enter);
    harness.run_steps(3);
    click(&mut harness, "Déplacer vers");
    harness.get_by_role_and_label(Role::Button, "zone-4").click();
    harness.run_steps(3);
    click(&mut harness, "Déplacer");
    harness.state_mut().take_outcome(on_its_way());
    let middle = point_in(&harness, "zone-4, 3 agents", (0.5, 0.5));
    let mut came = zones("act");
    moved(&mut came, 2, 4, (0.5, 0.5));
    harness.state_mut().take_reading(came);
    harness.run_steps(2);
    assert_eq!(acts(&harness), [wanderer_2_to_zone_4()]);
    pointer_away(&mut harness);
    let drawn = centre(&harness, "wanderer-2, zone-4");
    assert!(drawn.distance(middle) < 0.5, "{drawn:?} {middle:?} {:?}", elements(&harness));
}

#[test]
fn an_agent_of_another_type_is_dropped_without_a_place() {
    let mut reading = zones("act");
    wanderer(&mut reading, 2).type_name = Some("Thermometer".into());
    reading.reading.environments[3].types = Some(vec!["Wanderer".into(), "Thermometer".into()]);
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, reading.clone());
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), point_in(&harness, "zone-4, 3 agents", (0.8, 0.25)));
    drag(&mut harness, from, to);
    pointer_away(&mut harness);
    // Where the readings show it, and no place when it comes
    assert!(says(&harness, "wanderer-2, zone-1") && !says(&harness, "wanderer-2, zone-4"));
    moved(&mut reading, 2, 4, (0.5, 0.5));
    harness.state_mut().take_reading(reading);
    harness.run_steps(2);
    assert_eq!(acts(&harness).len(), 1);
    assert!(places(&harness).is_empty());
}

#[test]
fn a_move_refused_draws_the_wanderer_dropped_where_it_is_again() {
    let mut harness = harness(Lang::Fr);
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), point_in(&harness, "zone-4, 3 agents", (0.8, 0.25)));
    drag(&mut harness, from, to);
    pointer_away(&mut harness);
    assert!(says(&harness, "wanderer-2, zone-4"));
    let refused = Outcome { act: wanderer_2_to_zone_4(), result: Ok(json!({"cam-admin": 1, "op": "move", "error": "in transit"})) };
    harness.state_mut().take_outcome(refused);
    harness.run_steps(2);
    assert!(says(&harness, "wanderer-2, zone-1") && !says(&harness, "wanderer-2, zone-4"), "{:?}", elements(&harness));
}

#[test]
fn before_the_first_action_the_banner_says_there_is_none_yet() {
    for (lang, none) in [(Lang::Fr, "Aucune action pour l'instant."), (Lang::En, "No action yet.")] {
        let mut harness = harness(lang);
        assert!(says(&harness, none), "{lang:?}: {:?}", elements(&harness));
        harness.state_mut().take_outcome(on_its_way());
        harness.run_steps(3);
        assert!(!says(&harness, none), "{lang:?}");
    }
}

#[test]
fn the_map_does_not_move_when_the_banner_comes() {
    let mut harness = harness(Lang::Fr);
    let before = elements(&harness).into_iter().find(|element| element.name == "zone-1, 3 agents").unwrap().rect;
    harness.state_mut().take_outcome(on_its_way());
    harness.run_steps(3);
    assert!(says(&harness, "En route : wanderer-2 de « zone-1 » vers « zone-4 »."));
    let after = elements(&harness).into_iter().find(|element| element.name == "zone-1, 3 agents").unwrap().rect;
    assert_eq!(before, after);
}

#[test]
fn the_window_is_drawn_again_when_a_reading_comes_without_any_input() {
    let base = TemporaryFolder::new(cam_protocol::machine_bus::short_temp_dir().join(format!("cam-wanderers-woken-{}", std::process::id())));
    let config = ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: std::time::Duration::from_millis(200), ..ReaderConfig::default() };
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "nobody".into() };
    let mut harness = Harness::builder().with_size(COMFORTABLE).build_eframe(move |cc| WanderersApp::with_reader(cc, settings, config));
    // Drawn until nothing more is asked of it
    let quiet = (0..50).any(|_| {
        harness.step();
        !harness.ctx.has_requested_repaint()
    });
    assert!(quiet, "the window never stops asking to be drawn");
    // No input: only a reading handed over asks for it
    let until = std::time::Instant::now() + std::time::Duration::from_secs(2);
    while !harness.ctx.has_requested_repaint() && std::time::Instant::now() < until {
        std::thread::sleep(std::time::Duration::from_millis(10));
    }
    assert!(harness.ctx.has_requested_repaint());
    drop(harness);
}

/// The holds sent to the wanderers: the zone, the wanderer, the place where it stands.
fn holds(harness: &Harness<'_, WanderersApp>) -> Vec<(String, String, (f64, f64))> {
    acts(harness)
        .into_iter()
        .filter_map(|act| match act.action {
            Action::Send { agent, content: MessageContent::Json(content) } => Some((act.environment, agent, (content["hold"]["x"].as_f64()?, content["hold"]["y"].as_f64()?))),
            _ => None,
        })
        .collect()
}

/// A reading where wanderer-2 walked on, far from where the fixture puts it.
fn wanderer_2_walked() -> WanderersReading {
    let mut walked = zones("act");
    walked.positions.insert((zone_id(1), agent_id(2)), (0.9, 0.9));
    walked
}

#[test]
fn a_wanderer_under_the_pointer_is_held_at_each_reading_where_it_is_drawn() {
    let mut harness = harness(Lang::Fr);
    harness.hover_at(centre(&harness, "wanderer-2, zone-1"));
    harness.run_steps(2);
    // Two readings where it walked on: held each time where the pointer found it, its place in the fixture
    for _ in 0..2 {
        harness.state_mut().take_reading(wanderer_2_walked());
        harness.run_steps(2);
    }
    assert_eq!(holds(&harness), vec![(zone_id(1), agent_id(2), (0.5, 0.5)); 2]);
    // The pointer gone: none more
    pointer_away(&mut harness);
    harness.state_mut().take_reading(wanderer_2_walked());
    harness.run_steps(2);
    assert_eq!(holds(&harness).len(), 2);
}

#[test]
fn a_wanderer_is_held_where_the_pointer_found_it_though_a_reading_moved_it_before_the_frame() {
    let mut harness = harness(Lang::Fr);
    harness.hover_at(centre(&harness, "wanderer-2, zone-1"));
    // A reading that moves it two dot widths away comes before the frame that finds the pointer on it
    let mut jumped = zones("act");
    jumped.positions.insert((zone_id(1), agent_id(2)), (0.56, 0.5));
    harness.state_mut().take_reading(jumped.clone());
    harness.run_steps(2);
    for _ in 0..2 {
        harness.state_mut().take_reading(jumped.clone());
        harness.run_steps(2);
    }
    assert_eq!(holds(&harness), vec![(zone_id(1), agent_id(2), (0.5, 0.5)); 2]);
}

#[test]
fn a_wanderer_walking_under_the_pointer_does_not_take_the_hand_from_the_one_held() {
    let mut harness = harness(Lang::Fr);
    harness.hover_at(centre(&harness, "wanderer-2, zone-1"));
    harness.run_steps(2);
    // Wanderer-3, drawn after wanderer-2, walks to where wanderer-2 is held, under the pointer: wanderer-2 stays held
    let mut passing = wanderer_2_walked();
    passing.positions.insert((zone_id(1), agent_id(3)), (0.5, 0.5));
    for _ in 0..3 {
        harness.state_mut().take_reading(passing.clone());
        harness.run_steps(2);
    }
    assert_eq!(holds(&harness), vec![(zone_id(1), agent_id(2), (0.5, 0.5)); 3]);
}

#[test]
fn a_wanderer_on_its_way_an_agent_of_another_type_and_a_frozen_map_are_held_by_none() {
    let mut harness = harness(Lang::Fr);
    let at = centre(&harness, "wanderer-2, zone-1");
    harness.hover_at(at);
    harness.run_steps(2);
    let mut on_its_way = wanderer_2_walked();
    wanderer(&mut on_its_way, 2).state = cam_console::model::AgentState::Transit;
    harness.state_mut().take_reading(on_its_way);
    harness.run_steps(2);
    let mut thermometer = wanderer_2_walked();
    wanderer(&mut thermometer, 2).type_name = Some("Thermometer".into());
    harness.state_mut().take_reading(thermometer);
    harness.run_steps(2);
    assert!(holds(&harness).is_empty(), "{:?}", acts(&harness));
    // The map frozen: the place drawn is an old one, the wanderer would jump there
    click(&mut harness, "Figer l'affichage");
    harness.hover_at(centre(&harness, "wanderer-2, zone-1"));
    harness.run_steps(2);
    harness.state_mut().take_reading(wanderer_2_walked());
    harness.run_steps(2);
    assert!(holds(&harness).is_empty(), "{:?}", acts(&harness));
}

#[test]
fn a_wanderer_dragged_is_held_where_it_was_caught_then_where_it_was_dropped() {
    let mut harness = harness(Lang::Fr);
    let from = centre(&harness, "wanderer-2, zone-1");
    let to = point_in(&harness, "zone-4, 3 agents", (0.8, 0.25));
    harness.hover_at(from);
    harness.run_steps(1);
    harness.drag_at(from);
    harness.run_steps(1);
    harness.hover_at(from + (to - from) / 2.0);
    harness.run_steps(1);
    // Carried halfway: held in zone-1 where it was caught
    harness.state_mut().take_reading(wanderer_2_walked());
    harness.run_steps(1);
    assert_eq!(holds(&harness), [(zone_id(1), agent_id(2), (0.5, 0.5))]);
    harness.hover_at(to);
    harness.run_steps(1);
    harness.drop_at(to);
    // The harness takes the pointer away on a drop; a real one stays on the dot it let go
    harness.hover_at(to);
    harness.run_steps(2);
    harness.state_mut().take_outcome(on_its_way());
    // Come to zone-4, the pointer on it still: its place, then held there, exactly
    let mut came = zones("act");
    moved(&mut came, 2, 4, (0.5, 0.5));
    harness.state_mut().take_reading(came.clone());
    harness.run_steps(2);
    harness.state_mut().take_reading(came);
    harness.run_steps(2);
    let (dropped, held) = (places(&harness), holds(&harness));
    assert_eq!(dropped.len(), 1, "{:?}", acts(&harness));
    let (environment, agent, place) = dropped[0].clone();
    assert!(environment == zone_id(4) && agent == agent_id(2), "{dropped:?}");
    assert!(held.len() >= 2 && held[1..].iter().all(|hold| hold == &(zone_id(4), agent_id(2), place)), "{held:?}");
}

/// The box that lifts the walls: whether it is ticked, as a screen reader hears it.
fn walls_box(harness: &Harness<'_, WanderersApp>) -> (Option<Toggled>, bool) {
    let node = harness.get_by_label("Lever les murs");
    let node = node.accesskit_node();
    (node.toggled(), node.is_disabled())
}

#[test]
fn the_box_says_what_the_wanderers_say_of_their_walls() {
    let mut harness = harness(Lang::Fr);
    assert_eq!(walls_box(&harness), (Some(Toggled::False), false));
    // What it does: its description, under the pointer and for a screen reader
    let description = harness.get_by_label("Lever les murs").accesskit_node().description();
    assert_eq!(description.as_deref(), Some("Murs levés : un errant qui touche un bord intérieur passe dans la zone voisine."));
    let mut all = zones("act");
    all.walls.values_mut().for_each(|open| *open = true);
    harness.state_mut().take_reading(all);
    harness.run_steps(2);
    assert_eq!(walls_box(&harness), (Some(Toggled::True), false));
    let mut some = zones("act");
    for wanderer in 1..=7 {
        some.walls.insert((zone_id((wanderer - 1) / 3 + 1), agent_id(wanderer)), true);
    }
    harness.state_mut().take_reading(some);
    harness.run_steps(2);
    assert_eq!(walls_box(&harness), (Some(Toggled::Mixed), false));
    assert!(says(&harness, "Levés pour 7 errants sur 12."), "{:?}", elements(&harness));
    let mut none = zones("act");
    none.walls.clear();
    harness.state_mut().take_reading(none);
    harness.run_steps(2);
    assert!(walls_box(&harness).1);
    assert!(says(&harness, "Aucun agent ne dit ses murs (l'observable walls de l'exemple Wanderers)."), "{:?}", elements(&harness));
}

/// The walls asked of the wanderers: the zone, the wanderer, open or not.
fn walls_asked(harness: &Harness<'_, WanderersApp>) -> Vec<(String, String, bool)> {
    acts(harness)
        .into_iter()
        .filter_map(|act| match act.action {
            Action::Send { agent, content: MessageContent::Json(content) } => Some((act.environment, agent, content["walls"].as_str()? == "open")),
            _ => None,
        })
        .collect()
}

#[test]
fn over_a_network_that_only_reads_the_box_of_the_walls_is_grey_and_says_why() {
    let harness = harness_of(Lang::Fr, COMFORTABLE, zones("read"));
    assert!(harness.get_by_role_and_label(Role::CheckBox, "Lever les murs").accesskit_node().is_disabled());
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."));
}

#[test]
fn the_box_opens_the_walls_of_every_wanderer_alive() {
    let mut reading = zones("act");
    wanderer(&mut reading, 5).state = cam_console::model::AgentState::Transit;
    let mut harness = harness_of(Lang::Fr, COMFORTABLE, reading.clone());
    click(&mut harness, "Lever les murs");
    let asked = walls_asked(&harness);
    assert_eq!(asked.len(), 11, "{asked:?}");
    assert!(asked.iter().all(|(_, agent, open)| *open && agent != &agent_id(5)), "{asked:?}");
    assert!(asked.contains(&(zone_id(4), agent_id(12), true)));
    // Ticked at once, and while the readings do not say it yet
    assert_eq!(walls_box(&harness).0, Some(Toggled::True));
    harness.state_mut().take_reading(reading.clone());
    harness.run_steps(2);
    assert_eq!(walls_box(&harness).0, Some(Toggled::True));
    // A reading that says it, then one that says otherwise: the box says what they say
    let mut open = reading.clone();
    open.walls.values_mut().for_each(|open| *open = true);
    harness.state_mut().take_reading(open.clone());
    harness.run_steps(2);
    harness.state_mut().take_reading(reading.clone());
    harness.run_steps(2);
    assert_eq!(walls_box(&harness).0, Some(Toggled::False));

    // Asked again, never said: held thirty readings, then the box says what they say
    harness.state_mut().take_reading(open);
    harness.run_steps(2);
    click(&mut harness, "Lever les murs");
    assert!(walls_asked(&harness)[11..].iter().all(|(_, _, open)| !*open), "{:?}", walls_asked(&harness));
    let mut still_open = reading;
    still_open.walls.values_mut().for_each(|open| *open = true);
    for _ in 0..29 {
        harness.state_mut().take_reading(still_open.clone());
    }
    harness.run_steps(2);
    assert_eq!(walls_box(&harness).0, Some(Toggled::False));
    harness.state_mut().take_reading(still_open);
    harness.run_steps(2);
    assert_eq!(walls_box(&harness).0, Some(Toggled::True));
}

/// The corners of the box drawn in the check box named so: the radius of each square shape within its bounds.
fn box_corners(harness: &Harness<'_, WanderersApp>, label: &str) -> Vec<u8> {
    let scale = harness.ctx.pixels_per_point();
    let bounds = harness.get_by_label(label).accesskit_node().bounding_box().unwrap();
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
fn the_box_of_the_walls_is_drawn_square_not_round_as_a_radio_button() {
    let harness = harness(Lang::Fr);
    let corners = box_corners(&harness, "Lever les murs");
    assert!(!corners.is_empty() && corners.iter().all(|corner| *corner <= 3), "{corners:?}");
}

/// A folder of its own for the files of a test.
fn folder(name: &str) -> TemporaryFolder {
    let folder = TemporaryFolder::new(std::env::temp_dir().join(format!("cam-wanderers-window-{name}-{}", std::process::id())));
    std::fs::create_dir_all(&folder).unwrap();
    folder
}

/// The file of the scenario written in its field, over what it held.
fn file_named(harness: &mut Harness<'_, WanderersApp>, label: &str, path: &Path) {
    harness.get_by_role_and_label(Role::TextInput, label).focus();
    harness.run_steps(1);
    harness.key_press_modifiers(Modifiers::COMMAND, Key::A);
    harness.get_by_role_and_label(Role::TextInput, label).type_text(&path.display().to_string());
    harness.run_steps(2);
}

/// The answer of an action made.
fn made(act: &Act) -> Outcome {
    let op = match act.action {
        Action::Pause => "pause",
        Action::Resume => "resume",
        Action::Remove { .. } => "remove",
        Action::Add { .. } => "add",
        _ => "other",
    };
    Outcome { act: act.clone(), result: Ok(json!({"cam-admin": 1, "op": op, "id": "Added0000000001", "name": act.names.agent, "type": "Wanderer", "state": "alive"})) }
}

/// The outcomes of the actions sent from the one of this rank on, each made.
fn all_made(harness: &mut Harness<'_, WanderersApp>, from: usize) {
    for act in acts(harness)[from..].to_vec() {
        harness.state_mut().take_outcome(made(&act));
    }
    harness.run_steps(2);
}

/// The ids and the actions of the actions sent from the one of this rank on.
fn aimed(harness: &Harness<'_, WanderersApp>, from: usize) -> Vec<(String, Action)> {
    acts(harness)[from..].iter().map(|act| (act.environment.clone(), act.action.clone())).collect()
}

fn every_zone(action: &Action) -> Vec<(String, Action)> {
    (1..=4).map(|zone| (zone_id(zone), action.clone())).collect()
}

#[test]
fn saving_pauses_the_zones_reads_the_states_writes_the_file_then_lets_them_run_again() {
    let folder = folder("save");
    let path = folder.join("saved.json");
    let mut harness = harness(Lang::Fr);
    file_named(&mut harness, "Fichier du scénario", &path);
    click(&mut harness, "Enregistrer");
    // What runs is decided on the first reading after the click
    assert!(acts(&harness).is_empty());
    harness.state_mut().take_reading(zones("act"));
    harness.run_steps(1);
    assert_eq!(aimed(&harness, 0), every_zone(&Action::Pause));
    // While it saves, no other action, and each of its outcomes is silent
    assert!(harness.get_by_role_and_label(Role::Button, "Enregistrer").accesskit_node().is_disabled());
    assert!(harness.get_by_role_and_label(Role::Button, "Charger…").accesskit_node().is_disabled());
    assert!(says(&harness, "Enregistrement en cours…"));
    all_made(&mut harness, 0);
    assert!(says(&harness, "Aucune action pour l'instant."));
    assert!(!harness.state().states_asked());
    for _ in 0..2 {
        harness.state_mut().take_reading(zones("act"));
    }
    assert!(harness.state().states_asked());
    assert!(!path.exists());
    let reading = zones("act");
    harness.state_mut().take_reading(WanderersReading { saved_states: Some(states(&reading)), ..reading });
    harness.run_steps(2);
    assert_eq!(Scenario::read(&path).unwrap().agents(), 12);
    assert_eq!(aimed(&harness, 4), every_zone(&Action::Resume));
    all_made(&mut harness, 4);
    assert!(says(&harness, &format!("Scénario enregistré : 12 agents dans 4 zones, {}.", path.display())));
    assert!(!harness.get_by_role_and_label(Role::Button, "Enregistrer").accesskit_node().is_disabled());
}

#[test]
fn where_the_network_only_reads_saving_reads_without_a_pause_and_loading_says_why_not() {
    let folder = folder("read");
    let path = folder.join("read.json");
    let mut harness = harness_of(Lang::En, COMFORTABLE, zones("read"));
    file_named(&mut harness, "Scenario file", &path);
    assert!(harness.get_by_role_and_label(Role::Button, "Load…").accesskit_node().is_disabled());
    assert!(says(&harness, "Read only: this network does not open the actions (docs/ADMIN.md)."));
    click(&mut harness, "Save");
    assert!(!harness.state().states_asked());
    harness.state_mut().take_reading(zones("read"));
    assert!(acts(&harness).is_empty());
    assert!(harness.state().states_asked());
    let reading = zones("read");
    harness.state_mut().take_reading(WanderersReading { saved_states: Some(states(&reading)), ..reading });
    harness.run_steps(2);
    assert!(acts(&harness).is_empty());
    assert!(says(&harness, &format!("Scenario saved: 12 agents in 4 zones, {}. Read without a pause: an agent going from one zone to another may be missing.", path.display())));
}

#[test]
fn loading_asks_to_confirm_with_the_focus_on_cancel_then_replaces_the_agents_of_the_zones_of_the_file() {
    let folder = folder("load");
    let path = folder.join("load.json");
    let state = json!({"x": 0.1, "y": 0.2, "heading": 1.0, "walls": "open"});
    let wanderer = |name: &str, state: Option<serde_json::Value>| SavedAgent { name: name.into(), agent_type: "Wanderer".into(), saved_state: state };
    Scenario { environments: vec![SavedEnvironment { name: "zone-1".into(), agents: vec![wanderer("a", Some(state.clone())), wanderer("b", None)] }, SavedEnvironment { name: "zone-9".into(), agents: vec![wanderer("c", None)] }] }
        .write(&path)
        .unwrap();
    let mut harness = harness(Lang::Fr);
    file_named(&mut harness, "Fichier du scénario", &path);
    click(&mut harness, "Charger…");
    assert!(says(&harness, "Remplacer les agents de 1 zone ?"));
    assert!(says(&harness, "Les agents de cette zone sont retirés (3), ceux du fichier ajoutés (2). Cela ne se défait pas."));
    assert!(says(&harness, "« zone-9 » n'existe pas ici : elle est créée d'abord, avec 1 agent."));
    assert!(harness.get_by_role_and_label(Role::Button, "Annuler").accesskit_node().is_focused());
    click(&mut harness, "Annuler");
    assert!(!says(&harness, "Remplacer les agents de 1 zone ?"));
    assert!(acts(&harness).is_empty());

    click(&mut harness, "Charger…");
    click(&mut harness, "Remplacer");
    harness.state_mut().take_reading(zones("act"));
    harness.run_steps(1);
    // zone-9 created first, then paused with the others once a reading lists it
    assert_eq!(aimed(&harness, 0), [(zone_id(1), Action::Create { name: "zone-9".into() })]);
    all_made(&mut harness, 0);
    let five = || with_zone(zones("act"), 9);
    let every = |action: Action| [every_zone(&action), vec![(zone_id(9), action.clone())]].concat();
    harness.state_mut().take_reading(five());
    harness.run_steps(1);
    assert_eq!(aimed(&harness, 1), every(Action::Pause));
    all_made(&mut harness, 1);
    for _ in 0..2 {
        harness.state_mut().take_reading(five());
    }
    harness.run_steps(2);
    let add = |zone: usize, name: &str, saved_state: Option<serde_json::Value>| (zone_id(zone), Action::Add { agent_type: "Wanderer".into(), name: name.into(), saved_state });
    let removed: Vec<(String, Action)> = (1..=3).map(|wanderer| (zone_id(1), Action::Remove { agent: agent_id(wanderer) })).collect();
    assert_eq!(aimed(&harness, 6), [removed, vec![add(1, "a", Some(state)), add(1, "b", None), add(9, "c", None)]].concat());
    all_made(&mut harness, 6);
    assert_eq!(aimed(&harness, 12), every(Action::Resume));
    all_made(&mut harness, 12);
    assert!(says(&harness, "Scénario chargé : 3 agents dans 2 zones. Zone créée : « zone-9 »."));
}

#[test]
fn a_scenario_that_cannot_be_read_is_said_and_nothing_is_sent() {
    let folder = folder("unread");
    let missing = folder.join("none.json");
    let mut harness = harness(Lang::Fr);
    file_named(&mut harness, "Fichier du scénario", &missing);
    click(&mut harness, "Charger…");
    assert!(says(&harness, &format!("Le fichier {} ne se lit pas : il n'existe pas.", missing.display())));
    assert!(!says(&harness, "Remplacer les agents"));
    assert!(acts(&harness).is_empty());
    // No zone of the file here: said, nothing paused
    let elsewhere = folder.join("elsewhere.json");
    Scenario { environments: vec![SavedEnvironment { name: "zone-9".into(), agents: Vec::new() }] }.write(&elsewhere).unwrap();
    file_named(&mut harness, "Fichier du scénario", &elsewhere);
    click(&mut harness, "Charger…");
    assert!(says(&harness, "Aucune zone de ce scénario n'existe ici : « zone-9 »."));
    assert!(acts(&harness).is_empty());
}
