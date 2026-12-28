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

//! The captures of the console, drawn by wgpu: each page in light and dark, in French and English, at the comfortable
//! and at the smallest size, from the site of the window tests, then its actions (the dialogs that remove and add an
//! agent, add and stop an environment, the tooltip of a button of the bar, a client that only reads, the outcome of an
//! action, done and refused); the focus of the keyboard on a card;
//! given the C++ admin host of tests/rust/, the window that reads it, a sensor chosen, then the window that drives it
//! ("site" paused, its display moved to "labo"); with `zenoh`, the same host read over Zenoh.
//!   cargo run -p cam-console --example captures -- <folder> [<cam_admin_host> [zenoh]]

#[path = "../tests/fixtures/host.rs"]
mod host;
#[path = "../tests/fixtures/site.rs"]
mod site;
#[path = "../../support/temporary_folder.rs"]
mod temporary_folder;

use cam_console::app::{ConsoleApp, Settings, Source, ThemeChoice};
use cam_console::model::{Lang, Reading};
use cam_console::reader::{Act, Action, Names, Outcome, ReaderConfig};
use cam_protocol::network::Network;
use eframe::egui::accesskit::Role;
use eframe::egui::{Key, Vec2};
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};
use temporary_folder::TemporaryFolder;

const SIZES: [(&str, Vec2); 2] = [("1440x900", Vec2::new(1440.0, 900.0)), ("960x540", Vec2::new(960.0, 540.0))];
const THEMES: [(&str, ThemeChoice); 2] = [("clair", ThemeChoice::Light), ("sombre", ThemeChoice::Dark)];
const LANGS: [(&str, Lang); 2] = [("fr", Lang::Fr), ("en", Lang::En)];

type Window = Harness<'static, ConsoleApp>;

