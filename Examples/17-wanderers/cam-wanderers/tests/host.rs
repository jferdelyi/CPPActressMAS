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

//! The window against the example Wanderers, a real C++ program: four zones of three wanderers; a wanderer moved from
//! the keyboard to another zone arrives there with its id and goes on from its place, a wanderer dropped at a point of
//! another zone or of its own lands there and walks on from there, a wanderer added appears; a wanderer under the
//! pointer stands still and walks on once the pointer left, a single hold keeps a wanderer still half a second; with
//! the walls open a wanderer crosses an inner side and an outer side stays a wall, the box lifts the walls of every
//! wanderer; the host started from a scenario file has its zones and its wanderers in place, a bad file stops it with
//! its reason, with five zones the walls open onto the zones beside as the window draws them; with the walls open, ten
//! saves in a row write every wanderer once and let the zones run again, a load puts back the wanderers of the file and
//! removes the others, and leaves paused the zones it did not pause, each wanderer at its place; a pause made by
//! another client, and its end, show at the next reading; a zone added from the window opens onto the zones beside, a
//! zone stopped once confirmed leaves the map, a load that names it creates it again and fills it; over Zenoh, where a
//! network only reads, a drop on another zone is refused and why, a drop in its own zone sends its place still, the box
//! lifts the walls still. Run by ctest (rust.cam, rust.cam.zenoh), which names the program in CAM_WANDERERS_HOST;
//! ignored by a plain `cargo test`.

#[path = "../../../../tools/support/temporary_folder.rs"]
mod temporary_folder;

use cam_console::app::{Settings, ThemeChoice};
use cam_console::model::Lang;
use cam_console::reader::{Reader, ReaderConfig};
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::network::Network;
use cam_protocol::request;
use cam_wanderers::app::{PERIOD, WanderersApp};
use cam_wanderers::scenario::Scenario;
use cam_wanderers::scene::{HEADER, INSET, UNPLACED, WanderersReading, WanderersSurvey, hold_message, walls_message};
use eframe::egui::accesskit::Role;
use eframe::egui::{self, Key, Modifiers, Pos2, Rect};
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use serde_json::json;
use std::io::{BufRead, BufReader};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command as Process, Stdio};
use std::time::{Duration, Instant};
use temporary_folder::TemporaryFolder;

/// The example Wanderers that ctest names.
fn wanderers_host() -> PathBuf {
    std::env::var_os("CAM_WANDERERS_HOST").expect("needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)").into()
}

/// The example Wanderers, running in a private rendezvous folder until its standard input closes.
struct Host {
    child: Child,
    stdin: Option<ChildStdin>,
    stdout: BufReader<ChildStdout>,
}

impl Host {
    /// Starts it with its arguments (the namespace, then `zenoh <port>` to join Zenoh) and waits until it runs.
    fn start(folder: &Path, arguments: &[&str]) -> Self {
        let mut child = Process::new(wanderers_host()).args(arguments).env("CAM_LOCAL_DIR", folder).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
        let stdin = child.stdin.take();
        let mut stdout = BufReader::new(child.stdout.take().unwrap());
        let mut line = String::new();
        stdout.read_line(&mut line).unwrap();
        assert_eq!(line.trim(), "ready", "the host said {line:?}");
        Self { child, stdin, stdout }
    }

    /// Closes its standard input and returns what it said at the end: the wanderers of each zone and its counters.
    fn stop(mut self) -> String {
        drop(self.stdin.take());
        let output: String = (&mut self.stdout).lines().map(|line| line.unwrap() + "\n").collect();
        assert!(self.child.wait().unwrap().success(), "{output}");
        output
    }
}

/// A folder of its own for the rendezvous of a test.
fn folder(name: &str) -> TemporaryFolder {
    let folder = TemporaryFolder::new(cam_protocol::machine_bus::short_temp_dir().join(format!("{name}-{}", std::process::id())));
    std::fs::create_dir_all(&folder).unwrap();
    folder
}

/// What the window says to a screen reader: the name and the value of each element, and where.
fn elements(harness: &Harness<'_, WanderersApp>) -> Vec<(String, Rect)> {
    let scale = harness.ctx.pixels_per_point();
    harness
        .root()
        .children_recursive()
        .filter_map(|node| {
            let node = node.accesskit_node();
            let bounds = node.bounding_box()?;
            let rect = Rect::from_min_max(Pos2::new(bounds.x0 as f32 / scale, bounds.y0 as f32 / scale), Pos2::new(bounds.x1 as f32 / scale, bounds.y1 as f32 / scale));
            Some((format!("{} {}", node.label().unwrap_or_default(), node.value().unwrap_or_default()).trim().to_string(), rect))
        })
        .collect()
}

fn says(harness: &Harness<'_, WanderersApp>, text: &str) -> bool {
    elements(harness).iter().any(|(said, _)| said.contains(text))
}

fn centre(harness: &Harness<'_, WanderersApp>, name: &str) -> Pos2 {
    elements(harness).into_iter().find(|(said, _)| said == name).unwrap_or_else(|| panic!("no « {name} » in {:?}", elements(harness))).1.center()
}

/// An element of this very name, as [`centre`] and a click want it: a wanderer that the window read before the first
/// turn of its zone has no place yet, and its name goes on with « sans position ».
fn names(harness: &Harness<'_, WanderersApp>, name: &str) -> bool {
    elements(harness).iter().any(|(said, _)| said == name)
}

/// How long a wait of these tests lasts at most: a loaded machine reads less often, so each wait ends on what it waits
/// for and its bound counts readings, not milliseconds; the patience only stops a test that would wait forever.
const PATIENCE: Duration = Duration::from_secs(10);

/// How many readings of the test begun after an action may pass before the window shows it, the window reading as
/// often:
/// at most 7 measured, at rest as on a loaded machine; fewer than the 20 a reading keeps what it read for a second.
const WITHIN_READINGS: usize = 12;

/// Empty the queue of the watcher into the readings, and say where those that follow begin: from there, each reading
/// was begun after this call, but the first one, which may have been under way.
fn mark(watcher: &Reader<WanderersSurvey>, readings: &mut Vec<WanderersReading>) -> usize {
    readings.extend(std::iter::from_fn(|| watcher.next(Duration::ZERO)));
    readings.len()
}

/// How many of the readings received after a mark were begun after it: all but the first.
fn begun(received: usize) -> usize {
    received.saturating_sub(1)
}

