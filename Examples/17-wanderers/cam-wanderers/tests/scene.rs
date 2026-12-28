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

//! The map without its window: the zones in a grid, the agents at their place, those without one, what a drop
//! does or why it cannot, the name proposed for a wanderer added, the positions read from an answer `agents`, the landing
//! of a wanderer dropped, where the name of an agent is written, and the window woken by each reading.

#[path = "fixtures/zones.rs"]
mod fixture;

use cam_console::model::{AgentState, Dashboard, Lang};
use cam_console::reader::{Act, Action, Names, Survey};
use cam_protocol::request::MessageContent;
use cam_wanderers::scene::{self, Carried, DOT_RADIUS, Dropped, HEADER, Landed, Scene, WanderersReading, WanderersSurvey};
use eframe::egui::{Rect, pos2, vec2};
use fixture::{agent_id, moved, wanderer, with_zone, zone_id, zones};
use serde_json::json;

/// The map of the tests: 1000 by 800 points.
const AREA: Rect = Rect { min: pos2(20.0, 60.0), max: pos2(1020.0, 860.0) };

fn scene_of(reading: &WanderersReading, lang: Lang) -> Scene {
    let mut dashboard = Dashboard::default();
    dashboard.update(reading.reading.clone());
    Scene::of(&dashboard, &reading.positions, AREA, lang)
}

fn carried(wanderer: usize) -> Carried {
    Carried { environment: zone_id((wanderer - 1) / 3 + 1), agent: agent_id(wanderer), name: format!("wanderer-{wanderer}") }
}

#[test]
fn the_zones_make_a_grid_in_the_order_of_their_names() {
    // As square as can be, more columns than rows
    for (count, grid) in [(0, (0, 0)), (1, (1, 1)), (2, (2, 1)), (3, (2, 2)), (4, (2, 2)), (5, (3, 2)), (9, (3, 3)), (10, (4, 3))] {
        assert_eq!(scene::grid(count), grid, "{count} zones");
    }

    // Read in any order, drawn in the order of their names: zone-1 and zone-2 above, zone-3 and zone-4 below
    let mut reading = zones("act");
    reading.reading.environments.reverse();
    let scene = scene_of(&reading, Lang::Fr);
    let names: Vec<&str> = scene.zones.iter().map(|zone| zone.card.name.as_str()).collect();
    assert_eq!(names, ["zone-1", "zone-2", "zone-3", "zone-4"]);
    let [one, two, three, four] = [0, 1, 2, 3].map(|index| scene.zones[index].rect);
    assert!(one.right() < two.left() && three.right() < four.left(), "{one:?} {two:?} {three:?} {four:?}");
    assert!(one.bottom() < three.top() && two.bottom() < four.top());
    assert_eq!((one.min, four.max), (AREA.min, AREA.max));
    assert_eq!(one.size(), four.size());
    assert_eq!(scene.zones[0].dots.iter().map(|dot| dot.name.as_str()).collect::<Vec<_>>(), ["wanderer-1", "wanderer-2", "wanderer-3"]);
}

#[test]
fn an_agent_is_drawn_at_its_x_and_y_in_the_field_of_its_zone() {
    let mut reading = zones("act");
    // Outside of 0 to 1: drawn on the edge, never outside its zone
    reading.positions.insert((zone_id(1), agent_id(3)), (1.5, -0.2));
    let scene = scene_of(&reading, Lang::Fr);
    let zone = &scene.zones[0];
    assert!(zone.rect.contains_rect(zone.field), "{:?} in {:?}", zone.field, zone.rect);
    let (x, y) = reading.positions[&(zone_id(1), agent_id(2))];
    let dot = &zone.dots[1];
    assert_eq!((dot.name.as_str(), dot.position), ("wanderer-2", Some((x, y))));
    assert_eq!(dot.centre, zone.field.min + vec2(x as f32 * zone.field.width(), y as f32 * zone.field.height()));
    assert_eq!(zone.dots[2].centre, pos2(zone.field.right(), zone.field.top()));
    // A wanderer of zone-4 is in zone-4
    assert!(scene.zones[3].dots.iter().all(|dot| scene.zones[3].field.contains(dot.centre)));
}

