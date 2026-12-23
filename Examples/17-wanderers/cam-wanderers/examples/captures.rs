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

//! The captures of the window, drawn by wgpu: the map, the states of the agents and a zone chosen, an agent chosen with its
//! panel, a drag under way (the zones that take the agent lit), the banner after the drop, a wanderer landed where it
//! was dropped, a drop refused, a wanderer held under the pointer, the box of the walls open, mixed and with its help;
//! the scenario file: a saving under way and done, a loading to confirm and done in part (a zone of the file created
//! first), a saving where the window only reads; a zone to stop, confirmed first, and the map of five zones;
//! in light and dark, in French and English, at the comfortable and at the smallest size, from the zones of the window
//! tests. Given the example Wanderers, the same map, drag and landing on the real program, then a wanderer held and the
//! walls lifted.
//!   cargo run -p cam-wanderers --example wanderers-captures -- <folder> [<Wanderers>]

#[path = "../tests/fixtures/zones.rs"]
mod fixture;
#[path = "../tests/fixtures/states.rs"]
mod saved;

use cam_console::app::{Settings, ThemeChoice};
use cam_console::model::Lang;
use cam_console::reader::{Act, Action, Command, Names, Outcome, ReaderConfig};
use cam_protocol::network::Network;
use cam_wanderers::app::{PERIOD, Source, WanderersApp};
use cam_wanderers::scenario::{SavedAgent, SavedEnvironment, Scenario};
use cam_wanderers::scene::WanderersReading;
use eframe::egui::accesskit::Role;
use eframe::egui::{self, Key, Modifiers, Pos2, Rect};
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use std::io::{BufRead, BufReader};
use std::path::{Path, PathBuf};
use std::process::{Command as Process, Stdio};
use std::time::{Duration, Instant};

/// Where an element named so is, on the screen.
fn centre(harness: &Harness<'_, WanderersApp>, name: &str) -> Option<Pos2> {
    let scale = harness.ctx.pixels_per_point();
    harness.root().children_recursive().find_map(|node| {
        let node = node.accesskit_node();
        let bounds = node.bounding_box().filter(|_| node.label().as_deref() == Some(name))?;
        Some(Rect::from_min_max(Pos2::new(bounds.x0 as f32 / scale, bounds.y0 as f32 / scale), Pos2::new(bounds.x1 as f32 / scale, bounds.y1 as f32 / scale)).center())
    })
}

/// Catch an agent and carry it over a zone, the button still pressed.
fn carry(harness: &mut Harness<'_, WanderersApp>, from: Pos2, to: Pos2) {
    harness.hover_at(from);
    harness.run_steps(1);
    harness.drag_at(from);
    harness.run_steps(1);
    for step in 1..=4 {
        harness.hover_at(from + (to - from) * step as f32 / 4.0);
        harness.run_steps(1);
    }
}

/// The file of the scenario written in its field, over what it held.
fn file_named(harness: &mut Harness<'_, WanderersApp>, label: &str, path: &Path) {
    harness.get_by_role_and_label(Role::TextInput, label).focus();
    harness.run_steps(1);
    harness.key_press_modifiers(Modifiers::COMMAND, Key::A);
    harness.get_by_role_and_label(Role::TextInput, label).type_text(&path.display().to_string());
    harness.run_steps(2);
}

/// The outcomes of the actions sent from the one of this rank on: each made, but the additions of the names refused.
fn answered(harness: &mut Harness<'_, WanderersApp>, from: usize, refused: &[&str]) {
    let acts: Vec<Act> = harness.state().commands()[from..]
        .iter()
        .filter_map(|command| match command {
            Command::Act(act) => Some(act.clone()),
            _ => None,
        })
        .collect();
    for act in acts {
        let result = if refused.contains(&act.names.agent.as_str()) && matches!(act.action, Action::Add { .. }) {
            serde_json::json!({"cam-admin": 1, "error": "the agent cannot be built: its saved state is not valid"})
        } else {
            serde_json::json!({"cam-admin": 1, "op": "done", "id": "Added0000000001", "name": act.names.agent, "type": "Wanderer", "state": "alive"})
        };
        harness.state_mut().take_outcome(Outcome { act, result: Ok(result) });
    }
    harness.run_steps(2);
}

fn save(harness: &mut Harness<'_, WanderersApp>, folder: &Path, name: &str) {
    harness.run_steps(4);
    let path = folder.join(format!("{name}.png"));
    harness.render().unwrap().save(&path).unwrap();
    println!("{}", path.display());
}