/// A window drawn: its size, its theme and its language, with their names in the file of a capture.
#[derive(Clone, Copy)]
struct Look {
    size: (&'static str, Vec2),
    theme: (&'static str, ThemeChoice),
    lang: (&'static str, Lang),
}

impl Look {
    fn all() -> Vec<Self> {
        SIZES.into_iter().flat_map(|size| THEMES.into_iter().flat_map(move |theme| LANGS.into_iter().map(move |lang| Self { size, theme, lang }))).collect()
    }

    /// The light theme in French and the dark one in English, at a size.
    fn pairs(size: (&'static str, Vec2)) -> impl Iterator<Item = Self> {
        THEMES.into_iter().zip(LANGS).map(move |(theme, lang)| Self { size, theme, lang })
    }

    fn settings(&self, namespace: &str) -> Settings {
        Settings { lang: self.lang.1, theme: self.theme.1, namespace: namespace.into() }
    }

    /// The window on readings given, without a reader.
    fn open(&self, readings: Vec<Reading>) -> Window {
        let settings = self.settings("site-lyon-nord");
        let mut harness = Harness::builder().wgpu().with_size(self.size.1).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), readings));
        harness.run_steps(4);
        harness
    }

    fn save(&self, harness: &mut Window, folder: &Path, name: &str) {
        save(harness, &folder.join(format!("console-{name}-{}-{}-{}.png", self.theme.0, self.lang.0, self.size.0)));
    }
}

fn save(harness: &mut Window, path: &Path) {
    harness.render().unwrap().save(path).unwrap();
    println!("{}", path.display());
}

/// Click a button by its name, through AccessKit: no pointer left over the window in the capture.
fn click(harness: &Window, name: &str) {
    harness.get_by_role_and_label(Role::Button, name).click_accesskit();
}

/// Whether the window says a text.
fn says(harness: &Window, wanted: &str) -> bool {
    harness.root().children_recursive().any(|node| node.accesskit_node().value().is_some_and(|value| value.contains(wanted)))
}

fn has_button(harness: &Window, name: &str) -> bool {
    harness.query_by_role_and_label(Role::Button, name).is_some()
}

/// Draw the window until it is as wanted, ten seconds at most.
fn wait(harness: &mut Window, done: impl Fn(&Window) -> bool) {
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline && !done(harness) {
        harness.run_steps(1);
        std::thread::sleep(Duration::from_millis(20));
    }
}

fn main() {
    let mut arguments = std::env::args_os().skip(1);
    let Some(folder) = arguments.next().map(PathBuf::from) else {
        eprintln!("usage: captures <folder> [<cam_admin_host>]");
        std::process::exit(2);
    };
    let program = arguments.next().map(PathBuf::from);
    let over_zenoh = arguments.next().is_some_and(|word| word == "zenoh");
    std::fs::create_dir_all(&folder).unwrap();
    for look in Look::all() {
        pages(look, &folder);
    }
    for look in Look::all() {
        dialogs(look, &folder);
        outcomes(look, &folder);
    }
    keyboard(&folder);
    // The C++ admin host, read then driven by the window
    if let Some(program) = program {
        real_host(&program, &folder, over_zenoh);
    }
}

/// The site of the window tests, page by page.
fn pages(look: Look, folder: &Path) {
    let pages = if look.lang.1 == Lang::Fr {
        [("vue", "Vue d'ensemble"), ("environnements", "Environnements"), ("agents", "Agents"), ("diagnostic", "Diagnostic")]
    } else {
        [("vue", "Overview"), ("environnements", "Environments"), ("agents", "Agents"), ("diagnostic", "Diagnostic")]
    };
    for (name, page) in pages {
        let mut harness = look.open(site::site());
        click(&harness, page);
        harness.run_steps(6);
        look.save(&mut harness, folder, name);
    }
}

/// The dialogs of the actions, on the site of the window tests, and the tooltip of a button of the bar.
fn dialogs(look: Look, folder: &Path) {
    let lang = look.lang.1;
    let capture = |mut harness: Window, name: &str| {
        harness.run_steps(6);
        look.save(&mut harness, folder, name);
    };
    let harness = look.open(site::site());
    click(&harness, lang.pick("Retirer…", "Remove…"));
    capture(harness, "retrait");
    // An agent, then an environment added without a name: what is wrong, under its field
    for (name, button) in [("ajout", lang.pick("Ajouter un agent…", "Add an agent…")), ("creation", lang.pick("Ajouter un environnement…", "Add an environment…"))] {
        let mut harness = look.open(site::site());
        click(&harness, button);
        harness.run_steps(3);
        click(&harness, lang.pick("Ajouter", "Add"));
        capture(harness, name);
    }
    let harness = look.open(site::site());
    click(&harness, lang.pick("Arrêter l'environnement…", "Stop the environment…"));
    capture(harness, "arret");
    let mut harness = look.open(site::site());
    harness.get_by_role_and_label(Role::Button, lang.pick("Ajouter un environnement…", "Add an environment…")).hover();
    harness.run_steps(40);
    capture(harness, "survol");
}

/// A client that only reads, then the outcome of an action at the top, done and refused.
fn outcomes(look: Look, folder: &Path) {
    let capture = |mut harness: Window, name: &str| {
        harness.run_steps(6);
        look.save(&mut harness, folder, name);
    };
    let mut readings = site::site();
    for environment in readings.iter_mut().flat_map(|reading| reading.environments.iter_mut()) {
        if let Some(answer) = environment.environment.as_mut() {
            answer["role"] = serde_json::json!("read");
        }
    }
    capture(look.open(readings), "lecture");
    let agent = || site::AGENT_IDS[6].to_owned();
    let sent = Action::Send { agent: agent(), content: cam_protocol::request::MessageContent::Text("bonjour".into()) };
    let refusal = serde_json::json!({"cam-admin": 1, "op": "remove", "error": "unknown agent"});
    for (name, action, answer) in [("resultat", sent, serde_json::Value::Null), ("refus", Action::Remove { agent: agent() }, refusal)] {
        let mut harness = look.open(site::site());
        let names = Names { environment: "bornes-recharge".into(), agent: "borne-07".into(), ..Names::default() };
        harness.state_mut().take_outcome(Outcome { act: Act { environment: "e1".into(), action, names }, result: Ok(answer) });
        capture(harness, name);
    }
}

/// The focus of the keyboard, Tab after Tab until the card of an environment.
fn keyboard(folder: &Path) {
    for theme in THEMES {
        let look = Look { size: SIZES[0], theme, lang: LANGS[0] };
        let mut harness = look.open(site::site());
        for _ in 0..20 {
            harness.key_press(Key::Tab);
            harness.run_steps(1);
            if harness.root().children_recursive().any(|node| node.accesskit_node().is_focused() && node.accesskit_node().label().as_deref() == Some("stockage")) {
                break;
            }
        }
        harness.run_steps(2);
        look.save(&mut harness, folder, "clavier");
    }
}

/// The C++ admin host, over the loopback of the machine, then over Zenoh if asked.
fn real_host(program: &Path, folder: &Path, over_zenoh: bool) {
    let rendezvous = TemporaryFolder::new(cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-captures-{}", std::process::id())));
    std::fs::create_dir_all(&rendezvous).unwrap();
    let host = host::Host::start(program, &rendezvous, "site-reel");
    for look in SIZES.into_iter().flat_map(Look::pairs) {
        let mut harness = sensor_read(look.settings("site-reel"), machine("site-reel", &rendezvous), look.size.1);
        look.save(&mut harness, folder, "reel");
    }
    for look in Look::pairs(SIZES[0]) {
        driven(look, program, &rendezvous, folder);
    }
    // The same host, its namespace read over Zenoh (it listens on 127.0.0.1:17512)
    if over_zenoh {
        let zenoh_host = host::Host::start_with(program, &rendezvous, "site-zenoh", &["zenoh", "17512"]);
        let url = "zenoh://127.0.0.1:17512/site-zenoh";
        let look = Look { size: SIZES[0], theme: THEMES[0], lang: LANGS[0] };
        let config = ReaderConfig { period: Duration::from_millis(200), timeout: Duration::from_secs(5), ..ReaderConfig::of_text(url) };
        let mut harness = sensor_read(look.settings(url), config, look.size.1);
        look.save(&mut harness, folder, "zenoh");
        drop(harness);
        println!("{}", zenoh_host.stop().trim_end());
    }
    println!("{}", host.stop().trim_end());
}

/// A namespace read on this machine.
fn machine(namespace: &str, rendezvous: &Path) -> ReaderConfig {
    ReaderConfig { namespace: namespace.into(), network: Network::Machine { local_dir: Some(rendezvous.into()) }, period: Duration::from_millis(200), timeout: Duration::from_secs(5), refused: None }
}

/// The window that reads a host: the overview once its rate is known, then a sensor chosen.
fn sensor_read(settings: Settings, config: ReaderConfig, size: Vec2) -> Window {
    let lang = settings.lang;
    let mut harness = Harness::builder().wgpu().with_size(size).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));
    wait(&mut harness, |harness| says(harness, lang.pick(" tours/s", " turns/s")) && !says(harness, lang.pick("à la prochaine lecture", "at the next reading")));
    click(&harness, "sensor-1");
    wait(&mut harness, |harness| says(harness, "celsius"));
    harness.run_steps(4);
    harness
}