#[test]
fn an_agent_without_a_position_is_lined_up_at_the_bottom_of_its_zone() {
    let mut reading = zones("act");
    reading.positions.remove(&(zone_id(1), agent_id(2)));
    reading.positions.remove(&(zone_id(1), agent_id(3)));
    let scene = scene_of(&reading, Lang::Fr);
    let zone = &scene.zones[0];
    let [placed, second, third] = [&zone.dots[0], &zone.dots[1], &zone.dots[2]];
    assert!(placed.position.is_some() && second.position.is_none() && third.position.is_none());
    // Under the field where the others walk, side by side, in the zone
    assert!(second.centre.y > zone.field.bottom() && second.centre.y == third.centre.y, "{:?} {:?}", second.centre, zone.field);
    assert!(second.centre.x < third.centre.x && zone.rect.contains(second.centre) && zone.rect.contains(third.centre));
    assert!(third.centre.x - second.centre.x >= 2.0 * scene::DOT_RADIUS);
}

#[test]
fn a_drop_on_another_zone_that_accepts_its_type_moves_the_agent() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    let names = Names { environment: "zone-1".into(), agent: "wanderer-2".into(), destination: "zone-4".into(), ..Names::default() };
    let moves = Act { environment: zone_id(1), action: Action::Move { agent: agent_id(2), to: zone_id(4) }, names };
    assert_eq!(scene.dropped(&carried(2), &zone_id(4), false, Lang::Fr), Dropped::Moves(moves));
    // Dropped in its own zone: no move
    assert_eq!(scene.dropped(&carried(2), &zone_id(1), false, Lang::Fr), Dropped::Stays);
    // The zones that take it, lit while it is dragged: the others, not its own
    let lit: Vec<bool> = (1..=4).map(|zone| scene.accepts(&carried(2), &zone_id(zone), false, Lang::Fr)).collect();
    assert_eq!(lit, [false, true, true, true]);
}

#[test]
fn a_drop_says_why_the_agent_cannot_go_there() {
    let refused = |reading: &WanderersReading, onto: usize, busy: bool, lang: Lang| scene_of(reading, lang).dropped(&carried(2), &zone_id(onto), busy, lang);
    let mut reading = zones("act");
    reading.reading.environments[2].types = Some(vec!["Thermometer".into()]);
    assert_eq!(refused(&reading, 3, false, Lang::Fr), Dropped::Refused("« zone-3 » n'accepte pas le type « Wanderer ».".into()));
    assert_eq!(refused(&reading, 3, false, Lang::En), Dropped::Refused("\"zone-3\" does not accept the type \"Wanderer\".".into()));
    assert!(!scene_of(&reading, Lang::Fr).accepts(&carried(2), &zone_id(3), false, Lang::Fr));
    // An environment that did not say its types accepts none
    reading.reading.environments[2].types = None;
    assert_eq!(refused(&reading, 3, false, Lang::Fr), Dropped::Refused("« zone-3 » n'accepte pas le type « Wanderer ».".into()));

    // The move is asked of its zone: a network that only reads, an action of the zone not answered yet
    assert_eq!(refused(&zones("read"), 4, false, Lang::Fr), Dropped::Refused("Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).".into()));
    assert_eq!(refused(&zones("act"), 4, true, Lang::Fr), Dropped::Refused("Action en cours…".into()));

    // On its way already, or of a type the program did not register
    let mut reading = zones("act");
    wanderer(&mut reading, 2).state = AgentState::Transit;
    assert_eq!(refused(&reading, 4, false, Lang::Fr), Dropped::Refused("wanderer-2 est déjà en route.".into()));
    let mut reading = zones("act");
    wanderer(&mut reading, 2).type_name = None;
    assert_eq!(refused(&reading, 4, false, Lang::Fr), Dropped::Refused("wanderer-2 ne peut pas voyager : son type n'est pas enregistré (register_agent_type).".into()));

    // Gone from its zone since it was caught
    let mut reading = zones("act");
    reading.reading.environments[0].agents.as_mut().unwrap().remove(1);
    assert_eq!(refused(&reading, 4, false, Lang::Fr), Dropped::Refused("Aucun agent « wanderer-2 » dans « zone-1 ».".into()));
}