fn main() {
    let mut arguments = std::env::args_os().skip(1);
    let Some(folder) = arguments.next().map(PathBuf::from) else {
        eprintln!("usage: captures <folder> [<Wanderers>]");
        std::process::exit(2);
    };
    let program = arguments.next().map(PathBuf::from);
    std::fs::create_dir_all(&folder).unwrap();
    let sizes = [("1440x900", egui::vec2(1440.0, 900.0)), ("960x540", egui::vec2(960.0, 540.0))];
    let themes = [("clair", ThemeChoice::Light), ("sombre", ThemeChoice::Dark)];
    let langs = [("fr", Lang::Fr), ("en", Lang::En)];
    // The files of the scenario, at a short path: the banner says it
    let files = cam_protocol::machine_bus::short_temp_dir().join("cam-wanderers-scenario");
    std::fs::create_dir_all(&files).unwrap();
    let to_load = files.join("partie.json");
    let base = fixture::zones("act");
    let (mut scenario, _) = Scenario::of_reading(&base, &saved::states(&base));
    scenario.environments.truncate(2);
    scenario.environments.push(SavedEnvironment { name: "zone-9".into(), agents: vec![SavedAgent { name: "wanderer-20".into(), agent_type: "Wanderer".into(), saved_state: None }] });
    scenario.write(&to_load).unwrap();

    for (size_name, size) in sizes {
        for (theme_name, theme) in themes {
            for (lang_name, lang) in langs {
                let open = |reading: WanderersReading| {
                    let settings = Settings { lang, theme, namespace: "wanderers".into() };
                    let mut harness = Harness::builder().wgpu().with_size(size).build_eframe(move |cc| WanderersApp::new(cc, settings, Source::Given(Vec::new()), vec![reading]));
                    harness.run_steps(4);
                    harness
                };
                let name = |what: &str| format!("wanderers-{what}-{theme_name}-{lang_name}-{size_name}");
                save(&mut open(fixture::zones("act")), &folder, &name("carte"));

                // A wanderer on its way, two without a place, zone-2 chosen with its list of agents
                let mut reading = fixture::zones("act");
                fixture::wanderer(&mut reading, 5).state = cam_console::model::AgentState::Transit;
                for wanderer in [8, 9] {
                    reading.positions.remove(&(fixture::zone_id(3), fixture::agent_id(wanderer)));
                }
                let mut harness = open(reading);
                harness.get_by_label("zone-2, 3 agents").click_accesskit();
                save(&mut harness, &folder, &name("etats"));

                // An agent chosen: its panel, where it can go
                let mut harness = open(fixture::zones("act"));
                harness.get_by_label("wanderer-2, zone-1").click_accesskit();
                save(&mut harness, &folder, &name("agent"));

                // A drag under way: zone-2, zone-3 and zone-4 take it; zone-3 takes another type in the second
                let mut harness = open(fixture::zones("act"));
                let (from, to) = (centre(&harness, "wanderer-2, zone-1").unwrap(), centre(&harness, "zone-4, 3 agents").unwrap());
                carry(&mut harness, from, to);
                save(&mut harness, &folder, &name("glisser"));
                let mut reading = fixture::zones("act");
                reading.reading.environments[2].types = Some(vec!["Thermometer".into()]);
                let mut harness = open(reading);
                carry(&mut harness, from, to);
                save(&mut harness, &folder, &name("glisser-filtre"));

                // The banner after the drop; a drop refused over a network that only reads
                let mut harness = open(fixture::zones("act"));
                let names = Names { environment: "zone-1".into(), agent: "wanderer-2".into(), destination: "zone-4".into(), ..Names::default() };
                let act = Act { environment: fixture::zone_id(1), action: Action::Move { agent: fixture::agent_id(2), to: fixture::zone_id(4) }, names };
                harness.state_mut().take_outcome(Outcome { act: act.clone(), result: Ok(serde_json::json!({"cam-admin": 1, "op": "move"})) });
                save(&mut harness, &folder, &name("bandeau"));

                // A wanderer dropped beside the middle of zone-4: drawn there, come to zone-4 where it was in zone-1
                let mut harness = open(fixture::zones("act"));
                let point = to + egui::vec2(-90.0, -50.0);
                carry(&mut harness, from, point);
                harness.drop_at(point);
                harness.run_steps(2);
                harness.state_mut().take_outcome(Outcome { act, result: Ok(serde_json::json!({"cam-admin": 1, "op": "move"})) });
                let mut came = fixture::zones("act");
                fixture::moved(&mut came, 2, 4, (0.2, 0.3));
                harness.state_mut().take_reading(came);
                save(&mut harness, &folder, &name("pose"));
                let mut harness = open(fixture::zones("read"));
                carry(&mut harness, from, to);
                harness.drop_at(to);
                save(&mut harness, &folder, &name("lecture"));

                // A wanderer under the pointer: drawn where the pointer found it, with its name, while the reading says
                // it walked on
                let mut harness = open(fixture::zones("act"));
                harness.hover_at(from);
                harness.run_steps(2);
                let mut walked = fixture::zones("act");
                walked.positions.insert((fixture::zone_id(1), fixture::agent_id(2)), (0.9, 0.9));
                harness.state_mut().take_reading(walked);
                save(&mut harness, &folder, &name("tenu"));

                // The walls: open for every wanderer, then for seven out of twelve, then the help of the box
                let mut open_walls = fixture::zones("act");
                open_walls.walls.values_mut().for_each(|open| *open = true);
                save(&mut open(open_walls), &folder, &name("murs-leves"));
                let mut some = fixture::zones("act");
                for wanderer in 1..=7 {
                    some.walls.insert((fixture::zone_id((wanderer - 1) / 3 + 1), fixture::agent_id(wanderer)), true);
                }
                save(&mut open(some), &folder, &name("murs-partiels"));
                let mut harness = open(fixture::zones("act"));
                let tick = centre(&harness, lang.pick("Lever les murs", "Open the walls")).unwrap();
                harness.hover_at(tick);
                harness.run_steps(60);
                save(&mut harness, &folder, &name("murs-aide"));

                // The scenario: a saving under way (the zones paused, the buttons grey), then done
                let (field, save_words, load_words, replace) = (lang.pick("Fichier du scénario", "Scenario file"), lang.pick("Enregistrer", "Save"), lang.pick("Charger…", "Load…"), lang.pick("Remplacer", "Replace"));
                let mut harness = open(fixture::zones("act"));
                file_named(&mut harness, field, &files.join("scenario.json"));
                harness.get_by_role_and_label(Role::Button, save_words).click_accesskit();
                harness.run_steps(1);
                harness.state_mut().take_reading(fixture::zones("act"));
                save(&mut harness, &folder, &name("scenario-en-cours"));
                answered(&mut harness, 0, &[]);
                for _ in 0..2 {
                    harness.state_mut().take_reading(fixture::zones("act"));
                }
                let reading = fixture::zones("act");
                harness.state_mut().take_reading(WanderersReading { saved_states: Some(saved::states(&reading)), ..reading });
                harness.run_steps(2);
                answered(&mut harness, 4, &[]);
                save(&mut harness, &folder, &name("scenario-enregistre"));

                // A loading to confirm, a zone of the file missing here, created first; then done in part, an addition
                // refused
                let mut harness = open(fixture::zones("act"));
                file_named(&mut harness, field, &to_load);
                harness.get_by_role_and_label(Role::Button, load_words).click_accesskit();
                save(&mut harness, &folder, &name("scenario-charger"));
                harness.get_by_role_and_label(Role::Button, replace).click_accesskit();
                harness.run_steps(1);
                harness.state_mut().take_reading(fixture::zones("act"));
                answered(&mut harness, 0, &[]);
                let five = || fixture::with_zone(fixture::zones("act"), 9);
                harness.state_mut().take_reading(five());
                answered(&mut harness, 1, &[]);
                for _ in 0..2 {
                    harness.state_mut().take_reading(five());
                }
                harness.run_steps(2);
                answered(&mut harness, 6, &["wanderer-5"]);
                answered(&mut harness, 19, &[]);
                save(&mut harness, &folder, &name("scenario-charge-en-partie"));

                // Where the window only reads: saved without a pause, and why it does not load
                let mut harness = open(fixture::zones("read"));
                file_named(&mut harness, field, &files.join("lecture.json"));
                harness.get_by_role_and_label(Role::Button, save_words).click_accesskit();
                harness.run_steps(1);
                harness.state_mut().take_reading(fixture::zones("read"));
                let reading = fixture::zones("read");
                harness.state_mut().take_reading(WanderersReading { saved_states: Some(saved::states(&reading)), ..reading });
                save(&mut harness, &folder, &name("scenario-lecture"));

                // A zone to stop, confirmed first; the map of five zones, drawn three by two
                let mut harness = open(fixture::zones("act"));
                harness.get_by_label("zone-3, 3 agents").click_accesskit();
                harness.run_steps(2);
                harness.get_by_role_and_label(Role::Button, lang.pick("Arrêter la zone…", "Stop the zone…")).click_accesskit();
                save(&mut harness, &folder, &name("zone-arreter"));
                save(&mut open(fixture::with_zone(fixture::zones("act"), 5)), &folder, &name("carte-cinq-zones"));
            }
        }
    }

    // The real program: its map, then a drag under way over zone-4
    let Some(program) = program else {
        return;
    };
    let rendezvous = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-wanderers-captures-{}", std::process::id()));
    std::fs::create_dir_all(&rendezvous).unwrap();
    let mut child = Process::new(&program).arg("wanderers-captures").env("CAM_LOCAL_DIR", &rendezvous).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
    let mut stdout = BufReader::new(child.stdout.take().unwrap());
    let mut line = String::new();
    stdout.read_line(&mut line).unwrap();
    assert_eq!(line.trim(), "ready", "the program said {line:?}");
    // A wanderer moved in each theme: wanderer-2 to zone-4, then wanderer-5 to zone-3
    let moves = [("wanderer-2, zone-1", "zone-4, 3 agents"), ("wanderer-5, zone-2", "zone-3, 3 agents")];
    for ((theme_name, theme), (wanderer, zone)) in themes.into_iter().zip(moves) {
        let config = ReaderConfig { namespace: "wanderers-captures".into(), network: Network::Machine { local_dir: Some(rendezvous.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
        let settings = Settings { lang: Lang::Fr, theme, namespace: "wanderers-captures".into() };
        let mut harness = Harness::builder().wgpu().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| WanderersApp::with_reader(cc, settings, config));
        let deadline = Instant::now() + Duration::from_secs(10);
        while Instant::now() < deadline && centre(&harness, "wanderer-12, zone-4").is_none() {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        // Two seconds of wandering, then the map
        let walked = Instant::now() + Duration::from_secs(2);
        while Instant::now() < walked {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        save(&mut harness, &folder, &format!("wanderers-carte-{theme_name}-fr-1440x900"));
        harness.get_by_label("Figer l'affichage").click_accesskit();
        harness.run_steps(3);
        let (from, to) = (centre(&harness, wanderer).unwrap(), centre(&harness, zone).unwrap());
        carry(&mut harness, from, to);
        save(&mut harness, &folder, &format!("wanderers-glisser-{theme_name}-fr-1440x900"));
        // Dropped, the map moving again: a second later, landed where it was dropped
        harness.drop_at(to);
        harness.run_steps(2);
        harness.get_by_label("Figer l'affichage").click_accesskit();
        let landed = Instant::now() + Duration::from_secs(1);
        while Instant::now() < landed {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        save(&mut harness, &folder, &format!("wanderers-pose-{theme_name}-fr-1440x900"));
        // A wanderer under the pointer for a second: it stands there, its name shown
        let held = centre(&harness, "wanderer-3, zone-1").unwrap();
        harness.hover_at(held);
        let stood = Instant::now() + Duration::from_secs(1);
        while Instant::now() < stood {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        save(&mut harness, &folder, &format!("wanderers-tenu-{theme_name}-fr-1440x900"));
        drop(harness);
    }
    // The walls lifted from the first window, still open in the second: three seconds of wandering, then the map
    for (index, (theme_name, theme)) in themes.into_iter().enumerate() {
        let config = ReaderConfig { namespace: "wanderers-captures".into(), network: Network::Machine { local_dir: Some(rendezvous.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
        let settings = Settings { lang: Lang::Fr, theme, namespace: "wanderers-captures".into() };
        let mut harness = Harness::builder().wgpu().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| WanderersApp::with_reader(cc, settings, config));
        let deadline = Instant::now() + Duration::from_secs(10);
        while Instant::now() < deadline && centre(&harness, "Lever les murs").is_none() {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        if index == 0 {
            harness.get_by_label("Lever les murs").click_accesskit();
        }
        let wandered = Instant::now() + Duration::from_secs(3);
        while Instant::now() < wandered {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        save(&mut harness, &folder, &format!("wanderers-murs-{theme_name}-fr-1440x900"));
        drop(harness);
    }
    drop(child.stdin.take());
    for line in stdout.lines() {
        println!("{}", line.unwrap());
    }
    assert!(child.wait().unwrap().success());
    let _ = std::fs::remove_dir_all(&rendezvous);
}
