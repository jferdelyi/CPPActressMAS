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

//! The reader, the view model and the window against a real C++ environment: the admin host of tests/rust/admin_host.cpp,
//! three sensors in an environment "site", with "labo" a display and a second environment "labo" for the actions. Run by
//! ctest (rust.cam, rust.cam.zenoh), which names the host in CAM_ADMIN_HOST; ignored by a plain `cargo test`.

#[path = "fixtures/host.rs"]
mod fixture;

use cam_console::app::{ConsoleApp, Settings, ThemeChoice};
use cam_console::model::{AgentState, Dashboard, Lang};
use cam_console::reader::{Command, Reader, ReaderConfig};
use cam_protocol::network::Network;
use eframe::egui;
use egui::accesskit::Role;
use egui_kittest::Harness;
use egui_kittest::kittest::{NodeT, Queryable};
use fixture::Host;
use std::path::PathBuf;
use std::time::{Duration, Instant};

/// The C++ admin host that ctest names.
fn admin_host() -> PathBuf {
    std::env::var_os("CAM_ADMIN_HOST").expect("needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)").into()
}

/// What the window says to a screen reader: the name and the value of each element.
fn texts(harness: &Harness<'_, ConsoleApp>) -> Vec<String> {
    harness
        .root()
        .children_recursive()
        .map(|node| {
            let node = node.accesskit_node();
            format!("{} {}", node.label().unwrap_or_default(), node.value().unwrap_or_default())
        })
        .collect()
}

/// Draw the window until it says what the condition wants, at most ten seconds.
fn draw_until(harness: &mut Harness<'_, ConsoleApp>, condition: impl Fn(&[String]) -> bool) -> bool {
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline {
        harness.run_steps(1);
        if condition(&texts(harness)) {
            return true;
        }
        std::thread::sleep(Duration::from_millis(20));
    }
    false
}