#[test]
fn a_drop_in_its_own_zone_changes_no_zone_and_says_why_not_when_the_agent_is_on_its_way_or_gone() {
    let refused = |reading: &WanderersReading| scene_of(reading, Lang::Fr).dropped(&carried(2), &zone_id(1), false, Lang::Fr);
    let mut reading = zones("act");
    wanderer(&mut reading, 2).state = AgentState::Transit;
    assert_eq!(refused(&reading), Dropped::Refused("wanderer-2 est déjà en route.".into()));
    let mut reading = zones("act");
    reading.reading.environments[0].agents.as_mut().unwrap().remove(1);
    assert_eq!(refused(&reading), Dropped::Refused("Aucun agent « wanderer-2 » dans « zone-1 ».".into()));

    // Its place goes in a message: sent while an action of its zone waits for its outcome, refused over a network that
    // only reads
    assert_eq!(scene_of(&zones("act"), Lang::Fr).dropped(&carried(2), &zone_id(1), true, Lang::Fr), Dropped::Stays);
    assert_eq!(scene_of(&zones("read"), Lang::Fr).dropped(&carried(2), &zone_id(1), true, Lang::Fr), Dropped::Refused("Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).".into()));
}

#[test]
fn a_wanderer_added_is_proposed_the_next_free_name() {
    assert_eq!(scene_of(&zones("act"), Lang::Fr).free_name("wanderer"), "wanderer-13");
    let mut reading = zones("act");
    wanderer(&mut reading, 5).name = "wanderer-40".into();
    wanderer(&mut reading, 6).name = "visitor-99".into();
    assert_eq!(scene_of(&reading, Lang::Fr).free_name("wanderer"), "wanderer-41");
}

#[test]
fn a_zone_to_create_is_proposed_the_next_free_name() {
    assert_eq!(scene_of(&zones("act"), Lang::Fr).free_zone_name("zone"), "zone-5");
    assert_eq!(scene_of(&with_zone(zones("act"), 9), Lang::Fr).free_zone_name("zone"), "zone-10");
}

#[test]
fn the_positions_are_the_observables_x_and_y_of_an_answer_agents() {
    let answer = json!({"cam-admin": 1, "op": "agents", "agents": [
        {"id": "a", "name": "wanderer-1", "type": "Wanderer", "state": "alive", "observables": {"x": 0.25, "y": 0.5}},
        {"id": "b", "name": "thermometer", "type": "Thermometer", "state": "alive", "observables": {"celsius": 21.5}},
        {"id": "c", "name": "half", "state": "alive", "observables": {"x": 0.25}},
        {"id": "d", "name": "words", "state": "alive", "observables": {"x": "left", "y": 0.5}},
        {"id": "e", "name": "without", "state": "alive"},
        {"id": "f", "name": "integers", "state": "alive", "observables": {"x": 1, "y": 0}}
    ]});
    assert_eq!(scene::positions_of(&answer), [("a".to_string(), (0.25, 0.5)), ("f".to_string(), (1.0, 0.0))]);
    // A refusal has no agents
    assert!(scene::positions_of(&json!({"cam-admin": 1, "op": "agents", "error": "not allowed"})).is_empty());
}

#[test]
fn the_walls_are_the_observable_walls_of_an_answer_agents_and_are_counted() {
    let answer = json!({"cam-admin": 1, "op": "agents", "agents": [
        {"id": "a", "name": "wanderer-1", "type": "Wanderer", "state": "alive", "observables": {"x": 0.25, "y": 0.5, "walls": "open"}},
        {"id": "b", "name": "wanderer-2", "type": "Wanderer", "state": "alive", "observables": {"walls": "closed"}},
        {"id": "c", "name": "ajar", "state": "alive", "observables": {"walls": "ajar"}},
        {"id": "d", "name": "boolean", "state": "alive", "observables": {"walls": true}},
        {"id": "e", "name": "without", "state": "alive"}
    ]});
    assert_eq!(scene::walls_in(&answer), [("a".to_string(), true), ("b".to_string(), false)]);
    assert!(scene::walls_in(&json!({"cam-admin": 1, "op": "agents", "error": "not allowed"})).is_empty());
    // Open, of how many that tell them
    let mut reading = zones("act");
    assert_eq!(scene::walls_of(&reading.walls), (0, 12));
    reading.walls.insert((zone_id(1), agent_id(2)), true);
    assert_eq!(scene::walls_of(&reading.walls), (1, 12));
    assert_eq!(scene::walls_of(&scene::Walls::new()), (0, 0));
}

