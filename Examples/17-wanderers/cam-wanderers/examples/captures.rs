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
#[path = "../../../../tools/support/temporary_folder.rs"]
mod temporary_folder;

use cam_console::app::{Settings, ThemeChoice};
use cam_console::model::Lang;
use cam_console::reader::{Act, Action, Command, Names, Outcome, ReaderConfig};
use cam_protocol::network::Network;
use cam_wanderers::app::{PERIOD, Source, WanderersApp};
use cam_wanderers::scenario::{SavedAgent, SavedEnvironment, Scenario};
use cam_wanderers::scene::WanderersReading;
use eframe::egui::accesskit::Role;
use eframe::egui::{Key, Modifiers, Pos2, Rect, Vec2};
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use std::io::{BufRead, BufReader};
use std::path::{Path, PathBuf};
use std::process::{Command as Process, Stdio};
use std::time::{Duration, Instant};
use temporary_folder::TemporaryFolder;

type Window = Harness<'static, WanderersApp>;

const LARGE: (&str, Vec2) = ("1440x900", Vec2::new(1440.0, 900.0));
const SMALL: (&str, Vec2) = ("960x540", Vec2::new(960.0, 540.0));
const THEMES: [(&str, ThemeChoice); 2] = [("clair", ThemeChoice::Light), ("sombre", ThemeChoice::Dark)];