/// The host with "labo", driven by the window: "site" paused, then its display moved to "labo", its panel following it.
fn driven(look: Look, program: &Path, rendezvous: &Path, folder: &Path) {
    let lang = look.lang.1;
    let namespace = format!("site-labo-{}", look.lang.0);
    let labo = host::Host::start_with(program, rendezvous, &namespace, &["labo"]);
    let (settings, config) = (look.settings(&namespace), machine(&namespace, rendezvous));
    let mut harness: Window = Harness::builder().wgpu().with_size(look.size.1).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));
    let settled = |harness: &mut Window, done: &dyn Fn(&Window) -> bool| {
        wait(harness, done);
        harness.run_steps(4);
    };
    settled(&mut harness, &|harness| has_button(harness, "site"));
    click(&harness, "site");
    settled(&mut harness, &|harness| has_button(harness, "display-1"));
    click(&harness, "display-1");
    settled(&mut harness, &|harness| says(harness, "last"));
    click(&harness, "Pause");
    settled(&mut harness, &|harness| says(harness, lang.pick("En pause : site.", "Paused: site.")));
    look.save(&mut harness, folder, "labo-pause");
    click(&harness, lang.pick("Déplacer", "Move"));
    settled(&mut harness, &|harness| says(harness, lang.pick("En route : display-1", "On its way: display-1")));
    // Once "labo" lists it and its panel is read there: the readings that follow the answer
    settled(&mut harness, &|harness| has_button(harness, "display-1"));
    settled(&mut harness, &|harness| !says(harness, lang.pick("Choisissez un agent", "Choose an agent")));
    look.save(&mut harness, folder, "labo-deplace");
    drop(harness);
    println!("{}", labo.stop().trim_end());
}