#[test]
fn the_messages_of_the_window_hold_a_wanderer_at_a_place_and_open_or_close_its_walls() {
    assert_eq!(scene::hold_message((0.42, 0.6)), MessageContent::Json(json!({"hold": {"x": 0.42, "y": 0.6}})));
    assert_eq!(scene::walls_message(true), MessageContent::Json(json!({"walls": "open"})));
    assert_eq!(scene::walls_message(false), MessageContent::Json(json!({"walls": "closed"})));
}

#[test]
fn an_agent_is_alive_in_a_zone_when_the_reading_shows_it_there_alive() {
    let mut reading = zones("act");
    assert!(scene::alive_in(&reading, &zone_id(1), &agent_id(2)));
    assert!(!scene::alive_in(&reading, &zone_id(2), &agent_id(2)));
    assert!(!scene::alive_in(&reading, "nowhere", &agent_id(2)));
    wanderer(&mut reading, 2).state = AgentState::Transit;
    assert!(!scene::alive_in(&reading, &zone_id(1), &agent_id(2)));
    moved(&mut reading, 3, 4, (0.5, 0.5));
    assert!(scene::alive_in(&reading, &zone_id(4), &agent_id(3)) && !scene::alive_in(&reading, &zone_id(1), &agent_id(3)));
}

#[test]
fn a_point_of_a_zone_is_the_place_drawn_there() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    let zone = &scene.zones[3];
    // Each dot back to its place, to 4 decimals
    for dot in &zone.dots {
        assert_eq!(Some(zone.place_at(dot.centre)), dot.position, "{dot:?}");
    }
    let field = zone.field;
    assert_eq!(zone.place_at(field.min + vec2(0.8 * field.width(), 0.25 * field.height())), (0.8, 0.25));
    // On the name of the zone, or out of it: on the edge of its field
    assert_eq!(zone.place_at(zone.rect.min), (0.0, 0.0));
    assert_eq!(zone.place_at(zone.rect.max + vec2(50.0, 50.0)), (1.0, 1.0));
}

#[test]
fn a_wanderer_dropped_is_drawn_in_the_zone_and_at_the_point_it_was_dropped() {
    let mut scene = scene_of(&zones("act"), Lang::Fr);
    let field = scene.zones[3].field;
    let point = field.min + vec2(0.8 * field.width(), 0.25 * field.height());
    let landing = scene.landing(&carried(2), &zone_id(4), point).expect("a landing on zone-4");
    assert_eq!((landing.agent.clone(), landing.onto.clone(), landing.place), (agent_id(2), zone_id(4), (0.8, 0.25)));
    assert_eq!(scene.landing(&carried(2), "nowhere", point), None);
    scene.land(&landing.agent, &landing.onto, landing.place);
    assert!(scene.dot(&zone_id(1), &agent_id(2)).is_none());
    let (zone, dot) = scene.dot(&zone_id(4), &agent_id(2)).expect("wanderer-2 in zone-4");
    assert_eq!((zone.card.name.as_str(), dot.position, dot.centre), ("zone-4", Some((0.8, 0.25)), point));
    // Drawn last: on top of the agents of its new zone
    assert_eq!(zone.dots.last().map(|dot| dot.name.as_str()), Some("wanderer-2"));

    // Shown in zone-4 by a reading already: drawn once, where it was dropped
    let mut reading = zones("act");
    moved(&mut reading, 2, 4, (0.5, 0.5));
    let mut scene = scene_of(&reading, Lang::Fr);
    scene.land(&agent_id(2), &zone_id(4), (0.8, 0.25));
    assert_eq!(scene.zones.iter().flat_map(|zone| &zone.dots).filter(|dot| dot.id == agent_id(2)).count(), 1);
    assert_eq!(scene.dot(&zone_id(4), &agent_id(2)).map(|(_, dot)| dot.centre), Some(point));
}

