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

//! The reader, the view model and the window against a real C++ environment on the machine bus: the admin host of
//! tests/rust/admin_host.cpp, three sensors in an environment "site". Run by ctest (rust.cam), which names the host in
//! CAM_ADMIN_HOST; ignored by a plain `cargo test`.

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