/// Draw the window until it says what the condition wants, at most the patience.
fn draw_until(harness: &mut Harness<'_, WanderersApp>, condition: impl Fn(&Harness<'_, WanderersApp>) -> bool) -> bool {
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline {
        harness.run_steps(1);
        if condition(harness) {
            return true;
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    false
}

fn click(harness: &mut Harness<'_, WanderersApp>, name: &str) {
    harness.get_by_label(name).click();
    harness.run_steps(3);
}

/// A button drawn and not greyed.
fn enabled(harness: &Harness<'_, WanderersApp>, name: &str) -> bool {
    harness.query_by_role_and_label(Role::Button, name).is_some_and(|button| !button.accesskit_node().is_disabled())
}

/// Whether the pointer on this wanderer finds it, and still will a few turns later: no other is drawn within three
/// disks, for the pointer takes the one drawn above.
fn stands_apart(harness: &Harness<'_, WanderersApp>, name: &str) -> bool {
    let drawn = elements(harness);
    let Some((_, rect)) = drawn.iter().find(|(said, _)| said == name) else { return false };
    drawn.iter().all(|(said, other)| said == name || !said.starts_with("wanderer-") || other.center().distance(rect.center()) > 3.0 * rect.width())
}

/// Freeze the map while this wanderer stands apart, to drag it.
fn freeze_apart(harness: &mut Harness<'_, WanderersApp>, name: &str) {
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline {
        assert!(draw_until(harness, |harness| stands_apart(harness, name)), "{:?}", elements(harness));
        click(harness, "Figer l'affichage");
        if stands_apart(harness, name) {
            return;
        }
        click(harness, "Figer l'affichage");
    }
    panic!("{name} never frozen apart from the others: {:?}", elements(harness));
}

/// Drag with the pointer from a place to another, a frame for each step.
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

/// A point of the field of a zone, x and y from 0 to 1, from where the zone is on the screen.
fn point_in(harness: &Harness<'_, WanderersApp>, zone: &str, (x, y): (f64, f64)) -> Pos2 {
    let rect = elements(harness).into_iter().find(|(said, _)| said == zone).unwrap_or_else(|| panic!("no « {zone} »")).1;
    let field = Rect::from_min_max(rect.min + egui::vec2(INSET, HEADER), rect.max - egui::vec2(INSET, UNPLACED));
    field.min + egui::vec2(x as f32 * field.width(), y as f32 * field.height())
}

/// Where an agent is: the name of its zone, its id, its place.
type Place = (String, String, (f64, f64));

/// Where an agent named so is in a reading.
fn found(reading: &WanderersReading, name: &str) -> Option<Place> {
    reading.reading.environments.iter().find_map(|environment| {
        let agent = environment.agents.as_ref()?.iter().find(|agent| agent.name == name)?;
        let place = reading.positions.get(&(environment.info.id.clone(), agent.id.clone()))?;
        Some((environment.info.name.clone(), agent.id.clone(), *place))
    })
}

fn window(namespace: &str, config: Option<ReaderConfig>) -> Harness<'static, WanderersApp> {
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: namespace.into() };
    Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| match config {
        Some(config) => WanderersApp::with_reader(cc, settings, config),
        None => WanderersApp::from_settings(cc, settings),
    })
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_wanderer_moved_to_zone_4_arrives_with_its_id_and_its_place_and_one_is_added_to_zone_2() {
    let folder = folder("cam-wanderers");
    let host = Host::start(&folder, &["wanderers-host"]);
    let config = ReaderConfig { namespace: "wanderers-host".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    // A reader of the test follows the places, as the window reads them
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-host", Some(config));
    assert!(draw_until(&mut harness, |harness| names(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));

    // Far enough from where it started that a wanderer starting again from there would be told apart
    let far = |readings: &[WanderersReading]| {
        let places: Vec<(f64, f64)> = readings.iter().filter_map(|reading| found(reading, "wanderer-2")).map(|(_, _, place)| place).collect();
        places.first().zip(places.last()).is_some_and(|((x0, y0), (x1, y1))| ((x1 - x0).powi(2) + (y1 - y0).powi(2)).sqrt() > 0.2)
    };
    let mut readings: Vec<WanderersReading> = Vec::new();
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && !far(&readings) {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    assert!(far(&readings), "wanderer-2 never went 0.2 away from where it started");

    // The map frozen, the dots still under the pointer; the system runs on. Moved from the panel: no point dropped
    // at, the wanderer keeps its own place
    harness.run_steps(2);
    click(&mut harness, "Figer l'affichage");
    click(&mut harness, "wanderer-2, zone-1");
    click(&mut harness, "Déplacer vers");
    let drawn = draw_until(&mut harness, |harness| harness.query_by_role_and_label(Role::Button, "zone-4").is_some());
    assert!(drawn, "{:?}", elements(&harness));
    harness.get_by_role_and_label(Role::Button, "zone-4").click();
    harness.run_steps(3);
    readings.extend(std::iter::from_fn(|| watcher.next(Duration::from_millis(10))));
    click(&mut harness, "Déplacer");
    let moved = mark(&watcher, &mut readings);
    assert!(draw_until(&mut harness, |harness| says(harness, "En route : wanderer-2 de « zone-1 » vers « zone-4 ».")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-2, zone-4")), "{:?}", elements(&harness));
    let said_after = begun(mark(&watcher, &mut readings) - moved);
    assert!(said_after <= WITHIN_READINGS, "said in zone-4 after {said_after} readings");

    // The same agent, gone on from its place: at most a step (0.01) per turn of 50 ms since it was last seen in zone-1
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && !readings.last().and_then(|reading| found(reading, "wanderer-2")).is_some_and(|(zone, _, _)| zone == "zone-4") {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let seen: Vec<(u64, Place)> = readings.iter().filter_map(|reading| Some((reading.reading.at_ms, found(reading, "wanderer-2")?))).collect();
    let (left_at, (_, left_id, (x0, y0))) = seen.iter().rfind(|(_, found)| found.0 == "zone-1").cloned().expect("wanderer-2 in zone-1");
    let (came_at, (_, came_id, (x1, y1))) = seen.iter().find(|(_, found)| found.0 == "zone-4").cloned().expect("wanderer-2 in zone-4");
    assert_eq!(left_id, came_id);
    // Six turns more: a reading is dated when it starts, and a loaded machine reads the place up to 300 ms later
    let steps = came_at.saturating_sub(left_at) as f64 / 50.0 + 6.0;
    let distance = ((x1 - x0).powi(2) + (y1 - y0).powi(2)).sqrt();
    assert!(distance <= 0.01 * steps + 0.001, "from ({x0}, {y0}) at {left_at} ms to ({x1}, {y1}) at {came_at} ms");

    // Its own steps from there, not only the observables that travel with it: a reading three turns after it came
    let walked = |readings: &[WanderersReading]| {
        readings.iter().find_map(|reading| {
            let place = found(reading, "wanderer-2").filter(|(zone, _, _)| reading.reading.at_ms >= came_at + 150 && zone == "zone-4")?;
            Some((reading.reading.at_ms, place.2))
        })
    };
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && walked(&readings).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (walked_at, (x2, y2)) = walked(&readings).expect("wanderer-2 in zone-4, three turns after it came");
    // Six turns more: a reading is dated when it starts, and a loaded machine reads the place up to 300 ms later
    let steps = walked_at.saturating_sub(left_at) as f64 / 50.0 + 6.0;
    let distance = ((x2 - x0).powi(2) + (y2 - y0).powi(2)).sqrt();
    assert!(distance <= 0.01 * steps + 0.001, "from ({x0}, {y0}) at {left_at} ms to ({x2}, {y2}) at {walked_at} ms");

    // A wanderer added to zone-2, with the name proposed; the panel frozen around the click, as a reading may move it
    click(&mut harness, "zone-2, 3 agents");
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-13") && enabled(harness, "Ajouter un errant")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");
    click(&mut harness, "Ajouter un errant");
    click(&mut harness, "Figer l'affichage");
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-13, zone-2") && says(harness, "Ajouté : wanderer-13 (Wanderer) dans « zone-2 », id ")), "{:?}", elements(&harness));

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 2 wanderers", "zone-2: 4 wanderers", "zone-3: 3 wanderers", "zone-4: 4 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_that_only_reads_a_drop_is_refused_and_why_over_zenoh() {
    // The program listens on 127.0.0.1:17493; a network reads by default (docs/ADMIN.md)
    let folder = folder("cam-wanderers-zenoh");
    let host = Host::start(&folder, &["wanderers-zenoh", "zenoh", "17493"]);
    let mut harness = window("zenoh://127.0.0.1:17493/wanderers-zenoh", None);
    assert!(draw_until(&mut harness, |harness| says(harness, "Zenoh · tcp/127.0.0.1:17493") && names(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    freeze_apart(&mut harness, "wanderer-2, zone-1");
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), centre(&harness, "zone-4, 3 agents"));
    drag(&mut harness, from, to);
    assert!(draw_until(&mut harness, |harness| says(harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");

    // Nothing was sent: a second later, it walks in zone-1 still
    let still = Instant::now() + Duration::from_secs(1);
    while Instant::now() < still {
        harness.run_steps(1);
        std::thread::sleep(Duration::from_millis(20));
    }
    assert!(says(&harness, "wanderer-2, zone-1") && !says(&harness, "wanderer-2, zone-4"), "{:?}", elements(&harness));
    drop(harness);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_wanderer_dropped_at_a_point_of_zone_4_lands_there_and_walks_on_from_there() {
    let folder = folder("cam-wanderers-land");
    let host = Host::start(&folder, &["wanderers-land"]);
    let config = ReaderConfig { namespace: "wanderers-land".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-land", Some(config));
    assert!(draw_until(&mut harness, |harness| names(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));

    // The point dropped at, far from where it walks: in the opposite quarter of zone-4
    let mut readings: Vec<WanderersReading> = Vec::new();
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && readings.last().and_then(|reading| found(reading, "wanderer-2")).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (_, id, (x0, y0)) = readings.last().and_then(|reading| found(reading, "wanderer-2")).expect("wanderer-2 and its place in a reading");
    let place = (if x0 < 0.5 { 0.85 } else { 0.15 }, if y0 < 0.5 { 0.85 } else { 0.15 });
    harness.run_steps(2);
    freeze_apart(&mut harness, "wanderer-2, zone-1");
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), point_in(&harness, "zone-4, 3 agents", place));
    drag(&mut harness, from, to);
    let dropped = mark(&watcher, &mut readings);
    // Drawn there at once
    assert!(centre(&harness, "wanderer-2, zone-4").distance(to) < 1.0, "{:?}", elements(&harness));
    assert!(draw_until(&mut harness, |harness| says(harness, "En route : wanderer-2 de « zone-1 » vers « zone-4 ».")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");

    // The readings show it there, the same agent, within a few readings
    let landed = |readings: &[WanderersReading]| {
        readings.iter().enumerate().find_map(|(index, reading)| {
            let (zone, landed_id, (x, y)) = found(reading, "wanderer-2")?;
            let there = zone == "zone-4" && ((x - place.0).powi(2) + (y - place.1).powi(2)).sqrt() <= 0.05;
            there.then_some((index, reading.reading.at_ms, landed_id))
        })
    };
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && landed(&readings).is_none() {
        harness.run_steps(1);
        readings.extend(watcher.next(Duration::from_millis(100)));
    }
    let (index, landed_at, landed_id) = landed(&readings).unwrap_or_else(|| panic!("wanderer-2 never shown at {place:?} in zone-4"));
    let landed_after = begun((index + 1).saturating_sub(dropped));
    assert!(landed_after <= WITHIN_READINGS, "shown there after {landed_after} readings");
    assert_eq!(landed_id, id);

    // Then it walks on from there: a step (0.01) per turn of 50 ms at most
    let walked = |readings: &[WanderersReading]| {
        readings.iter().find_map(|reading| {
            let (zone, _, place) = found(reading, "wanderer-2").filter(|(zone, _, _)| zone == "zone-4" && reading.reading.at_ms >= landed_at + 150)?;
            Some((zone, reading.reading.at_ms, place))
        })
    };
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && walked(&readings).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (_, walked_at, (x2, y2)) = walked(&readings).expect("wanderer-2 in zone-4, three turns after it landed");
    // Six turns more: a reading is dated when it starts, and a loaded machine reads the place up to 300 ms later
    let steps = walked_at.saturating_sub(landed_at) as f64 / 50.0 + 6.0;
    let distance = ((x2 - place.0).powi(2) + (y2 - place.1).powi(2)).sqrt();
    assert!(distance <= 0.05 + 0.01 * steps, "from {place:?} at {landed_at} ms to ({x2}, {y2}) at {walked_at} ms");

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 2 wanderers", "zone-4: 4 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

/// Drop wanderer-2 at a point of zone-1 far from where it walks, then follow it in the readings of the watcher: it
/// jumps there within a few readings, the same agent in the same zone, and walks on from there.
fn drop_in_its_own_zone(harness: &mut Harness<'_, WanderersApp>, watcher: &Reader<WanderersSurvey>) {
    // The point dropped at, far from where it walks: in the opposite quarter of zone-1
    let mut readings: Vec<WanderersReading> = Vec::new();
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && readings.last().and_then(|reading| found(reading, "wanderer-2")).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (_, id, (x0, y0)) = readings.last().and_then(|reading| found(reading, "wanderer-2")).expect("wanderer-2 and its place in a reading");
    let place = (if x0 < 0.5 { 0.85 } else { 0.15 }, if y0 < 0.5 { 0.85 } else { 0.15 });
    harness.run_steps(2);
    freeze_apart(harness, "wanderer-2, zone-1");
    let (from, to) = (centre(harness, "wanderer-2, zone-1"), point_in(harness, "zone-1, 3 agents", place));
    drag(harness, from, to);
    let dropped = mark(watcher, &mut readings);
    // Drawn there at once, in its zone
    assert!(centre(harness, "wanderer-2, zone-1").distance(to) < 1.0, "{:?}", elements(harness));
    click(harness, "Figer l'affichage");

    // The readings show it there, the same agent in the same zone, within a few readings; come by a jump, not by its
    // steps (0.01 per turn of 50 ms) from where the reading before showed it
    let landed = |readings: &[WanderersReading]| {
        let seen: Vec<(usize, u64, Place)> = readings.iter().enumerate().filter_map(|(index, reading)| Some((index, reading.reading.at_ms, found(reading, "wanderer-2")?))).collect();
        seen.windows(2).find_map(|pair| {
            let [(_, before_at, (_, _, (xb, yb))), (index, at, (zone, landed_id, (x, y)))] = pair else { return None };
            let there = zone == "zone-1" && ((x - place.0).powi(2) + (y - place.1).powi(2)).sqrt() <= 0.05;
            let jumped = ((x - xb).powi(2) + (y - yb).powi(2)).sqrt() > 0.01 * (at.saturating_sub(*before_at) as f64 / 50.0 + 2.0);
            (there && jumped).then(|| (*index, *at, landed_id.clone()))
        })
    };
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && landed(&readings).is_none() {
        harness.run_steps(1);
        readings.extend(watcher.next(Duration::from_millis(100)));
    }
    let (index, landed_at, landed_id) = landed(&readings).unwrap_or_else(|| panic!("wanderer-2 never jumped to {place:?} in zone-1"));
    let landed_after = begun((index + 1).saturating_sub(dropped));
    assert!(landed_after <= WITHIN_READINGS, "shown there after {landed_after} readings");
    assert_eq!(landed_id, id);

    // Then it walks on from there: a step (0.01) per turn of 50 ms at most
    let walked = |readings: &[WanderersReading]| {
        readings.iter().find_map(|reading| {
            let (_, _, place) = found(reading, "wanderer-2").filter(|(zone, _, _)| zone == "zone-1" && reading.reading.at_ms >= landed_at + 150)?;
            Some((reading.reading.at_ms, place))
        })
    };
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && walked(&readings).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (walked_at, (x2, y2)) = walked(&readings).expect("wanderer-2 in zone-1, three turns after it landed");
    // Six turns more: a reading is dated when it starts, and a loaded machine reads the place up to 300 ms later
    let steps = walked_at.saturating_sub(landed_at) as f64 / 50.0 + 6.0;
    let distance = ((x2 - place.0).powi(2) + (y2 - place.1).powi(2)).sqrt();
    assert!(distance <= 0.05 + 0.01 * steps, "from {place:?} at {landed_at} ms to ({x2}, {y2}) at {walked_at} ms");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_wanderer_dropped_at_a_point_of_its_own_zone_jumps_there_and_walks_on_from_there() {
    let folder = folder("cam-wanderers-stay");
    let host = Host::start(&folder, &["wanderers-stay"]);
    let config = ReaderConfig { namespace: "wanderers-stay".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-stay", Some(config));
    assert!(draw_until(&mut harness, |harness| names(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    drop_in_its_own_zone(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_that_only_reads_a_wanderer_dropped_in_its_own_zone_is_sent_its_place_still_over_zenoh() {
    // The program listens on 127.0.0.1:17494; a network reads by default, and the place of a wanderer is a message, not
    // an action of the channel
    let folder = folder("cam-wanderers-zenoh-stay");
    let host = Host::start(&folder, &["wanderers-zenoh-stay", "zenoh", "17494"]);
    let url = "zenoh://127.0.0.1:17494/wanderers-zenoh-stay";
    let watcher = Reader::spawn_with(ReaderConfig { period: PERIOD, timeout: Duration::from_secs(2), ..ReaderConfig::of_text(url) }, WanderersSurvey::default());
    let mut harness = window(url, None);
    assert!(draw_until(&mut harness, |harness| says(harness, "Zenoh · tcp/127.0.0.1:17494") && names(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    click(&mut harness, "zone-1, 3 agents");
    assert!(draw_until(&mut harness, |harness| says(harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).")), "{:?}", elements(&harness));
    drop_in_its_own_zone(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

/// Draw the window, the pointer where it is, and keep each place of an agent named so that the watcher reads, with when
/// it was read, until those places say what is waited for, at most the patience.
fn watch_until(harness: &mut Harness<'_, WanderersApp>, watcher: &Reader<WanderersSurvey>, name: &str, done: impl Fn(&[(Instant, (f64, f64))]) -> bool) -> Vec<(Instant, (f64, f64))> {
    let mut seen = Vec::new();
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && !done(&seen) {
        harness.run_steps(1);
        seen.extend(std::iter::from_fn(|| watcher.next(Duration::ZERO)).filter_map(|reading| Some((Instant::now(), found(&reading, name)?.2))));
        std::thread::sleep(Duration::from_millis(20));
    }
    seen
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_wanderer_under_the_pointer_stands_still_and_walks_on_half_a_second_after_the_pointer_left() {
    let folder = folder("cam-wanderers-hold");
    let host = Host::start(&folder, &["wanderers-hold"]);
    let config = ReaderConfig { namespace: "wanderers-hold".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-hold", Some(config));
    assert!(draw_until(&mut harness, |harness| names(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));

    // The pointer on it: past the readings begun before, it stands where the pointer found it, five readings in a row
    // (a slow machine takes a few readings to hold it)
    assert!(draw_until(&mut harness, |harness| stands_apart(harness, "wanderer-2, zone-1")), "{:?}", elements(&harness));
    harness.hover_at(centre(&harness, "wanderer-2, zone-1"));
    while watcher.next(Duration::ZERO).is_some() {}
    let last_five = |seen: &[(Instant, (f64, f64))]| -> Vec<(f64, f64)> { seen.iter().rev().take(5).map(|(_, place)| *place).collect() };
    let seen = watch_until(&mut harness, &watcher, "wanderer-2", |seen| {
        let still = last_five(seen);
        still.len() == 5 && still.iter().all(|place| place == &still[0])
    });
    let still = last_five(&seen);
    let places: Vec<(f64, f64)> = seen.iter().map(|(_, place)| *place).collect();
    assert!(still.len() == 5 && still.iter().all(|place| place == &still[0]), "{places:?}");

    // The pointer gone, out of the map: it walks on, not before a few turns
    harness.hover_at(Pos2::new(5.0, 5.0));
    let left = Instant::now();
    let walked_on = |seen: &[(Instant, (f64, f64))]| seen.iter().any(|(_, place)| place != &still[0]);
    let seen = watch_until(&mut harness, &watcher, "wanderer-2", walked_on);
    let walked = seen.iter().find(|(_, place)| place != &still[0]).map(|(at, _)| at.duration_since(left)).expect("wanderer-2 never walked on");
    assert!(walked >= Duration::from_millis(250), "{walked:?}");

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_wanderer_told_once_to_hold_stands_at_the_place_half_a_second_then_walks_on() {
    let folder = folder("cam-wanderers-lease");
    let host = Host::start(&folder, &["wanderers-lease"]);
    let config = ReaderConfig { namespace: "wanderers-lease".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config, WanderersSurvey::default());
    let mut client = client(&folder, "wanderers-lease");
    let zone_1 = zone_id(&client, "zone-1");
    let deadline = Instant::now() + PATIENCE;
    let id = std::iter::from_fn(|| (Instant::now() < deadline).then(|| watcher.next(Duration::from_secs(1)))).flatten().take(20).find_map(|reading| Some(found(&reading, "wanderer-2")?.1)).expect("wanderer-2 never read");

    // A single message: the readings made after it show it at the place for half a second, less a reading or two, each
    // dated when it was made, then elsewhere
    while watcher.next(Duration::ZERO).is_some() {}
    let place = (0.25, 0.75);
    client.send(&zone_1, &id, &hold_message(place)).unwrap();
    let mut seen = Vec::new();
    let went_on = |seen: &[(u64, (f64, f64))]| {
        let first = seen.iter().position(|(_, at)| *at == place);
        first.is_some_and(|first| seen[first..].iter().any(|(_, at)| *at != place))
    };
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && !went_on(&seen) {
        seen.extend(watcher.next(Duration::from_millis(100)).and_then(|reading| Some((reading.reading.at_ms, found(&reading, "wanderer-2")?.2))));
    }
    // At the place over half a second less the two gaps between readings around it and 100 ms: on several readings when
    // the machine reads often, on a single one when it reads less often than that
    let (Some(first), Some(last)) = (seen.iter().position(|(_, at)| *at == place), seen.iter().rposition(|(_, at)| *at == place)) else {
        panic!("never at the place: {seen:?}");
    };
    let made: Vec<u64> = seen.iter().map(|(made, _)| *made).collect();
    let before = if first > 0 { made[first] - made[first - 1] } else { 0 };
    let after = made.get(last + 1).map_or(0, |next| next - made[last]);
    assert!(made[last] - made[first] >= 500u64.saturating_sub(before + after + 100), "{seen:?}");
    assert!(seen.last().is_some_and(|(_, at)| *at != place), "{seen:?}");

    drop(client);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

/// A client of the test in the namespace of a host, every environment found.
fn client(folder: &Path, namespace: &str) -> AdminClient {
    let network = Network::Machine { local_dir: Some(folder.to_path_buf()) };
    let mut client = AdminClient::join(ClientConfig { namespace: namespace.into(), name: "test".into(), network, ..ClientConfig::default() }).unwrap();
    client.discover(Duration::from_millis(50), Duration::from_secs(2));
    client
}

/// The id of the environment named so.
fn zone_id(client: &AdminClient, name: &str) -> String {
    client.environments().into_iter().find(|info| info.name == name).unwrap_or_else(|| panic!("no « {name} »")).id
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn with_the_walls_open_a_wanderer_crosses_an_inner_side_and_an_outer_side_stays_a_wall() {
    let folder = folder("cam-wanderers-walls");
    let host = Host::start(&folder, &["wanderers-walls"]);
    let config = ReaderConfig { namespace: "wanderers-walls".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config, WanderersSurvey::default());
    let mut client = client(&folder, "wanderers-walls");
    let zone_1 = zone_id(&client, "zone-1");
    // Each a step from a side, heading to it: right and down give onto zone-2 and zone-3, left onto nothing; the last
    // one has its walls closed
    let added = [
        ("crosser", json!({"x": 0.995, "y": 0.5, "heading": 0.0, "walls": "open"})),
        ("faller", json!({"x": 0.5, "y": 0.995, "heading": std::f64::consts::FRAC_PI_2, "walls": "open"})),
        ("outer", json!({"x": 0.005, "y": 0.5, "heading": std::f64::consts::PI, "walls": "open"})),
        ("closed", json!({"x": 0.995, "y": 0.3, "heading": 0.0})),
    ];
    let mut ids = Vec::new();
    for (name, state) in &added {
        let answer = client.ask(&zone_1, &request::add("Wanderer", name, Some(state)), Duration::from_secs(2)).unwrap();
        ids.push(answer["id"].as_str().unwrap_or_else(|| panic!("{answer}")).to_string());
    }
    // Read until the two have gone on and their walls with them, and the two others were seen five times
    let sightings = |readings: &[WanderersReading], name: &str| -> Vec<Place> { readings.iter().filter_map(|reading| found(reading, name)).collect() };
    let walls_in = |readings: &[WanderersReading], zone: &str, id: &str| {
        readings.iter().rev().find_map(|reading| {
            let environment = reading.reading.environments.iter().find(|environment| environment.info.name == zone)?;
            reading.walls.get(&(environment.info.id.clone(), id.to_string())).copied()
        })
    };
    let shown = |readings: &[WanderersReading]| {
        [("crosser", "zone-2", &ids[0]), ("faller", "zone-3", &ids[1])].into_iter().all(|(name, zone, id)| {
            let came = sightings(readings, name).iter().any(|(seen_in, _, _)| seen_in == zone);
            came && walls_in(readings, zone, id).is_some()
        }) && ["outer", "closed"].into_iter().all(|name| sightings(readings, name).len() >= 5)
    };
    let mut readings: Vec<WanderersReading> = Vec::new();
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && !shown(&readings) {
        readings.extend(watcher.next(Duration::from_millis(100)));
    }
    let sightings = |name: &str| sightings(&readings, name);
    // Gone on into the next zone, on the facing side, the same id, its walls with it
    for (name, zone, id) in [("crosser", "zone-2", &ids[0]), ("faller", "zone-3", &ids[1])] {
        let (_, came_id, (x, y)) = sightings(name).into_iter().find(|(seen_in, _, _)| seen_in == zone).unwrap_or_else(|| panic!("{name} never in {zone}: {:?}", sightings(name)));
        assert_eq!(&came_id, id);
        let (along, across) = if name == "crosser" { (x, y) } else { (y, x) };
        assert!(along < 0.1 && (across - 0.5).abs() < 0.05, "{name} came in {zone} at ({x}, {y})");
        assert_eq!(walls_in(&readings, zone, id), Some(true), "{name}");
    }
    // An outer side, and an inner one with the walls closed, send it back
    for name in ["outer", "closed"] {
        let seen = sightings(name);
        assert!(seen.len() >= 5 && seen.iter().all(|(zone, _, _)| zone == "zone-1"), "{name}: {seen:?}");
    }

    drop(client);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 5 wanderers", "zone-2: 4 wanderers", "zone-3: 4 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
}

/// Tick the box that lifts the walls, then follow the readings of the watcher until every wanderer says its walls are
/// open, at most the patience.
fn lift_the_walls(harness: &mut Harness<'_, WanderersApp>, watcher: &Reader<WanderersSurvey>) {
    click(harness, "Lever les murs");
    let all_open = |reading: &WanderersReading| reading.walls.len() == 12 && reading.walls.values().all(|open| *open);
    let deadline = Instant::now() + PATIENCE;
    let mut last = None;
    while Instant::now() < deadline && !last.as_ref().is_some_and(all_open) {
        harness.run_steps(1);
        last = watcher.next(Duration::from_millis(100)).or(last);
    }
    assert!(last.as_ref().is_some_and(all_open), "{:?}", last.map(|reading| reading.walls));
}

/// What the host said at the end: four zones, none refused, none lost, and twelve wanderers between them: a stop
/// settles every move under way, and a wanderer whose start was never proved to the zone it left counts there apart.
fn none_refused_none_lost_silently(output: &str) {
    let zones: Vec<&str> = output.lines().filter(|line| line.starts_with("zone-")).collect();
    assert_eq!(zones.len(), 4, "{output}");
    assert!(zones.iter().all(|line| line.contains("rejected 0 lost 0, failed ")), "{output}");
    let wanderers: usize = zones.iter().filter_map(|line| line.split_whitespace().nth(1)?.parse::<usize>().ok()).sum();
    let unconfirmed: usize = zones.iter().filter_map(|line| line.rsplit(' ').next()?.parse::<usize>().ok()).sum();
    assert_eq!(wanderers + unconfirmed, 12, "{output}");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn the_box_lifts_the_walls_of_every_wanderer() {
    let folder = folder("cam-wanderers-lift");
    let host = Host::start(&folder, &["wanderers-lift"]);
    let config = ReaderConfig { namespace: "wanderers-lift".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-lift", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-12, zone-4") && says(harness, "Lever les murs")), "{:?}", elements(&harness));
    lift_the_walls(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    none_refused_none_lost_silently(&host.stop());
}

/// The scenario of the example, beside the program: three zones of two wanderers, their walls open.
fn three_zones() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("../three-zones.json")
}

/// The zones of the namespace and the agents of each with their state, by name, as a client reads them.
/// The names of the wanderers alive in the namespace, sorted, read zone by zone until they are those expected, at most
/// the patience: while they cross, a wanderer on its way between two reads is counted by none, or by two.
fn names_until(client: &mut AdminClient, expected: &[String]) -> Vec<String> {
    let deadline = Instant::now() + PATIENCE;
    loop {
        let mut names = Vec::new();
        for info in client.environments() {
            let rows = client.ask(&info.id, &request::agents(), Duration::from_secs(2)).unwrap();
            names.extend(rows["agents"].as_array().unwrap().iter().filter(|row| row["state"] == "alive").map(|row| row["name"].as_str().unwrap().to_string()));
        }
        names.sort();
        if names == expected || Instant::now() > deadline {
            return names;
        }
        std::thread::sleep(Duration::from_millis(50));
    }
}

fn zones_and_states(client: &mut AdminClient) -> Vec<(String, Vec<(String, serde_json::Value)>)> {
    let mut zones: Vec<(String, Vec<(String, serde_json::Value)>)> = Vec::new();
    for info in client.environments() {
        let rows = client.ask(&info.id, &request::agents(), Duration::from_secs(2)).unwrap();
        let mut agents = Vec::new();
        for row in rows["agents"].as_array().unwrap() {
            let agent = client.ask(&info.id, &request::agent(row["id"].as_str().unwrap()), Duration::from_secs(2)).unwrap();
            agents.push((agent["name"].as_str().unwrap().to_string(), agent["saved_state"].clone()));
        }
        agents.sort_by(|left, right| left.0.cmp(&right.0));
        zones.push((info.name, agents));
    }
    zones.sort_by(|left, right| left.0.cmp(&right.0));
    zones
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn the_host_starts_from_a_scenario_file_with_its_zones_and_its_wanderers_in_place() {
    let folder = folder("cam-wanderers-start");
    let file = three_zones();
    let started = Instant::now();
    let host = Host::start(&folder, &["--scenario", file.to_str().unwrap(), "wanderers-start"]);
    let mut client = client(&folder, "wanderers-start");
    let zones = zones_and_states(&mut client);
    // The zones walk from before "ready": a step (0.01) per turn of 50 ms at most since the host was started, six more
    let steps = started.elapsed().as_millis() as f64 / 50.0 + 6.0;
    let scenario: serde_json::Value = serde_json::from_str(&std::fs::read_to_string(&file).unwrap()).unwrap();
    let names: Vec<&str> = zones.iter().map(|(name, _)| name.as_str()).collect();
    assert_eq!(names, ["zone-1", "zone-2", "zone-3"]);
    for ((zone, agents), saved) in zones.iter().zip(scenario["environments"].as_array().unwrap()) {
        let expected: Vec<&serde_json::Value> = saved["agents"].as_array().unwrap().iter().collect();
        assert_eq!(agents.len(), expected.len(), "{zone}: {agents:?}");
        for ((name, state), expected) in agents.iter().zip(expected) {
            assert_eq!(name, expected["name"].as_str().unwrap());
            // Near where the file put it, its walls as the file says
            let (x, y) = (state["x"].as_f64().unwrap(), state["y"].as_f64().unwrap());
            let (saved_x, saved_y) = (expected["saved_state"]["x"].as_f64().unwrap(), expected["saved_state"]["y"].as_f64().unwrap());
            let distance = ((x - saved_x).powi(2) + (y - saved_y).powi(2)).sqrt();
            assert!(distance <= 0.01 * steps, "{name} at ({x}, {y}), saved at ({saved_x}, {saved_y}), {steps} steps");
            assert_eq!(state["walls"], "open", "{name}");
        }
    }

    drop(client);
    let output = host.stop();
    assert!(!output.contains("zone-4"), "{output}");
    let wanderers: usize = output.lines().filter(|line| line.starts_with("zone-")).filter_map(|line| line.split_whitespace().nth(1)?.parse::<usize>().ok()).sum();
    assert_eq!(wanderers, 6, "{output}");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn with_five_zones_the_walls_open_onto_the_zones_beside_as_the_window_draws_them() {
    // Drawn three by two: zone-1, zone-2, zone-3 above, zone-4 and zone-5 below, an empty cell at the bottom right
    let folder = folder("cam-wanderers-five");
    let wanderer = |name: &str, x: f64, y: f64, heading: f64| json!({"name": name, "type": "Wanderer", "saved_state": {"x": x, "y": y, "heading": heading, "walls": "open"}});
    let zone = |name: &str, agents: Vec<serde_json::Value>| json!({"name": name, "agents": agents});
    let scenario = json!({"cam-scenario": 1, "environments": [
        zone("zone-1", vec![]),
        // Its right side gives onto zone-3
        zone("zone-2", vec![wanderer("crosser", 0.995, 0.5, 0.0)]),
        // Its bottom side gives onto nothing
        zone("zone-3", vec![wanderer("faller", 0.5, 0.995, std::f64::consts::FRAC_PI_2)]),
        zone("zone-4", vec![]),
        // Its right side gives onto the empty cell
        zone("zone-5", vec![wanderer("stayer", 0.995, 0.5, 0.0)]),
    ]});
    let file = folder.join("five-zones.json");
    std::fs::write(&file, serde_json::to_string_pretty(&scenario).unwrap()).unwrap();
    let host = Host::start(&folder, &["--scenario", file.to_str().unwrap(), "wanderers-five"]);
    let config = ReaderConfig { namespace: "wanderers-five".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config, WanderersSurvey::default());
    // Read until the crosser has gone on and the two others were seen five times
    let sightings = |readings: &[WanderersReading], name: &str| -> Vec<Place> { readings.iter().filter_map(|reading| found(reading, name)).collect() };
    let shown = |readings: &[WanderersReading]| {
        let came = sightings(readings, "crosser").iter().any(|(zone, _, _)| zone == "zone-3");
        came && ["faller", "stayer"].into_iter().all(|name| sightings(readings, name).len() >= 5)
    };
    let mut readings: Vec<WanderersReading> = Vec::new();
    let deadline = Instant::now() + PATIENCE;
    while Instant::now() < deadline && !shown(&readings) {
        readings.extend(watcher.next(Duration::from_millis(100)));
    }
    let sightings = |name: &str| sightings(&readings, name);
    let (_, _, (x, y)) = sightings("crosser").into_iter().find(|(zone, _, _)| zone == "zone-3").unwrap_or_else(|| panic!("crosser never in zone-3: {:?}", sightings("crosser")));
    assert!(x < 0.1 && (y - 0.5).abs() < 0.05, "crosser came in zone-3 at ({x}, {y})");
    for (name, home) in [("faller", "zone-3"), ("stayer", "zone-5")] {
        let seen = sightings(name);
        assert!(seen.len() >= 5 && seen.iter().all(|(zone, _, _)| zone == home), "{name}: {seen:?}");
    }

    drop(watcher);
    let output = host.stop();
    let zones: Vec<&str> = output.lines().filter(|line| line.starts_with("zone-")).collect();
    assert_eq!(zones.len(), 5, "{output}");
    assert!(zones.iter().all(|line| line.contains("rejected 0 lost 0, failed ")), "{output}");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_bad_scenario_file_stops_the_host_with_its_reason_before_any_environment() {
    let folder = folder("cam-wanderers-bad");
    let write = |name: &str, text: &str| {
        let file = folder.join(name);
        std::fs::write(&file, text).unwrap();
        file
    };
    let missing = folder.join("missing.json");
    let cases = [
        (missing.clone(), format!("cannot read the scenario {}", missing.display())),
        (write("text.json", "not json"), "is not a scenario".to_string()),
        (write("version.json", r#"{"cam-scenario": 2, "environments": []}"#), "version 2 unknown, this program reads version 1".to_string()),
        (write("type.json", r#"{"cam-scenario": 1, "environments": [{"name": "zone-1", "agents": [{"name": "s", "type": "Sensor"}]}]}"#), "unknown agent type Sensor".to_string()),
        (write("twice.json", r#"{"cam-scenario": 1, "environments": [{"name": "zone-1", "agents": []}, {"name": "zone-1", "agents": []}]}"#), "two environments named zone-1".to_string()),
    ];
    for (file, reason) in cases {
        let output = Process::new(wanderers_host()).args(["--scenario", file.to_str().unwrap(), "wanderers-bad"]).env("CAM_LOCAL_DIR", &*folder).stdin(Stdio::null()).output().unwrap();
        let (stdout, stderr) = (String::from_utf8_lossy(&output.stdout), String::from_utf8_lossy(&output.stderr));
        assert_eq!(output.status.code(), Some(2), "{file:?}: {stdout} {stderr}");
        assert!(stderr.contains(&reason), "{file:?}: {stderr}");
        assert!(!stdout.contains("ready"), "{file:?}: {stdout}");
    }
}

/// The file of the scenario written in its field, over what it held.
fn file_named(harness: &mut Harness<'_, WanderersApp>, path: &Path) {
    harness.get_by_role_and_label(Role::TextInput, "Fichier du scénario").focus();
    harness.run_steps(1);
    harness.key_press_modifiers(Modifiers::COMMAND, Key::A);
    harness.get_by_role_and_label(Role::TextInput, "Fichier du scénario").type_text(&path.display().to_string());
    harness.run_steps(2);
}

/// Save the namespace to a file from the window, until the banner says it.
fn save_to(harness: &mut Harness<'_, WanderersApp>, path: &Path) {
    file_named(harness, path);
    click(harness, "Enregistrer");
    let said = format!("Scénario enregistré : 12 agents dans 4 zones, {}.", path.display());
    assert!(draw_until(harness, |harness| says(harness, &said)), "{:?}", elements(harness));
}

/// Load a file from the window, confirmed, until the banner says it.
fn load_from(harness: &mut Harness<'_, WanderersApp>, path: &Path) {
    file_named(harness, path);
    click(harness, "Charger…");
    assert!(draw_until(harness, |harness| says(harness, "Remplacer les agents de 4 zones ?")), "{:?}", elements(harness));
    click(harness, "Remplacer");
    assert!(draw_until(harness, |harness| says(harness, "Scénario chargé : 12 agents dans 4 zones.")), "{:?}", elements(harness));
}

/// The names of the wanderers of a file, sorted.
fn names_in(scenario: &Scenario) -> Vec<String> {
    let mut names: Vec<String> = scenario.environments.iter().flat_map(|environment| environment.agents.iter().map(|agent| agent.name.clone())).collect();
    names.sort();
    names
}

/// True when the window says each of the four zones paused, or each running.
fn zones_said_paused(harness: &Harness<'_, WanderersApp>, paused: bool) -> bool {
    (1..=4).all(|zone| elements(harness).iter().any(|(said, _)| said.starts_with(&format!("zone-{zone}, ")) && said.ends_with("en pause") == paused))
}

/// True for each zone of the namespace when it is paused, by name.
fn paused(client: &mut AdminClient) -> Vec<(String, bool)> {
    let mut zones: Vec<(String, bool)> = client
        .environments()
        .into_iter()
        .map(|info| {
            let answer = client.ask(&info.id, &request::environment(), Duration::from_secs(2)).unwrap();
            (info.name, answer["paused"] == true)
        })
        .collect();
    zones.sort();
    zones
}

/// True when the map draws a zone of this name.
fn drawn(harness: &Harness<'_, WanderersApp>, zone: &str) -> bool {
    elements(harness).iter().any(|(said, _)| said.starts_with(&format!("{zone}, ")))
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_zone_added_from_the_window_opens_onto_its_neighbours_stopped_it_leaves_the_map_and_a_load_creates_it_again() {
    let folder = folder("cam-wanderers-zones");
    let host = Host::start(&folder, &["wanderers-zones"]);
    let config = || ReaderConfig { namespace: "wanderers-zones".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let mut harness = window("wanderers-zones", Some(config()));
    let watcher = Reader::spawn_with(config(), WanderersSurvey::default());
    assert!(draw_until(&mut harness, |harness| drawn(harness, "zone-4")), "{:?}", elements(&harness));

    // zone-5, made by the program, drawn three by two: under zone-2, beside zone-4
    click(&mut harness, "Ajouter une zone");
    assert!(draw_until(&mut harness, |harness| says(harness, "Créé : « zone-5 ».") && drawn(harness, "zone-5")), "{:?}", elements(&harness));
    // A wanderer of zone-2, its walls open, goes down into it with its id; then its walls closed, it stays there
    let mut client = client(&folder, "wanderers-zones");
    let state = json!({"x": 0.5, "y": 0.995, "heading": std::f64::consts::FRAC_PI_2, "walls": "open"});
    let answer = client.ask(&zone_id(&client, "zone-2"), &request::add("Wanderer", "faller", Some(&state)), Duration::from_secs(2)).unwrap();
    let id = answer["id"].as_str().unwrap_or_else(|| panic!("{answer}")).to_string();
    let deadline = Instant::now() + PATIENCE;
    let zone_5 = loop {
        assert!(Instant::now() < deadline, "faller never in zone-5");
        let Some(reading) = watcher.next(Duration::from_millis(100)) else { continue };
        if let Some((zone, came_id, _)) = found(&reading, "faller")
            && zone == "zone-5"
        {
            assert_eq!(came_id, id);
            break reading.reading.environments.iter().find(|environment| environment.info.name == "zone-5").unwrap().info.id.clone();
        }
    };
    client.send(&zone_5, &id, &walls_message(false)).unwrap();

    // Stopped once confirmed: it leaves the map. Its panel moves until it lists the faller and both its buttons act (a
    // reason drawn between them goes once the zone tells its types): frozen then, around the click
    assert!(draw_until(&mut harness, |harness| says(harness, "faller, zone-5")), "{:?}", elements(&harness));
    let label = elements(&harness).into_iter().map(|(said, _)| said).find(|said| said.starts_with("zone-5, ")).unwrap();
    click(&mut harness, &label);
    assert!(draw_until(&mut harness, |harness| enabled(harness, "Ajouter un errant") && enabled(harness, "Arrêter la zone…")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");
    click(&mut harness, "Arrêter la zone…");
    assert!(draw_until(&mut harness, |harness| says(harness, "« zone-5 » s'arrête avec ses agents (")), "{:?}", elements(&harness));
    click(&mut harness, "Arrêter");
    click(&mut harness, "Figer l'affichage");
    assert!(draw_until(&mut harness, |harness| says(harness, "Arrêté : zone-5.") && !drawn(harness, "zone-5")), "{:?}", elements(&harness));

    // A load that names it creates it again, then fills it
    let wanderer = |name: &str| json!({"name": name, "type": "Wanderer", "saved_state": {"x": 0.5, "y": 0.5, "heading": 0.0}});
    let scenario = json!({"cam-scenario": 1, "environments": [{"name": "zone-4", "agents": [wanderer("keeper")]}, {"name": "zone-5", "agents": [wanderer("back")]}]});
    let file = folder.join("zones.json");
    std::fs::write(&file, serde_json::to_string_pretty(&scenario).unwrap()).unwrap();
    file_named(&mut harness, &file);
    click(&mut harness, "Charger…");
    assert!(draw_until(&mut harness, |harness| says(harness, "« zone-5 » n'existe pas ici : elle est créée d'abord, avec 1 agent.")), "{:?}", elements(&harness));
    click(&mut harness, "Remplacer");
    assert!(draw_until(&mut harness, |harness| says(harness, "Scénario chargé : 2 agents dans 2 zones. Zone créée : « zone-5 ».")), "{:?}", elements(&harness));
    assert!(draw_until(&mut harness, |harness| says(harness, "back, zone-5") && says(harness, "keeper, zone-4")), "{:?}", elements(&harness));

    drop(client);
    drop(watcher);
    let output = host.stop();
    // The four zones, zone-5 stopped, and zone-5 made again
    let zones: Vec<&str> = output.lines().filter(|line| line.starts_with("zone-")).collect();
    assert_eq!(zones.len(), 6, "{output}");
    assert_eq!(zones.iter().filter(|line| line.starts_with("zone-5: ")).count(), 2, "{output}");
    assert!(zones.iter().all(|line| line.contains("rejected 0 lost 0, failed ")), "{output}");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_pause_made_by_another_client_and_its_end_show_at_the_next_reading() {
    let folder = folder("cam-wanderers-paused");
    let host = Host::start(&folder, &["wanderers-paused"]);
    let config = ReaderConfig { namespace: "wanderers-paused".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    // A reader of the test counts the readings, as the window makes them
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-paused", Some(config));
    assert!(draw_until(&mut harness, |harness| zones_said_paused(harness, false)), "{:?}", elements(&harness));
    let mut client = client(&folder, "wanderers-paused");
    let ids: Vec<String> = client.environments().into_iter().map(|info| info.id).collect();
    for id in &ids {
        client.ask(id, &request::pause(), Duration::from_secs(2)).unwrap();
    }
    assert!(draw_until(&mut harness, |harness| zones_said_paused(harness, true)), "{:?}", elements(&harness));
    // Resumed just after the window said them paused: a saving that begins now decides on what it reads next, so
    // that reading says them running (not what was read up to a second before)
    for id in &ids {
        client.ask(id, &request::resume(), Duration::from_secs(2)).unwrap();
    }
    let mut readings = Vec::new();
    let resumed = mark(&watcher, &mut readings);
    assert!(draw_until(&mut harness, |harness| zones_said_paused(harness, false)), "{:?}", elements(&harness));
    let said_after = begun(mark(&watcher, &mut readings) - resumed);
    assert!(said_after <= WITHIN_READINGS, "said running after {said_after} readings");

    drop(client);
    drop(watcher);
    drop(harness);
    none_refused_none_lost_silently(&host.stop());
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn with_the_walls_open_ten_saves_in_a_row_write_every_wanderer_once_and_let_the_zones_run_again() {
    let folder = folder("cam-wanderers-save");
    let host = Host::start(&folder, &["wanderers-save"]);
    let config = ReaderConfig { namespace: "wanderers-save".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-save", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-12, zone-4") && says(harness, "Enregistrer")), "{:?}", elements(&harness));
    lift_the_walls(&mut harness, &watcher);
    let mut every = (1..=12).map(|wanderer| format!("wanderer-{wanderer}")).collect::<Vec<_>>();
    every.sort();
    for save in 1..=10 {
        let path = folder.join(format!("save-{save}.json"));
        save_to(&mut harness, &path);
        let scenario = Scenario::read(&path).unwrap();
        assert_eq!(names_in(&scenario), every, "save {save}");
        assert!(scenario.environments.iter().flat_map(|environment| &environment.agents).all(|agent| agent.saved_state.as_ref().is_some_and(|state| state["walls"] == "open")), "save {save}");
    }
    let mut client = client(&folder, "wanderers-save");
    assert!(paused(&mut client).iter().all(|(_, paused)| !paused), "{:?}", paused(&mut client));

    drop(client);
    drop(harness);
    drop(watcher);
    none_refused_none_lost_silently(&host.stop());
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam)"]
fn a_load_puts_back_the_wanderers_of_the_file_and_leaves_paused_the_zones_it_did_not_pause() {
    let folder = folder("cam-wanderers-load");
    let host = Host::start(&folder, &["wanderers-load"]);
    let config = ReaderConfig { namespace: "wanderers-load".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), WanderersSurvey::default());
    let mut harness = window("wanderers-load", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-12, zone-4") && says(harness, "Enregistrer")), "{:?}", elements(&harness));
    lift_the_walls(&mut harness, &watcher);
    let saved = folder.join("saved.json");
    save_to(&mut harness, &saved);
    let scenario = Scenario::read(&saved).unwrap();

    // Played on: a wanderer added, the others walk on and cross
    let mut client = client(&folder, "wanderers-load");
    let zone_1 = zone_id(&client, "zone-1");
    let added = client.ask(&zone_1, &request::add("Wanderer", "extra", None), Duration::from_secs(2)).unwrap();
    assert!(added.get("error").is_none(), "{added}");
    std::thread::sleep(Duration::from_secs(1));

    // Loaded while the zones run: the wanderers of the file once each, the one added gone, every zone running again
    load_from(&mut harness, &saved);
    assert_eq!(names_until(&mut client, &names_in(&scenario)), names_in(&scenario));
    assert!(paused(&mut client).iter().all(|(_, paused)| !paused), "{:?}", paused(&mut client));

    // Loaded where the zones are paused: the window pauses none, lets none run, and each wanderer is at its place
    let ids: Vec<String> = client.environments().into_iter().map(|info| info.id).collect();
    for id in &ids {
        client.ask(id, &request::pause(), Duration::from_secs(2)).unwrap();
    }
    assert!(draw_until(&mut harness, |harness| zones_said_paused(harness, true)), "{:?}", elements(&harness));
    let other = folder.join("paused.json");
    save_to(&mut harness, &other);
    load_from(&mut harness, &saved);
    assert!(paused(&mut client).iter().all(|(_, paused)| *paused), "{:?}", paused(&mut client));
    let zones = zones_and_states(&mut client);
    for environment in &scenario.environments {
        let (_, agents) = zones.iter().find(|(name, _)| name == &environment.name).unwrap();
        let mut expected: Vec<&cam_wanderers::scenario::SavedAgent> = environment.agents.iter().collect();
        expected.sort_by(|left, right| left.name.cmp(&right.name));
        assert_eq!(agents.iter().map(|(name, _)| name.as_str()).collect::<Vec<_>>(), expected.iter().map(|agent| agent.name.as_str()).collect::<Vec<_>>(), "{}", environment.name);
        for ((name, state), agent) in agents.iter().zip(expected) {
            let saved_state = agent.saved_state.as_ref().unwrap();
            for key in ["x", "y"] {
                assert!((state[key].as_f64().unwrap() - saved_state[key].as_f64().unwrap()).abs() < 1e-9, "{name}: {state} saved {saved_state}");
            }
            assert_eq!(state["walls"], "open", "{name}");
        }
    }
    for id in &ids {
        client.ask(id, &request::resume(), Duration::from_secs(2)).unwrap();
    }

    drop(client);
    drop(harness);
    drop(watcher);
    none_refused_none_lost_silently(&host.stop());
}

#[test]
#[ignore = "needs the example Wanderers: CAM_WANDERERS_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_that_only_reads_the_box_lifts_the_walls_still_over_zenoh() {
    // The program listens on 127.0.0.1:17495; the walls are messages, not actions of the channel
    let folder = folder("cam-wanderers-zenoh-lift");
    let host = Host::start(&folder, &["wanderers-zenoh-lift", "zenoh", "17495"]);
    let url = "zenoh://127.0.0.1:17495/wanderers-zenoh-lift";
    let watcher = Reader::spawn_with(ReaderConfig { period: PERIOD, timeout: Duration::from_secs(2), ..ReaderConfig::of_text(url) }, WanderersSurvey::default());
    let mut harness = window(url, None);
    assert!(draw_until(&mut harness, |harness| says(harness, "Zenoh · tcp/127.0.0.1:17495") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    click(&mut harness, "zone-1, 3 agents");
    assert!(draw_until(&mut harness, |harness| says(harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).")), "{:?}", elements(&harness));
    lift_the_walls(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    none_refused_none_lost_silently(&host.stop());
}