#[test]
fn a_landing_sends_its_place_once_the_wanderer_is_in_its_zone_and_ends_when_a_reading_shows_it_there() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    let field = scene.zones[3].field;
    let mut landing = scene.landing(&carried(2), &zone_id(4), field.min + vec2(0.8 * field.width(), 0.25 * field.height())).unwrap();
    // In zone-1 still, then on its way: nothing yet
    assert_eq!(landing.on_reading(&zones("act")), Landed::Waits);
    let mut on_its_way = zones("act");
    wanderer(&mut on_its_way, 2).state = AgentState::Transit;
    assert_eq!(landing.on_reading(&on_its_way), Landed::Waits);

    // Alive in zone-4, at the place it had: its place, once, to zone-4
    let mut came = zones("act");
    moved(&mut came, 2, 4, (0.5, 0.5));
    let names = Names { environment: "zone-4".into(), agent: "wanderer-2".into(), ..Names::default() };
    let place = Act { environment: zone_id(4), action: Action::Send { agent: agent_id(2), content: MessageContent::Json(json!({"place": {"x": 0.8, "y": 0.25}})) }, names };
    assert_eq!(landing.on_reading(&came), Landed::Sends(place));
    assert_eq!(landing.on_reading(&came), Landed::Waits);

    // Shown a step from where it was dropped: ended, and it stays so
    let mut there = zones("act");
    moved(&mut there, 2, 4, (0.81, 0.25));
    assert_eq!(landing.on_reading(&there), Landed::Done);
    assert_eq!(landing.on_reading(&came), Landed::Done);
}

#[test]
fn a_landing_whose_place_never_comes_ends_after_its_readings() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    let mut landing = scene.landing(&carried(2), &zone_id(4), scene.zones[3].field.max).unwrap();
    let ends: Vec<bool> = (0..scene::LANDING_READINGS).map(|_| landing.on_reading(&zones("act")) == Landed::Done).collect();
    assert!(ends.iter().rev().skip(1).all(|done| !done) && ends.last() == Some(&true), "{ends:?}");
}

/// A tag as wide as the name of a wanderer, 13 points, with its margins.
const TAG: eframe::egui::Vec2 = vec2(80.0, 20.0);

#[test]
fn the_name_of_an_agent_in_the_middle_of_its_zone_is_written_above_it() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    let zone = &scene.zones[0];
    let centre = zone.field.center();
    let tag = zone.tag_at(centre, TAG);
    assert!(tag.bottom() <= centre.y - DOT_RADIUS && (tag.center().x - centre.x).abs() < 0.5, "{tag:?} over {centre:?}");
}

#[test]
fn the_name_of_an_agent_at_the_top_of_its_zone_is_written_under_it_and_leaves_the_name_of_the_zone_alone() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    for zone in &scene.zones {
        let centre = pos2(zone.field.center().x, zone.field.top());
        let tag = zone.tag_at(centre, TAG);
        assert!(tag.top() >= zone.rect.top() + HEADER, "{} : {tag:?} on the band of its name", zone.card.name);
        assert!(tag.top() >= centre.y + DOT_RADIUS, "{} : {tag:?} on the disk at {centre:?}", zone.card.name);
    }
}

#[test]
fn the_name_of_an_agent_on_a_side_of_its_zone_stays_within_the_zone() {
    let scene = scene_of(&zones("act"), Lang::Fr);
    for zone in &scene.zones {
        for x in [zone.field.left(), zone.field.right()] {
            let tag = zone.tag_at(pos2(x, zone.field.center().y), TAG);
            assert!(tag.left() >= zone.rect.left() && tag.right() <= zone.rect.right(), "{} : {tag:?} past its sides {:?}", zone.card.name, zone.rect);
        }
    }
}

#[test]
fn the_window_is_woken_by_each_reading_handed_to_it() {
    let window = eframe::egui::Context::default();
    // Its first passes drawn: nothing more asked of it
    for _ in 0..10 {
        if !window.has_requested_repaint() {
            break;
        }
        window.run_ui(eframe::egui::RawInput::default(), |_| {}).textures_delta.clear();
    }
    assert!(!window.has_requested_repaint());
    let mut survey = WanderersSurvey::waking(window.clone());
    survey.handed();
    assert!(window.has_requested_repaint());
}
