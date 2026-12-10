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

fn main() {
    use cam_console::app::{ConsoleApp, Settings, Source, ThemeChoice};
    use cam_console::model::Lang;
    use cam_console::reader::{Act, Action, Names, Outcome, ReaderConfig};
    use eframe::egui;
    use egui::Key;
    use egui::accesskit::Role;
    use egui_kittest::Harness;
    use egui_kittest::kittest::{NodeT, Queryable};
    use std::path::PathBuf;
    use std::time::{Duration, Instant};

    let mut arguments = std::env::args_os().skip(1);
    let Some(folder) = arguments.next().map(PathBuf::from) else {
        eprintln!("usage: captures <folder> [<cam_admin_host>]");
        std::process::exit(2);
    };
    let program = arguments.next().map(PathBuf::from);
    let over_zenoh = arguments.next().is_some_and(|word| word == "zenoh");
    std::fs::create_dir_all(&folder).unwrap();
    let pages = |lang| -> [(&'static str, &'static str); 4] {
        if lang == Lang::Fr {
            [("vue", "Vue d'ensemble"), ("environnements", "Environnements"), ("agents", "Agents"), ("diagnostic", "Diagnostic")]
        } else {
            [("vue", "Overview"), ("environnements", "Environments"), ("agents", "Agents"), ("diagnostic", "Diagnostic")]
        }
    };
    let sizes = [("1440x900", egui::vec2(1440.0, 900.0)), ("960x540", egui::vec2(960.0, 540.0))];
    let themes = [("clair", ThemeChoice::Light), ("sombre", ThemeChoice::Dark)];
    let langs = [("fr", Lang::Fr), ("en", Lang::En)];

    // The site of the window tests
    for (size_name, size) in sizes {
        for (theme_name, theme) in themes {
            for (lang_name, lang) in langs {
                for (page_name, page) in pages(lang) {
                    let settings = Settings { lang, theme, namespace: "site-lyon-nord".into() };
                    let mut harness = Harness::builder().wgpu().with_size(size).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), site::site()));
                    harness.run_steps(4);
                    // Through AccessKit: no pointer left over the window in the capture
                    harness.get_by_role_and_label(Role::Button, page).click_accesskit();
                    harness.run_steps(6);
                    let path = folder.join(format!("console-{page_name}-{theme_name}-{lang_name}-{size_name}.png"));
                    harness.render().unwrap().save(&path).unwrap();
                    println!("{}", path.display());
                }
            }
        }
    }

    // The actions, on the site of the window tests: the dialogs, a client that only reads, the outcome at the top
    let read_only = || {
        let mut readings = site::site();
        for environment in readings.iter_mut().flat_map(|reading| reading.environments.iter_mut()) {
            if let Some(answer) = environment.environment.as_mut() {
                answer["role"] = serde_json::json!("read");
            }
        }
        readings
    };
    let station_07 = || Names { environment: "bornes-recharge".into(), agent: "borne-07".into(), ..Names::default() };
    for (size_name, size) in sizes {
        for (theme_name, theme) in themes {
            for (lang_name, lang) in langs {
                let open = |readings| {
                    let settings = Settings { lang, theme, namespace: "site-lyon-nord".into() };
                    let mut harness = Harness::builder().wgpu().with_size(size).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), readings));
                    harness.run_steps(4);
                    harness
                };
                let save = |harness: &mut Harness<'_, ConsoleApp>, name: &str| {
                    harness.run_steps(6);
                    let path = folder.join(format!("console-{name}-{theme_name}-{lang_name}-{size_name}.png"));
                    harness.render().unwrap().save(&path).unwrap();
                    println!("{}", path.display());
                };
                let mut harness = open(site::site());
                harness.get_by_role_and_label(Role::Button, lang.pick("Retirer…", "Remove…")).click_accesskit();
                save(&mut harness, "retrait");
                // Added without a name: what is wrong, under its field
                let mut harness = open(site::site());
                harness.get_by_role_and_label(Role::Button, lang.pick("Ajouter un agent…", "Add an agent…")).click_accesskit();
                harness.run_steps(3);
                harness.get_by_role_and_label(Role::Button, lang.pick("Ajouter", "Add")).click_accesskit();
                save(&mut harness, "ajout");
                // An environment added without a name, then one stopped: what is wrong, and the confirmation
                let mut harness = open(site::site());
                harness.get_by_role_and_label(Role::Button, lang.pick("Ajouter un environnement…", "Add an environment…")).click_accesskit();
                harness.run_steps(3);
                harness.get_by_role_and_label(Role::Button, lang.pick("Ajouter", "Add")).click_accesskit();
                save(&mut harness, "creation");
                let mut harness = open(site::site());
                harness.get_by_role_and_label(Role::Button, lang.pick("Arrêter l'environnement…", "Stop the environment…")).click_accesskit();
                save(&mut harness, "arret");
                let mut harness = open(site::site());
                harness.get_by_role_and_label(Role::Button, lang.pick("Ajouter un environnement…", "Add an environment…")).hover();
                harness.run_steps(40);
                save(&mut harness, "survol");
                save(&mut open(read_only()), "lecture");
                let mut harness = open(site::site());
                let sent = Act { environment: "e1".into(), action: Action::Send { agent: site::AGENT_IDS[6].into(), content: cam_protocol::admin::MessageContent::Text("bonjour".into()) }, names: station_07() };
                harness.state_mut().take_outcome(Outcome { act: sent, result: Ok(serde_json::Value::Null) });
                save(&mut harness, "resultat");
                let mut harness = open(site::site());
                let removed = Act { environment: "e1".into(), action: Action::Remove { agent: site::AGENT_IDS[6].into() }, names: station_07() };
                harness.state_mut().take_outcome(Outcome { act: removed, result: Ok(serde_json::json!({"cam-admin": 1, "op": "remove", "error": "unknown agent"})) });
                save(&mut harness, "refus");
            }
        }
    }

    // The focus of the keyboard, Tab after Tab until the card of an environment
    for (theme_name, theme) in themes {
        let settings = Settings { lang: Lang::Fr, theme, namespace: "site-lyon-nord".into() };
        let mut harness = Harness::builder().wgpu().with_size(sizes[0].1).build_eframe(move |cc| ConsoleApp::new(cc, settings, Source::Given(Vec::new()), site::site()));
        harness.run_steps(4);
        for _ in 0..20 {
            harness.key_press(Key::Tab);
            harness.run_steps(1);
            if harness.root().children_recursive().any(|node| node.accesskit_node().is_focused() && node.accesskit_node().label().as_deref() == Some("stockage")) {
                break;
            }
        }
        harness.run_steps(2);
        let path = folder.join(format!("console-clavier-{theme_name}-fr-1440x900.png"));
        harness.render().unwrap().save(&path).unwrap();
        println!("{}", path.display());
    }

    // The C++ admin host, read by the window: the overview once its rate is known, then a sensor chosen
    let Some(program) = program else {
        return;
    };
    let rendezvous = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-console-captures-{}", std::process::id()));
    std::fs::create_dir_all(&rendezvous).unwrap();
    let host = host::Host::start(&program, &rendezvous, "site-reel");
    // The window that reads a host: the overview once its rate is known, then a sensor chosen
    let capture = |settings: Settings, config: ReaderConfig, size: egui::Vec2, path: PathBuf| {
        let lang = settings.lang;
        let mut harness = Harness::builder().wgpu().with_size(size).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));
        let said = |harness: &Harness<'_, ConsoleApp>, wanted: &str| harness.root().children_recursive().any(|node| node.accesskit_node().value().is_some_and(|value| value.contains(wanted)));
        let rate = lang.pick(" tours/s", " turns/s");
        let deadline = Instant::now() + Duration::from_secs(10);
        while Instant::now() < deadline && !(said(&harness, rate) && !said(&harness, lang.pick("à la prochaine lecture", "at the next reading"))) {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        harness.get_by_role_and_label(Role::Button, "sensor-1").click_accesskit();
        let deadline = Instant::now() + Duration::from_secs(10);
        while Instant::now() < deadline && !said(&harness, "celsius") {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        harness.run_steps(4);
        harness.render().unwrap().save(&path).unwrap();
        println!("{}", path.display());
    };
    for (size_name, size) in sizes {
        for ((theme_name, theme), (lang_name, lang)) in themes.into_iter().zip(langs) {
            let settings = Settings { lang, theme, namespace: "site-reel".into() };
            let config = ReaderConfig { namespace: "site-reel".into(), network: cam_protocol::network::Network::Machine { local_dir: Some(rendezvous.clone()) }, period: Duration::from_millis(200), timeout: Duration::from_secs(5), refused: None };
            capture(settings, config, size, folder.join(format!("console-reel-{theme_name}-{lang_name}-{size_name}.png")));
        }
    }
    // The host with "labo", driven by the window: "site" paused, then its display moved to "labo", its panel following it
    let wait = |harness: &mut Harness<'_, ConsoleApp>, done: &dyn Fn(&Harness<'_, ConsoleApp>) -> bool| {
        let deadline = Instant::now() + Duration::from_secs(10);
        while Instant::now() < deadline && !done(harness) {
            harness.run_steps(1);
            std::thread::sleep(Duration::from_millis(20));
        }
        harness.run_steps(4);
    };
    for ((theme_name, theme), (lang_name, lang)) in themes.into_iter().zip(langs) {
        let namespace = format!("site-labo-{lang_name}");
        let labo = host::Host::start_with(&program, &rendezvous, &namespace, &["labo"]);
        let settings = Settings { lang, theme, namespace: namespace.clone() };
        let config = ReaderConfig { namespace, network: cam_protocol::network::Network::Machine { local_dir: Some(rendezvous.clone()) }, period: Duration::from_millis(200), timeout: Duration::from_secs(5), refused: None };
        let mut harness = Harness::builder().wgpu().with_size(sizes[0].1).build_eframe(move |cc| ConsoleApp::with_reader(cc, settings, config));
        let said = |wanted: String| move |harness: &Harness<'_, ConsoleApp>| harness.root().children_recursive().any(|node| node.accesskit_node().value().is_some_and(|value| value.contains(&wanted)));
        let button = |name: &'static str| move |harness: &Harness<'_, ConsoleApp>| harness.query_by_role_and_label(Role::Button, name).is_some();
        wait(&mut harness, &button("site"));
        harness.get_by_role_and_label(Role::Button, "site").click_accesskit();
        wait(&mut harness, &button("display-1"));
        harness.get_by_role_and_label(Role::Button, "display-1").click_accesskit();
        wait(&mut harness, &said("last".into()));
        harness.get_by_role_and_label(Role::Button, "Pause").click_accesskit();
        wait(&mut harness, &said(lang.pick("En pause : site.", "Paused: site.").into()));
        let path = folder.join(format!("console-labo-pause-{theme_name}-{lang_name}-1440x900.png"));
        harness.render().unwrap().save(&path).unwrap();
        println!("{}", path.display());
        harness.get_by_role_and_label(Role::Button, lang.pick("Déplacer", "Move")).click_accesskit();
        wait(&mut harness, &said(lang.pick("En route : display-1", "On its way: display-1").into()));
        // Once "labo" lists it and its panel is read there: the readings that follow the answer
        wait(&mut harness, &button("display-1"));
        let chosen = said(lang.pick("Choisissez un agent", "Choose an agent").into());
        wait(&mut harness, &|harness: &Harness<'_, ConsoleApp>| !chosen(harness));
        let path = folder.join(format!("console-labo-deplace-{theme_name}-{lang_name}-1440x900.png"));
        harness.render().unwrap().save(&path).unwrap();
        println!("{}", path.display());
        drop(harness);
        println!("{}", labo.stop().trim_end());
    }

    // The same host, its namespace read over Zenoh (it listens on 127.0.0.1:17486)
    if over_zenoh {
        let zenoh_host = host::Host::start_with(&program, &rendezvous, "site-zenoh", &["zenoh", "17486"]);
        let url = "zenoh://127.0.0.1:17486/site-zenoh";
        let settings = Settings { lang: Lang::Fr, theme: ThemeChoice::Light, namespace: url.into() };
        let config = ReaderConfig { period: Duration::from_millis(200), timeout: Duration::from_secs(5), ..ReaderConfig::of_text(url) };
        capture(settings, config, sizes[0].1, folder.join("console-zenoh-clair-fr-1440x900.png"));
        println!("{}", zenoh_host.stop().trim_end());
    }
    println!("{}", host.stop().trim_end());
    let _ = std::fs::remove_dir_all(&rendezvous);
}