/// One series of captures: the folder, and how the window is drawn, with the names of its size, theme and language.
struct Series<'a> {
    folder: &'a Path,
    size: (&'static str, Vec2),
    theme: (&'static str, ThemeChoice),
    lang: (&'static str, Lang),
}

impl Series<'_> {
    /// The window on a reading given, without a reader.
    fn open(&self, reading: WanderersReading) -> Window {
        let settings = Settings { lang: self.lang.1, theme: self.theme.1, namespace: "wanderers".into() };
        let mut harness = Harness::builder().wgpu().with_size(self.size.1).build_eframe(move |cc| WanderersApp::new(cc, settings, Source::Given(Vec::new()), vec![reading]));
        harness.run_steps(4);
        harness
    }

    /// The window that reads the example Wanderers.
    fn read(&self, rendezvous: &Path) -> Window {
        let config = ReaderConfig { namespace: PROGRAM.into(), network: Network::Machine { local_dir: Some(rendezvous.into()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
        let settings = Settings { lang: self.lang.1, theme: self.theme.1, namespace: PROGRAM.into() };
        Harness::builder().wgpu().with_size(self.size.1).build_eframe(move |cc| WanderersApp::with_reader(cc, settings, config))
    }

    fn save(&self, harness: &mut Window, what: &str) {
        harness.run_steps(4);
        let path = self.folder.join(format!("wanderers-{what}-{}-{}-{}.png", self.theme.0, self.lang.0, self.size.0));
        harness.render().unwrap().save(&path).unwrap();
        println!("{}", path.display());
    }
}

/// The namespace of the example Wanderers started here.
const PROGRAM: &str = "wanderers-captures";

/// Where an element named so is, on the screen.
fn centre(harness: &Window, name: &str) -> Option<Pos2> {
    let scale = harness.ctx.pixels_per_point();
    harness.root().children_recursive().find_map(|node| {
        let node = node.accesskit_node();
        let bounds = node.bounding_box().filter(|_| node.label().as_deref() == Some(name))?;
        Some(Rect::from_min_max(Pos2::new(bounds.x0 as f32 / scale, bounds.y0 as f32 / scale), Pos2::new(bounds.x1 as f32 / scale, bounds.y1 as f32 / scale)).center())
    })
}

/// Catch an agent and carry it over a zone, the button still pressed.
fn carry(harness: &mut Window, from: Pos2, to: Pos2) {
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
fn file_named(harness: &mut Window, label: &str, path: &Path) {
    harness.get_by_role_and_label(Role::TextInput, label).focus();
    harness.run_steps(1);
    harness.key_press_modifiers(Modifiers::COMMAND, Key::A);
    harness.get_by_role_and_label(Role::TextInput, label).type_text(&path.display().to_string());
    harness.run_steps(2);
}

/// The outcomes of the actions sent from the one of this rank on: each made, but the additions of the names refused.
fn answered(harness: &mut Window, from: usize, refused: &[&str]) {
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

fn main() {
    let mut arguments = std::env::args_os().skip(1);
    let Some(folder) = arguments.next().map(PathBuf::from) else {
        eprintln!("usage: captures <folder> [<Wanderers>]");
        std::process::exit(2);
    };
    let program = arguments.next().map(PathBuf::from);
    std::fs::create_dir_all(&folder).unwrap();
    // The files of the scenario, at a short path: the banner says it
    let files = cam_protocol::machine_bus::short_temp_dir().join("cam-wanderers-scenario");
    std::fs::create_dir_all(&files).unwrap();
    let base = fixture::zones("act");
    let (mut scenario, _) = Scenario::of_reading(&base, &saved::states(&base));
    scenario.environments.truncate(2);
    scenario.environments.push(SavedEnvironment { name: "zone-9".into(), agents: vec![SavedAgent { name: "wanderer-20".into(), agent_type: "Wanderer".into(), saved_state: None }] });
    scenario.write(&files.join("partie.json")).unwrap();

    for size in [LARGE, SMALL] {
        for theme in THEMES {
            for lang in [("fr", Lang::Fr), ("en", Lang::En)] {
                let series = Series { folder: &folder, size, theme, lang };
                maps(&series);
                drags(&series);
                pointer_and_walls(&series);
                saving(&series, &files);
                loading(&series, &files);
            }
        }
    }
    if let Some(program) = program {
        real_program(&program, &folder);
    }
}

/// The map, the states of the agents, an agent chosen, a zone to stop and the map of five zones.
fn maps(series: &Series) {
    series.save(&mut series.open(fixture::zones("act")), "carte");

    // A wanderer on its way, two without a place, zone-2 chosen with its list of agents
    let mut reading = fixture::zones("act");
    fixture::wanderer(&mut reading, 5).state = cam_console::model::AgentState::Transit;
    for wanderer in [8, 9] {
        reading.positions.remove(&(fixture::zone_id(3), fixture::agent_id(wanderer)));
    }
    let mut harness = series.open(reading);
    harness.get_by_label("zone-2, 3 agents").click_accesskit();
    series.save(&mut harness, "etats");

    // An agent chosen: its panel, where it can go
    let mut harness = series.open(fixture::zones("act"));
    harness.get_by_label("wanderer-2, zone-1").click_accesskit();
    series.save(&mut harness, "agent");

    // A zone to stop, confirmed first; the map of five zones, drawn three by two
    let mut harness = series.open(fixture::zones("act"));
    harness.get_by_label("zone-3, 3 agents").click_accesskit();
    harness.run_steps(2);
    harness.get_by_role_and_label(Role::Button, series.lang.1.pick("Arrêter la zone…", "Stop the zone…")).click_accesskit();
    series.save(&mut harness, "zone-arreter");
    series.save(&mut series.open(fixture::with_zone(fixture::zones("act"), 5)), "carte-cinq-zones");
}

/// An agent dragged to another zone, dropped, or refused.
fn drags(series: &Series) {
    // A drag under way: zone-2, zone-3 and zone-4 take it; zone-3 takes another type in the second
    let mut harness = series.open(fixture::zones("act"));
    let (from, to) = (centre(&harness, "wanderer-2, zone-1").unwrap(), centre(&harness, "zone-4, 3 agents").unwrap());
    carry(&mut harness, from, to);
    series.save(&mut harness, "glisser");
    let mut reading = fixture::zones("act");
    reading.reading.environments[2].types = Some(vec!["Thermometer".into()]);
    let mut harness = series.open(reading);
    carry(&mut harness, from, to);
    series.save(&mut harness, "glisser-filtre");

    // The banner after the drop; a drop refused over a network that only reads
    let mut harness = series.open(fixture::zones("act"));
    let names = Names { environment: "zone-1".into(), agent: "wanderer-2".into(), destination: "zone-4".into(), ..Names::default() };
    let act = Act { environment: fixture::zone_id(1), action: Action::Move { agent: fixture::agent_id(2), to: fixture::zone_id(4) }, names };
    harness.state_mut().take_outcome(Outcome { act: act.clone(), result: Ok(serde_json::json!({"cam-admin": 1, "op": "move"})) });
    series.save(&mut harness, "bandeau");

    // A wanderer dropped beside the middle of zone-4: drawn there, come to zone-4 where it was in zone-1
    let mut harness = series.open(fixture::zones("act"));
    let point = to + Vec2::new(-90.0, -50.0);
    carry(&mut harness, from, point);
    harness.drop_at(point);
    harness.run_steps(2);
    harness.state_mut().take_outcome(Outcome { act, result: Ok(serde_json::json!({"cam-admin": 1, "op": "move"})) });
    let mut came = fixture::zones("act");
    fixture::moved(&mut came, 2, 4, (0.2, 0.3));
    harness.state_mut().take_reading(came);
    series.save(&mut harness, "pose");
    let mut harness = series.open(fixture::zones("read"));
    carry(&mut harness, from, to);
    harness.drop_at(to);
    series.save(&mut harness, "lecture");
}

/// A wanderer held under the pointer, then the box of the walls.
fn pointer_and_walls(series: &Series) {
    // A wanderer under the pointer: drawn where the pointer found it, with its name, while the reading says
    // it walked on
    let mut harness = series.open(fixture::zones("act"));
    let from = centre(&harness, "wanderer-2, zone-1").unwrap();
    harness.hover_at(from);
    harness.run_steps(2);
    let mut walked = fixture::zones("act");
    walked.positions.insert((fixture::zone_id(1), fixture::agent_id(2)), (0.9, 0.9));
    harness.state_mut().take_reading(walked);
    series.save(&mut harness, "tenu");

    // The walls: open for every wanderer, then for seven out of twelve, then the help of the box
    let mut open_walls = fixture::zones("act");
    open_walls.walls.values_mut().for_each(|open| *open = true);
    series.save(&mut series.open(open_walls), "murs-leves");
    let mut some = fixture::zones("act");
    for wanderer in 1..=7 {
        some.walls.insert((fixture::zone_id((wanderer - 1) / 3 + 1), fixture::agent_id(wanderer)), true);
    }
    series.save(&mut series.open(some), "murs-partiels");
    let mut harness = series.open(fixture::zones("act"));
    let tick = centre(&harness, series.lang.1.pick("Lever les murs", "Open the walls")).unwrap();
    harness.hover_at(tick);
    harness.run_steps(60);
    series.save(&mut harness, "murs-aide");
}

/// The scenario saved, by a window that acts, then by one that only reads.
fn saving(series: &Series, files: &Path) {
    let lang = series.lang.1;
    // The scenario: a saving under way (the zones paused, the buttons grey), then done
    let mut harness = series.open(fixture::zones("act"));
    file_named(&mut harness, lang.pick("Fichier du scénario", "Scenario file"), &files.join("scenario.json"));
    harness.get_by_role_and_label(Role::Button, lang.pick("Enregistrer", "Save")).click_accesskit();
    harness.run_steps(1);
    harness.state_mut().take_reading(fixture::zones("act"));
    series.save(&mut harness, "scenario-en-cours");
    answered(&mut harness, 0, &[]);
    for _ in 0..2 {
        harness.state_mut().take_reading(fixture::zones("act"));
    }
    let reading = fixture::zones("act");
    harness.state_mut().take_reading(WanderersReading { saved_states: Some(saved::states(&reading)), ..reading });
    harness.run_steps(2);
    answered(&mut harness, 4, &[]);
    series.save(&mut harness, "scenario-enregistre");

    // Where the window only reads: saved without a pause, and why it does not load
    let mut harness = series.open(fixture::zones("read"));
    file_named(&mut harness, lang.pick("Fichier du scénario", "Scenario file"), &files.join("lecture.json"));
    harness.get_by_role_and_label(Role::Button, lang.pick("Enregistrer", "Save")).click_accesskit();
    harness.run_steps(1);
    harness.state_mut().take_reading(fixture::zones("read"));
    let reading = fixture::zones("read");
    harness.state_mut().take_reading(WanderersReading { saved_states: Some(saved::states(&reading)), ..reading });
    series.save(&mut harness, "scenario-lecture");
}

/// The scenario loaded over the running system.
fn loading(series: &Series, files: &Path) {
    let lang = series.lang.1;
    // A loading to confirm, a zone of the file missing here, created first; then done in part, an addition
    // refused
    let mut harness = series.open(fixture::zones("act"));
    file_named(&mut harness, lang.pick("Fichier du scénario", "Scenario file"), &files.join("partie.json"));
    harness.get_by_role_and_label(Role::Button, lang.pick("Charger…", "Load…")).click_accesskit();
    series.save(&mut harness, "scenario-charger");
    harness.get_by_role_and_label(Role::Button, lang.pick("Remplacer", "Replace")).click_accesskit();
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
    series.save(&mut harness, "scenario-charge-en-partie");
}

/// The window drawn for a while.
fn walk(harness: &mut Window, seconds: u64) {
    let end = Instant::now() + Duration::from_secs(seconds);
    draw_until(harness, |_| Instant::now() >= end);
}

/// The window drawn until it is as wanted, ten seconds at most.
fn draw_until(harness: &mut Window, done: impl Fn(&Window) -> bool) {
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline && !done(harness) {
        harness.run_steps(1);
        std::thread::sleep(Duration::from_millis(20));
    }
}

/// The example Wanderers, read and driven by the window.
fn real_program(program: &Path, folder: &Path) {
    let rendezvous = TemporaryFolder::new(cam_protocol::machine_bus::short_temp_dir().join(format!("cam-wanderers-captures-{}", std::process::id())));
    std::fs::create_dir_all(&rendezvous).unwrap();
    let mut child = Process::new(program).arg(PROGRAM).env("CAM_LOCAL_DIR", &*rendezvous).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
    let mut stdout = BufReader::new(child.stdout.take().unwrap());
    let mut line = String::new();
    stdout.read_line(&mut line).unwrap();
    assert_eq!(line.trim(), "ready", "the program said {line:?}");
    let series = THEMES.map(|theme| Series { folder, size: LARGE, theme, lang: ("fr", Lang::Fr) });
    // A wanderer moved in each theme: wanderer-2 to zone-4, then wanderer-5 to zone-3
    dropped(&series[0], &rendezvous, "wanderer-2, zone-1", "zone-4, 3 agents");
    dropped(&series[1], &rendezvous, "wanderer-5, zone-2", "zone-3, 3 agents");
    // The walls lifted from the first window, still open in the second: three seconds of wandering, then the map
    for (index, series) in series.iter().enumerate() {
        let mut harness = series.read(&rendezvous);
        draw_until(&mut harness, |harness| centre(harness, "Lever les murs").is_some());
        if index == 0 {
            harness.get_by_label("Lever les murs").click_accesskit();
        }
        walk(&mut harness, 3);
        series.save(&mut harness, "murs");
    }
    drop(child.stdin.take());
    for line in stdout.lines() {
        println!("{}", line.unwrap());
    }
    assert!(child.wait().unwrap().success());
}

/// The map of the real program, a wanderer carried to another zone and landed there, then one held under the pointer.
fn dropped(series: &Series, rendezvous: &Path, wanderer: &str, zone: &str) {
    let mut harness = series.read(rendezvous);
    draw_until(&mut harness, |harness| centre(harness, "wanderer-12, zone-4").is_some());
    walk(&mut harness, 2);
    series.save(&mut harness, "carte");
    harness.get_by_label("Figer l'affichage").click_accesskit();
    harness.run_steps(3);
    let (from, to) = (centre(&harness, wanderer).unwrap(), centre(&harness, zone).unwrap());
    carry(&mut harness, from, to);
    series.save(&mut harness, "glisser");
    // Dropped, the map moving again: a second later, landed where it was dropped
    harness.drop_at(to);
    harness.run_steps(2);
    harness.get_by_label("Figer l'affichage").click_accesskit();
    walk(&mut harness, 1);
    series.save(&mut harness, "pose");
    // A wanderer under the pointer for a second: it stands there, its name shown
    let held = centre(&harness, "wanderer-3, zone-1").unwrap();
    harness.hover_at(held);
    walk(&mut harness, 1);
    series.save(&mut harness, "tenu");
}
