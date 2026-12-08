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

//! The toy against the example Wanderers, a real C++ program: four zones of three wanderers; a wanderer moved from the
//! keyboard to another zone arrives there with its id and goes on from its place, a wanderer dropped at a point of
//! another zone or of its own lands there and walks on from there, a wanderer added appears; a wanderer under the
//! pointer stands still and walks on once the pointer left, a single hold keeps a wanderer still half a second; with
//! the walls open a wanderer crosses an inner side and an outer side stays a wall, the box lifts the walls of every
//! wanderer; over Zenoh, where a network only reads, a drop on another zone is refused and why, a drop in its own zone
//! sends its place still, the box lifts the walls still. Run by ctest (rust.cam, rust.cam.zenoh), which names the
//! program in CAM_TOY_HOST; ignored by a plain `cargo test`.

use cam_console::app::{Settings, ThemeChoice};
use cam_console::model::Lang;
use cam_console::reader::{Reader, ReaderConfig};
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::network::Network;
use cam_protocol::request;
use cam_toy::app::{PERIOD, ToyApp};
use cam_toy::scene::{HEADER, INSET, ToyReading, ToySurvey, UNPLACED, hold_message};
use eframe::egui::{self, Pos2, Rect};
use egui_kittest::Harness;
use eframe::egui::accesskit::Role;
use egui_kittest::kittest::{NodeT, Queryable};
use serde_json::json;
use std::io::{BufRead, BufReader};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command as Process, Stdio};
use std::time::{Duration, Instant};