/// Take readings until the condition holds, at most ten seconds.
fn read_until(reader: &Reader, dashboard: &mut Dashboard, condition: impl Fn(&Dashboard) -> bool) -> bool {
    let deadline = Instant::now() + Duration::from_secs(10);
    while Instant::now() < deadline {
        if let Some(reading) = reader.next(Duration::from_secs(2)) {
            dashboard.update(reading);
            if condition(dashboard) {
                return true;
            }
        }
    }
    false
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn the_reader_reads_a_cpp_host_and_the_dashboard_shows_its_environment_its_rate_and_an_agent() {
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    let host = Host::start(&admin_host(), &folder, "console-read");
    let reader = Reader::spawn(ReaderConfig {
        namespace: "console-read".into(),
        network: Network::Machine { local_dir: Some(folder.clone()) },
        period: Duration::from_millis(200),
        timeout: Duration::from_secs(5),
        refused: None,
    });
    let mut dashboard = Dashboard::default();

    // The environment, its three agents, then its rate of turns from two readings
    assert!(read_until(&reader, &mut dashboard, |dashboard| dashboard.cards(Lang::Fr).first().is_some_and(|card| card.states == Some((3, 0, 0)))));
    assert!(read_until(&reader, &mut dashboard, |dashboard| dashboard.cards(Lang::Fr)[0].turns_per_second.is_some_and(|rate| rate > 0.0)));
    let card = dashboard.cards(Lang::Fr)[0].clone();
    assert_eq!((card.name.as_str(), card.mode.as_str(), card.lost, card.silent), ("site", "Parallèle", 0, false));
    let tiles = dashboard.tiles().unwrap();
    assert_eq!((tiles.environments, tiles.processes, tiles.agents), (1, 1, 3));

    // One agent, in detail
    let agents = dashboard.agents(&card.id, "sensor");
    assert_eq!(agents.iter().map(|agent| agent.name.as_str()).collect::<Vec<_>>(), ["sensor-1", "sensor-2", "sensor-3"]);
    reader.send(Command::Select { environment: Some(card.id.clone()), agent: Some(agents[0].id.clone()) });
    assert!(read_until(&reader, &mut dashboard, |dashboard| dashboard.agent(Lang::Fr).is_some()));
    let panel = dashboard.agent(Lang::Fr).unwrap();
    assert_eq!((panel.name.as_str(), panel.state.clone(), panel.environment.as_str()), ("sensor-1", AgentState::Alive, "site"));
    assert_eq!(panel.observables, [("celsius".to_string(), "20,5".to_string())]);

    drop(reader);
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn the_window_shows_a_cpp_host_its_environment_its_rate_and_an_agent() {
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-window-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    let host = Host::start(&admin_host(), &folder, "console-window");
    let config = ReaderConfig { namespace: "console-window".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: Duration::from_millis(200), timeout: Duration::from_secs(5), refused: None };
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "console-window".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));

    // The process, the environment and its three sensors, then the rate of its turns from two readings
    let read = draw_until(&mut harness, |texts| {
        texts.iter().any(|text| text.contains("Boucle de la machine · console-window · 1 processus")) && texts.iter().any(|text| text.contains(" tours/s")) && !texts.iter().any(|text| text.contains("à la prochaine lecture"))
    });
    let said = texts(&harness);
    assert!(read, "{said:?}");
    for wanted in ["3 agents", "Parallèle", "0 perdu", "3 vivants, 0 en transit", "sensor-1", "sensor-3"] {
        assert!(said.iter().any(|text| text.contains(wanted)), "{wanted} not in {said:?}");
    }

    // One sensor chosen: its observables on the right
    harness.get_by_role_and_label(Role::Button, "sensor-1").click();
    assert!(draw_until(&mut harness, |texts| texts.iter().any(|text| text.contains("celsius")) && texts.iter().any(|text| text.contains("20,5"))), "{:?}", texts(&harness));

    drop(harness);
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn the_window_shows_a_cpp_host_read_over_zenoh() {
    // The field of the namespace holds a URL: the header names the network, the dashboard is the same
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-zenoh-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    let host = Host::start_with(&admin_host(), &folder, "console-zenoh", &["zenoh", "17484"]);
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "zenoh://127.0.0.1:17484/console-zenoh".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::from_settings(cc, settings));
    let read = draw_until(&mut harness, |texts| {
        texts.iter().any(|text| text.contains("Zenoh · tcp/127.0.0.1:17484 · console-zenoh · 1 processus")) && texts.iter().any(|text| text.contains("3 vivants, 0 en transit"))
    });
    assert!(read, "{:?}", texts(&harness));
    harness.get_by_role_and_label(Role::Button, "sensor-2").click();
    assert!(draw_until(&mut harness, |texts| texts.iter().any(|text| text.contains("celsius"))), "{:?}", texts(&harness));
    drop(harness);
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
    let _ = std::fs::remove_dir_all(&folder);
}

fn says(texts: &[String], wanted: &str) -> bool {
    texts.iter().any(|text| text.contains(wanted))
}

/// Whether an element says exactly this, an agent button or the heading of its panel.
fn shows(texts: &[String], name: &str) -> bool {
    texts.iter().any(|text| text.trim() == name)
}

/// What is said right after a label, the label said once or twice: the value of a row of a grid.
fn beside(texts: &[String], label: &str) -> Option<String> {
    let position = texts.iter().position(|text| text.trim() == label)?;
    texts[position..].iter().map(|text| text.trim()).find(|text| *text != label).map(str::to_string)
}

/// Draw the window for a while, whatever it says.
fn draw_for(harness: &mut Harness<'_, ConsoleApp>, duration: Duration) {
    let deadline = Instant::now() + duration;
    while Instant::now() < deadline {
        harness.run_steps(1);
        std::thread::sleep(Duration::from_millis(20));
    }
}

/// A click on a button, brought into view first: the click is made where the button is drawn.
fn click(harness: &mut Harness<'_, ConsoleApp>, button: &str) {
    harness.get_by_role_and_label(Role::Button, button).scroll_to_me();
    harness.run_steps(3);
    harness.get_by_role_and_label(Role::Button, button).click();
    harness.run_steps(3);
}

/// Text typed in a field, focused first.
fn type_in(harness: &mut Harness<'_, ConsoleApp>, role: Role, field: &str, text: &str) {
    harness.get_by_role_and_label(role, field).focus();
    harness.run_steps(1);
    harness.get_by_role_and_label(role, field).type_text(text);
    harness.run_steps(1);
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn the_window_pauses_a_cpp_host_plays_its_turns_moves_removes_and_adds_an_agent() {
    // The host with "labo": a display in "site", a second environment "labo" that accepts it
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-act-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    let host = Host::start_with(&admin_host(), &folder, "console-act", &["labo"]);
    let config = ReaderConfig { namespace: "console-act".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: Duration::from_millis(200), timeout: Duration::from_secs(5), refused: None };
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "console-act".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));
    assert!(draw_until(&mut harness, |texts| shows(texts, "labo") && shows(texts, "site")), "{:?}", texts(&harness));

    // "site" paused: a message to its display waits, unread, since an agent reads its messages when it plays a turn
    click(&mut harness, "site");
    assert!(draw_until(&mut harness, |texts| shows(texts, "display-1")), "{:?}", texts(&harness));
    click(&mut harness, "display-1");
    assert!(draw_until(&mut harness, |texts| beside(texts, "Environnement").as_deref() == Some("site") && says(texts, "En marche")), "{:?}", texts(&harness));
    click(&mut harness, "Pause");
    assert!(draw_until(&mut harness, |texts| says(texts, "En pause : site.") && shows(texts, "Reprendre") && says(texts, "en pause ·")), "{:?}", texts(&harness));
    type_in(&mut harness, Role::TextInput, "Message", "bonjour");
    click(&mut harness, "Envoyer");
    assert!(draw_until(&mut harness, |texts| says(texts, "Envoyé à display-1 dans « site ».")), "{:?}", texts(&harness));
    draw_for(&mut harness, Duration::from_secs(1));
    assert_eq!(beside(&texts(&harness), "last").as_deref(), Some("·"));

    // One turn: the display reads it; three in all, then paused again: the next message waits
    for _ in 0..3 {
        click(&mut harness, "Un tour");
        assert!(draw_until(&mut harness, |texts| !says(texts, "Action en cours…")), "{:?}", texts(&harness));
        assert!(says(&texts(&harness), "site : 1 tour, puis en pause."), "{:?}", texts(&harness));
        assert!(draw_until(&mut harness, |texts| beside(texts, "last").as_deref() == Some("bonjour")), "{:?}", texts(&harness));
    }
    draw_for(&mut harness, Duration::from_secs(1));
    type_in(&mut harness, Role::TextInput, "Message", "encore");
    click(&mut harness, "Envoyer");
    assert!(draw_until(&mut harness, |texts| says(texts, "Envoyé à display-1 dans « site ».")), "{:?}", texts(&harness));
    draw_for(&mut harness, Duration::from_secs(1));
    assert_eq!(beside(&texts(&harness), "last").as_deref(), Some("bonjour"));

    // The display moved to "labo", the only other environment that accepts its type, even paused: its panel follows it
    assert_eq!(harness.get_by_role_and_label(Role::ComboBox, "Déplacer vers").accesskit_node().value().as_deref(), Some("labo"));
    click(&mut harness, "Déplacer");
    let moved = draw_until(&mut harness, |texts| says(texts, "En route : display-1 de « site » vers « labo ».") && beside(texts, "Environnement").as_deref() == Some("labo"));
    assert!(moved, "{:?}", texts(&harness));

    // Removed once confirmed: gone from "labo"
    click(&mut harness, "Retirer…");
    click(&mut harness, "Retirer");
    assert!(draw_until(&mut harness, |texts| says(texts, "Retiré : display-1 de « labo ».") && !shows(texts, "display-1")), "{:?}", texts(&harness));

    // "site" resumed, then a display added with its saved state: its observable says it
    click(&mut harness, "site");
    click(&mut harness, "Reprendre");
    assert!(draw_until(&mut harness, |texts| says(texts, "Repris : site.") && says(texts, "En marche")), "{:?}", texts(&harness));
    click(&mut harness, "Ajouter un agent…");
    type_in(&mut harness, Role::TextInput, "Nom", "display-2");
    type_in(&mut harness, Role::MultilineTextInput, "État sauvegardé (JSON, facultatif)", r#"{"last":"hi"}"#);
    click(&mut harness, "Ajouter");
    assert!(draw_until(&mut harness, |texts| says(texts, "Ajouté : display-2 (Display) dans « site », id ") && shows(texts, "display-2")), "{:?}", texts(&harness));
    click(&mut harness, "display-2");
    assert!(draw_until(&mut harness, |texts| beside(texts, "last").as_deref() == Some("hi")), "{:?}", texts(&harness));

    drop(harness);
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn the_window_adds_an_environment_through_the_program_of_another_then_stops_it() {
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-create-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    let host = Host::start_with(&admin_host(), &folder, "console-create", &["labo"]);
    let config = ReaderConfig { namespace: "console-create".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, period: Duration::from_millis(200), timeout: Duration::from_secs(5), refused: None };
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "console-create".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));
    assert!(draw_until(&mut harness, |texts| shows(texts, "labo") && shows(texts, "site")), "{:?}", texts(&harness));

    // Asked of "site", whose program creates it: its card comes
    click(&mut harness, "site");
    assert!(draw_until(&mut harness, |texts| says(texts, "En marche")), "{:?}", texts(&harness));
    click(&mut harness, "Ajouter un environnement…");
    type_in(&mut harness, Role::TextInput, "Nom", "essai");
    click(&mut harness, "Ajouter");
    assert!(draw_until(&mut harness, |texts| says(texts, "Créé : « essai ».") && shows(texts, "essai")), "{:?}", texts(&harness));

    // Stopped once confirmed: its card goes, the others stay
    click(&mut harness, "essai");
    assert!(draw_until(&mut harness, |texts| says(texts, "En marche")), "{:?}", texts(&harness));
    click(&mut harness, "Arrêter l'environnement…");
    click(&mut harness, "Arrêter");
    assert!(draw_until(&mut harness, |texts| says(texts, "Arrêté : essai.") && !shows(texts, "essai") && shows(texts, "site")), "{:?}", texts(&harness));

    drop(harness);
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
    let _ = std::fs::remove_dir_all(&folder);
}