/// The example Wanderers that ctest names.
fn toy_host() -> PathBuf {
    std::env::var_os("CAM_TOY_HOST").expect("needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)").into()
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
        let mut child = Process::new(toy_host()).args(arguments).env("CAM_LOCAL_DIR", folder).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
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
fn folder(name: &str) -> PathBuf {
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("{name}-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    folder
}

/// What the window says to a screen reader: the name and the value of each element, and where.
fn elements(harness: &Harness<'_, ToyApp>) -> Vec<(String, Rect)> {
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

fn says(harness: &Harness<'_, ToyApp>, text: &str) -> bool {
    elements(harness).iter().any(|(said, _)| said.contains(text))
}

fn centre(harness: &Harness<'_, ToyApp>, name: &str) -> Pos2 {
    elements(harness).into_iter().find(|(said, _)| said == name).unwrap_or_else(|| panic!("no « {name} »")).1.center()
}

/// Draw the window until it says what the condition wants, at most ten seconds.
fn draw_until(harness: &mut Harness<'_, ToyApp>, condition: impl Fn(&Harness<'_, ToyApp>) -> bool) -> bool {
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline {
        harness.run_steps(1);
        if condition(harness) {
            return true;
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    false
}

fn click(harness: &mut Harness<'_, ToyApp>, name: &str) {
    harness.get_by_label(name).click();
    harness.run_steps(3);
}

/// Drag with the pointer from a place to another, a frame for each step.
fn drag(harness: &mut Harness<'_, ToyApp>, from: Pos2, to: Pos2) {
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
fn point_in(harness: &Harness<'_, ToyApp>, zone: &str, (x, y): (f64, f64)) -> Pos2 {
    let rect = elements(harness).into_iter().find(|(said, _)| said == zone).unwrap_or_else(|| panic!("no « {zone} »")).1;
    let field = Rect::from_min_max(rect.min + egui::vec2(INSET, HEADER), rect.max - egui::vec2(INSET, UNPLACED));
    field.min + egui::vec2(x as f32 * field.width(), y as f32 * field.height())
}

/// Where an agent is: the name of its zone, its id, its place.
type Place = (String, String, (f64, f64));

/// Where an agent named so is in a reading.
fn found(reading: &ToyReading, name: &str) -> Option<Place> {
    reading.reading.environments.iter().find_map(|environment| {
        let agent = environment.agents.as_ref()?.iter().find(|agent| agent.name == name)?;
        let place = reading.positions.get(&(environment.info.id.clone(), agent.id.clone()))?;
        Some((environment.info.name.clone(), agent.id.clone(), *place))
    })
}

fn window(namespace: &str, config: Option<ReaderConfig>) -> Harness<'static, ToyApp> {
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: namespace.into() };
    Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| match config {
        Some(config) => ToyApp::with_reader(cc, settings, config),
        None => ToyApp::from_settings(cc, settings),
    })
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn a_wanderer_moved_to_zone_4_arrives_with_its_id_and_its_place_and_one_is_added_to_zone_2() {
    let folder = folder("cam-toy");
    let host = Host::start(&folder, &["toy-host"]);
    let config = ReaderConfig { namespace: "toy-host".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    // A reader of the test follows the places, as the window reads them
    let watcher = Reader::spawn_with(config.clone(), ToySurvey::default());
    let mut harness = window("toy-host", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));

    // Far enough from where it started that a wanderer starting again from there would be told apart
    let far = |readings: &[ToyReading]| {
        let places: Vec<(f64, f64)> = readings.iter().filter_map(|reading| found(reading, "wanderer-2")).map(|(_, _, place)| place).collect();
        places.first().zip(places.last()).is_some_and(|((x0, y0), (x1, y1))| ((x1 - x0).powi(2) + (y1 - y0).powi(2)).sqrt() > 0.2)
    };
    let mut readings: Vec<ToyReading> = Vec::new();
    let deadline = Instant::now() + Duration::from_secs(10);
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
    harness.get_by_role_and_label(Role::Button, "zone-4").click();
    harness.run_steps(3);
    readings.extend(std::iter::from_fn(|| watcher.next(Duration::from_millis(10))));
    click(&mut harness, "Déplacer");
    let dropped = Instant::now();
    assert!(draw_until(&mut harness, |harness| says(harness, "En route : wanderer-2 de « zone-1 » vers « zone-4 ».")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-2, zone-4")), "{:?}", elements(&harness));
    assert!(dropped.elapsed() < Duration::from_secs(2), "{:?}", dropped.elapsed());

    // The same agent, gone on from its place: at most a step (0.01) per turn of 50 ms since it was last seen in zone-1
    let deadline = Instant::now() + Duration::from_secs(5);
    while Instant::now() < deadline && !readings.last().and_then(|reading| found(reading, "wanderer-2")).is_some_and(|(zone, _, _)| zone == "zone-4") {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let seen: Vec<(u64, Place)> = readings.iter().filter_map(|reading| Some((reading.reading.at_ms, found(reading, "wanderer-2")?))).collect();
    let (left_at, (_, left_id, (x0, y0))) = seen.iter().rfind(|(_, found)| found.0 == "zone-1").cloned().expect("wanderer-2 in zone-1");
    let (came_at, (_, came_id, (x1, y1))) = seen.iter().find(|(_, found)| found.0 == "zone-4").cloned().expect("wanderer-2 in zone-4");
    assert_eq!(left_id, came_id);
    let steps = came_at.saturating_sub(left_at) as f64 / 50.0 + 2.0;
    let distance = ((x1 - x0).powi(2) + (y1 - y0).powi(2)).sqrt();
    assert!(distance <= 0.01 * steps + 0.001, "from ({x0}, {y0}) at {left_at} ms to ({x1}, {y1}) at {came_at} ms");

    // Its own steps from there, not only the observables that travel with it: a reading three turns after it came
    let walked = |readings: &[ToyReading]| {
        readings.iter().find_map(|reading| {
            let place = found(reading, "wanderer-2").filter(|(zone, _, _)| reading.reading.at_ms >= came_at + 150 && zone == "zone-4")?;
            Some((reading.reading.at_ms, place.2))
        })
    };
    let deadline = Instant::now() + Duration::from_secs(5);
    while Instant::now() < deadline && walked(&readings).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (walked_at, (x2, y2)) = walked(&readings).expect("wanderer-2 in zone-4, three turns after it came");
    let steps = walked_at.saturating_sub(left_at) as f64 / 50.0 + 2.0;
    let distance = ((x2 - x0).powi(2) + (y2 - y0).powi(2)).sqrt();
    assert!(distance <= 0.01 * steps + 0.001, "from ({x0}, {y0}) at {left_at} ms to ({x2}, {y2}) at {walked_at} ms");

    // A wanderer added to zone-2, with the name proposed
    click(&mut harness, "zone-2, 3 agents");
    assert!(says(&harness, "wanderer-13"));
    click(&mut harness, "Ajouter un errant");
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-13, zone-2") && says(harness, "Ajouté : wanderer-13 (Wanderer) dans « zone-2 », id ")), "{:?}", elements(&harness));

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 2 wanderers", "zone-2: 4 wanderers", "zone-3: 3 wanderers", "zone-4: 4 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_that_only_reads_a_drop_is_refused_and_why_over_zenoh() {
    // The program listens on 127.0.0.1:17493; a network reads by default (docs/ADMIN.md)
    let folder = folder("cam-toy-zenoh");
    let host = Host::start(&folder, &["toy-zenoh", "zenoh", "17493"]);
    let mut harness = window("zenoh://127.0.0.1:17493/toy-zenoh", None);
    assert!(draw_until(&mut harness, |harness| says(harness, "Zenoh · tcp/127.0.0.1:17493") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), centre(&harness, "zone-4, 3 agents"));
    drag(&mut harness, from, to);
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."), "{:?}", elements(&harness));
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
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn a_wanderer_dropped_at_a_point_of_zone_4_lands_there_and_walks_on_from_there() {
    let folder = folder("cam-toy-land");
    let host = Host::start(&folder, &["toy-land"]);
    let config = ReaderConfig { namespace: "toy-land".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), ToySurvey::default());
    let mut harness = window("toy-land", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));

    // The point dropped at, far from where it walks: in the opposite quarter of zone-4
    let mut readings: Vec<ToyReading> = Vec::new();
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline && readings.last().and_then(|reading| found(reading, "wanderer-2")).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (_, id, (x0, y0)) = readings.last().and_then(|reading| found(reading, "wanderer-2")).expect("wanderer-2 and its place in a reading");
    let place = (if x0 < 0.5 { 0.85 } else { 0.15 }, if y0 < 0.5 { 0.85 } else { 0.15 });
    harness.run_steps(2);
    click(&mut harness, "Figer l'affichage");
    let (from, to) = (centre(&harness, "wanderer-2, zone-1"), point_in(&harness, "zone-4, 3 agents", place));
    drag(&mut harness, from, to);
    let dropped = Instant::now();
    // Drawn there at once
    assert!(centre(&harness, "wanderer-2, zone-4").distance(to) < 1.0, "{:?}", elements(&harness));
    assert!(draw_until(&mut harness, |harness| says(harness, "En route : wanderer-2 de « zone-1 » vers « zone-4 ».")), "{:?}", elements(&harness));
    click(&mut harness, "Figer l'affichage");

    // The readings show it there, the same agent, in less than two seconds
    let landed = |readings: &[ToyReading]| {
        readings.iter().find_map(|reading| {
            let (zone, landed_id, (x, y)) = found(reading, "wanderer-2")?;
            (zone == "zone-4" && ((x - place.0).powi(2) + (y - place.1).powi(2)).sqrt() <= 0.05).then_some((reading.reading.at_ms, landed_id))
        })
    };
    let mut landed_after = None;
    while dropped.elapsed() < Duration::from_secs(5) && landed_after.is_none() {
        harness.run_steps(1);
        readings.extend(watcher.next(Duration::from_millis(100)));
        if landed(&readings).is_some() {
            landed_after = Some(dropped.elapsed());
        }
    }
    let (landed_at, landed_id) = landed(&readings).unwrap_or_else(|| panic!("wanderer-2 never shown at {place:?} in zone-4"));
    assert!(landed_after.is_some_and(|after| after < Duration::from_secs(2)), "{landed_after:?}");
    assert_eq!(landed_id, id);

    // Then it walks on from there: a step (0.01) per turn of 50 ms at most
    let walked = |readings: &[ToyReading]| {
        readings.iter().find_map(|reading| {
            let (zone, _, place) = found(reading, "wanderer-2").filter(|(zone, _, _)| zone == "zone-4" && reading.reading.at_ms >= landed_at + 150)?;
            Some((zone, reading.reading.at_ms, place))
        })
    };
    let deadline = Instant::now() + Duration::from_secs(5);
    while Instant::now() < deadline && walked(&readings).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (_, walked_at, (x2, y2)) = walked(&readings).expect("wanderer-2 in zone-4, three turns after it landed");
    let steps = walked_at.saturating_sub(landed_at) as f64 / 50.0 + 2.0;
    let distance = ((x2 - place.0).powi(2) + (y2 - place.1).powi(2)).sqrt();
    assert!(distance <= 0.05 + 0.01 * steps, "from {place:?} at {landed_at} ms to ({x2}, {y2}) at {walked_at} ms");

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 2 wanderers", "zone-4: 4 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
    let _ = std::fs::remove_dir_all(&folder);
}

/// Drop wanderer-2 at a point of zone-1 far from where it walks, then follow it in the readings of the watcher: it jumps
/// there in less than two seconds, the same agent in the same zone, and walks on from there.
fn drop_in_its_own_zone(harness: &mut Harness<'_, ToyApp>, watcher: &Reader<ToySurvey>) {
    // The point dropped at, far from where it walks: in the opposite quarter of zone-1
    let mut readings: Vec<ToyReading> = Vec::new();
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline && readings.last().and_then(|reading| found(reading, "wanderer-2")).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (_, id, (x0, y0)) = readings.last().and_then(|reading| found(reading, "wanderer-2")).expect("wanderer-2 and its place in a reading");
    let place = (if x0 < 0.5 { 0.85 } else { 0.15 }, if y0 < 0.5 { 0.85 } else { 0.15 });
    harness.run_steps(2);
    click(harness, "Figer l'affichage");
    let (from, to) = (centre(harness, "wanderer-2, zone-1"), point_in(harness, "zone-1, 3 agents", place));
    drag(harness, from, to);
    let dropped = Instant::now();
    // Drawn there at once, in its zone
    assert!(centre(harness, "wanderer-2, zone-1").distance(to) < 1.0, "{:?}", elements(harness));
    click(harness, "Figer l'affichage");

    // The readings show it there, the same agent in the same zone, in less than two seconds; come by a jump, not by its
    // steps (0.01 per turn of 50 ms) from where the reading before showed it
    let landed = |readings: &[ToyReading]| {
        let seen: Vec<(u64, Place)> = readings.iter().filter_map(|reading| Some((reading.reading.at_ms, found(reading, "wanderer-2")?))).collect();
        seen.windows(2).find_map(|pair| {
            let [(before_at, (_, _, (xb, yb))), (at, (zone, landed_id, (x, y)))] = pair else { return None };
            let there = zone == "zone-1" && ((x - place.0).powi(2) + (y - place.1).powi(2)).sqrt() <= 0.05;
            let jumped = ((x - xb).powi(2) + (y - yb).powi(2)).sqrt() > 0.01 * (at.saturating_sub(*before_at) as f64 / 50.0 + 2.0);
            (there && jumped).then(|| (*at, landed_id.clone()))
        })
    };
    let mut landed_after = None;
    while dropped.elapsed() < Duration::from_secs(5) && landed_after.is_none() {
        harness.run_steps(1);
        readings.extend(watcher.next(Duration::from_millis(100)));
        if landed(&readings).is_some() {
            landed_after = Some(dropped.elapsed());
        }
    }
    let (landed_at, landed_id) = landed(&readings).unwrap_or_else(|| panic!("wanderer-2 never jumped to {place:?} in zone-1"));
    assert!(landed_after.is_some_and(|after| after < Duration::from_secs(2)), "{landed_after:?}");
    assert_eq!(landed_id, id);

    // Then it walks on from there: a step (0.01) per turn of 50 ms at most
    let walked = |readings: &[ToyReading]| {
        readings.iter().find_map(|reading| {
            let (_, _, place) = found(reading, "wanderer-2").filter(|(zone, _, _)| zone == "zone-1" && reading.reading.at_ms >= landed_at + 150)?;
            Some((reading.reading.at_ms, place))
        })
    };
    let deadline = Instant::now() + Duration::from_secs(5);
    while Instant::now() < deadline && walked(&readings).is_none() {
        readings.extend(watcher.next(Duration::from_secs(1)));
    }
    let (walked_at, (x2, y2)) = walked(&readings).expect("wanderer-2 in zone-1, three turns after it landed");
    let steps = walked_at.saturating_sub(landed_at) as f64 / 50.0 + 2.0;
    let distance = ((x2 - place.0).powi(2) + (y2 - place.1).powi(2)).sqrt();
    assert!(distance <= 0.05 + 0.01 * steps, "from {place:?} at {landed_at} ms to ({x2}, {y2}) at {walked_at} ms");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn a_wanderer_dropped_at_a_point_of_its_own_zone_jumps_there_and_walks_on_from_there() {
    let folder = folder("cam-toy-stay");
    let host = Host::start(&folder, &["toy-stay"]);
    let config = ReaderConfig { namespace: "toy-stay".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), ToySurvey::default());
    let mut harness = window("toy-stay", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    drop_in_its_own_zone(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_that_only_reads_a_wanderer_dropped_in_its_own_zone_is_sent_its_place_still_over_zenoh() {
    // The program listens on 127.0.0.1:17494; a network reads by default, and the place of a wanderer is a message, not
    // an action of the channel
    let folder = folder("cam-toy-zenoh-stay");
    let host = Host::start(&folder, &["toy-zenoh-stay", "zenoh", "17494"]);
    let url = "zenoh://127.0.0.1:17494/toy-zenoh-stay";
    let watcher = Reader::spawn_with(ReaderConfig { period: PERIOD, timeout: Duration::from_secs(2), ..ReaderConfig::of_text(url) }, ToySurvey::default());
    let mut harness = window(url, None);
    assert!(draw_until(&mut harness, |harness| says(harness, "Zenoh · tcp/127.0.0.1:17494") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    click(&mut harness, "zone-1, 3 agents");
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."), "{:?}", elements(&harness));
    drop_in_its_own_zone(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
    let _ = std::fs::remove_dir_all(&folder);
}

/// Draw the window for a while, the pointer where it is, and keep each place of an agent named so that the watcher
/// reads, with when it was read.
fn watch_for(harness: &mut Harness<'_, ToyApp>, watcher: &Reader<ToySurvey>, name: &str, lasting: Duration) -> Vec<(Instant, (f64, f64))> {
    let mut seen = Vec::new();
    let until = Instant::now() + lasting;
    while Instant::now() < until {
        harness.run_steps(1);
        seen.extend(std::iter::from_fn(|| watcher.next(Duration::ZERO)).filter_map(|reading| Some((Instant::now(), found(&reading, name)?.2))));
        std::thread::sleep(Duration::from_millis(20));
    }
    seen
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn a_wanderer_under_the_pointer_stands_still_and_walks_on_half_a_second_after_the_pointer_left() {
    let folder = folder("cam-toy-hold");
    let host = Host::start(&folder, &["toy-hold"]);
    let config = ReaderConfig { namespace: "toy-hold".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), ToySurvey::default());
    let mut harness = window("toy-hold", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-2, zone-1") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));

    // The pointer on it for a second and a half: past the first readings, it stands where the pointer found it
    harness.hover_at(centre(&harness, "wanderer-2, zone-1"));
    let hovered = Instant::now();
    let seen = watch_for(&mut harness, &watcher, "wanderer-2", Duration::from_millis(1500));
    let still: Vec<(f64, f64)> = seen.iter().filter(|(at, _)| at.duration_since(hovered) >= Duration::from_millis(400)).map(|(_, place)| *place).collect();
    assert!(still.len() >= 5 && still.iter().all(|place| place == &still[0]), "{still:?}");

    // The pointer gone, out of the map: it walks on, not before a few turns, before two seconds
    harness.hover_at(Pos2::new(5.0, 5.0));
    let left = Instant::now();
    let seen = watch_for(&mut harness, &watcher, "wanderer-2", Duration::from_secs(2));
    let walked = seen.iter().find(|(_, place)| place != &still[0]).map(|(at, _)| at.duration_since(left)).expect("wanderer-2 never walked on");
    assert!(walked >= Duration::from_millis(250), "{walked:?}");

    drop(harness);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn a_wanderer_told_once_to_hold_stands_at_the_place_half_a_second_then_walks_on() {
    let folder = folder("cam-toy-lease");
    let host = Host::start(&folder, &["toy-lease"]);
    let config = ReaderConfig { namespace: "toy-lease".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config, ToySurvey::default());
    let mut client = client(&folder, "toy-lease");
    let zone_1 = zone_id(&client, "zone-1");
    let id = std::iter::from_fn(|| watcher.next(Duration::from_secs(1))).take(20).find_map(|reading| Some(found(&reading, "wanderer-2")?.1)).expect("wanderer-2 never read");

    // A single message: the readings made after it show it at the place for half a second, less a reading or two, each
    // dated when it was made, then elsewhere
    while watcher.next(Duration::ZERO).is_some() {}
    let place = (0.25, 0.75);
    client.send(&zone_1, &id, &hold_message(place)).unwrap();
    let mut seen = Vec::new();
    let until = Instant::now() + Duration::from_millis(1500);
    while Instant::now() < until {
        seen.extend(watcher.next(Duration::from_millis(100)).and_then(|reading| Some((reading.reading.at_ms, found(&reading, "wanderer-2")?.2))));
    }
    let there: Vec<u64> = seen.iter().filter(|(_, at)| *at == place).map(|(made, _)| *made).collect();
    assert!(there.len() >= 2 && there[there.len() - 1] - there[0] >= 250, "{seen:?}");
    assert!(seen.last().is_some_and(|(_, at)| *at != place), "{seen:?}");

    drop(client);
    drop(watcher);
    let output = host.stop();
    for zone in ["zone-1: 3 wanderers", "zone-4: 3 wanderers"] {
        assert!(output.contains(&format!("{zone}, rejected 0 lost 0")), "{output}");
    }
    let _ = std::fs::remove_dir_all(&folder);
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
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn with_the_walls_open_a_wanderer_crosses_an_inner_side_and_an_outer_side_stays_a_wall() {
    let folder = folder("cam-toy-walls");
    let host = Host::start(&folder, &["toy-walls"]);
    let config = ReaderConfig { namespace: "toy-walls".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config, ToySurvey::default());
    let mut client = client(&folder, "toy-walls");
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
    let mut readings: Vec<ToyReading> = Vec::new();
    let until = Instant::now() + Duration::from_millis(1500);
    while Instant::now() < until {
        readings.extend(watcher.next(Duration::from_millis(100)));
    }
    let sightings = |name: &str| readings.iter().filter_map(|reading| found(reading, name)).collect::<Vec<Place>>();
    // Gone on into the next zone, on the facing side, the same id, its walls with it
    for (name, zone, id) in [("crosser", "zone-2", &ids[0]), ("faller", "zone-3", &ids[1])] {
        let (_, came_id, (x, y)) = sightings(name).into_iter().find(|(seen_in, _, _)| seen_in == zone).unwrap_or_else(|| panic!("{name} never in {zone}: {:?}", sightings(name)));
        assert_eq!(&came_id, id);
        let (along, across) = if name == "crosser" { (x, y) } else { (y, x) };
        assert!(along < 0.1 && (across - 0.5).abs() < 0.05, "{name} came in {zone} at ({x}, {y})");
        let open = readings.iter().rev().find_map(|reading| {
            let environment = reading.reading.environments.iter().find(|environment| environment.info.name == zone)?;
            reading.walls.get(&(environment.info.id.clone(), id.clone())).copied()
        });
        assert_eq!(open, Some(true), "{name}");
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
    let _ = std::fs::remove_dir_all(&folder);
}

/// Tick the box that lifts the walls, then follow the readings of the watcher until every wanderer says its walls are
/// open, at most five seconds.
fn lift_the_walls(harness: &mut Harness<'_, ToyApp>, watcher: &Reader<ToySurvey>) {
    click(harness, "Lever les murs");
    let all_open = |reading: &ToyReading| reading.walls.len() == 12 && reading.walls.values().all(|open| *open);
    let deadline = Instant::now() + Duration::from_secs(5);
    let mut last = None;
    while Instant::now() < deadline && !last.as_ref().is_some_and(all_open) {
        harness.run_steps(1);
        last = watcher.next(Duration::from_millis(100)).or(last);
    }
    assert!(last.as_ref().is_some_and(all_open), "{:?}", last.map(|reading| reading.walls));
}

/// What the host said at the end: four zones, twelve wanderers between them, none refused, none lost.
fn none_refused_none_lost(output: &str) {
    let zones: Vec<&str> = output.lines().filter(|line| line.starts_with("zone-")).collect();
    assert_eq!(zones.len(), 4, "{output}");
    assert!(zones.iter().all(|line| line.ends_with("rejected 0 lost 0")), "{output}");
    let wanderers: usize = zones.iter().filter_map(|line| line.split_whitespace().nth(1)?.parse::<usize>().ok()).sum();
    assert_eq!(wanderers, 12, "{output}");
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam)"]
fn the_box_lifts_the_walls_of_every_wanderer() {
    let folder = folder("cam-toy-lift");
    let host = Host::start(&folder, &["toy-lift"]);
    let config = ReaderConfig { namespace: "toy-lift".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: PERIOD, timeout: Duration::from_secs(2), refused: None };
    let watcher = Reader::spawn_with(config.clone(), ToySurvey::default());
    let mut harness = window("toy-lift", Some(config));
    assert!(draw_until(&mut harness, |harness| says(harness, "wanderer-12, zone-4") && says(harness, "Lever les murs")), "{:?}", elements(&harness));
    lift_the_walls(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    none_refused_none_lost(&host.stop());
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the example Wanderers: CAM_TOY_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_that_only_reads_the_box_lifts_the_walls_still_over_zenoh() {
    // The program listens on 127.0.0.1:17495; the walls are messages, not actions of the channel
    let folder = folder("cam-toy-zenoh-lift");
    let host = Host::start(&folder, &["toy-zenoh-lift", "zenoh", "17495"]);
    let url = "zenoh://127.0.0.1:17495/toy-zenoh-lift";
    let watcher = Reader::spawn_with(ReaderConfig { period: PERIOD, timeout: Duration::from_secs(2), ..ReaderConfig::of_text(url) }, ToySurvey::default());
    let mut harness = window(url, None);
    assert!(draw_until(&mut harness, |harness| says(harness, "Zenoh · tcp/127.0.0.1:17495") && says(harness, "wanderer-12, zone-4")), "{:?}", elements(&harness));
    click(&mut harness, "zone-1, 3 agents");
    assert!(says(&harness, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md)."), "{:?}", elements(&harness));
    lift_the_walls(&mut harness, &watcher);

    drop(harness);
    drop(watcher);
    none_refused_none_lost(&host.stop());
    let _ = std::fs::remove_dir_all(&folder);
}