#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn from_a_network_the_actions_are_grey_and_why_and_a_message_is_delivered_over_zenoh() {
    // The host listens on 127.0.0.1:17491; a network reads by default (docs/ADMIN.md)
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-zenoh-act-{}", std::process::id()));
    std::fs::create_dir_all(&folder).unwrap();
    let host = Host::start_with(&admin_host(), &folder, "console-zenoh-act", &["zenoh", "17491", "labo"]);
    let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: "zenoh://127.0.0.1:17491/console-zenoh-act".into() };
    let mut harness = Harness::builder().with_size(egui::vec2(1440.0, 900.0)).build_eframe(move |cc| ConsoleApp::from_settings(cc, settings));
    assert!(draw_until(&mut harness, |texts| shows(texts, "labo") && shows(texts, "site")), "{:?}", texts(&harness));
    click(&mut harness, "site");
    assert!(draw_until(&mut harness, |texts| shows(texts, "display-1")), "{:?}", texts(&harness));
    click(&mut harness, "display-1");
    let read = draw_until(&mut harness, |texts| says(texts, "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).") && beside(texts, "Environnement").as_deref() == Some("site"));
    assert!(read, "{:?}", texts(&harness));
    for button in ["Pause", "Un tour", "Ajouter un agent…", "Déplacer", "Retirer…"] {
        assert!(harness.get_by_role_and_label(Role::Button, button).accesskit_node().is_disabled(), "{button}");
    }

    // A message is not an action: it goes, and the display shows it
    type_in(&mut harness, Role::TextInput, "Message", "bonjour");
    click(&mut harness, "Envoyer");
    assert!(draw_until(&mut harness, |texts| says(texts, "Envoyé à display-1 dans « site ».") && beside(texts, "last").as_deref() == Some("bonjour")), "{:?}", texts(&harness));

    drop(harness);
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
    let _ = std::fs::remove_dir_all(&folder);
}
