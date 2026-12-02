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
//! and at the smallest size, from the site of the window tests; the focus of the keyboard on a card; given the C++
//! admin host of tests/rust/, the window that reads it, a sensor chosen.
//!   cargo run -p cam-console --example captures -- <folder> [<cam_admin_host>]

#[cfg(unix)]
#[path = "../tests/fixtures/host.rs"]
mod host;
#[cfg(unix)]
#[path = "../tests/fixtures/site.rs"]
mod site;

#[cfg(unix)]
fn main() {
    use cam_console::app::{ConsoleApp, Settings, Source, ThemeChoice};
    use cam_console::model::Lang;
    use cam_console::reader::ReaderConfig;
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
    let rendezvous = PathBuf::from("/tmp").join(format!("cam-console-captures-{}", std::process::id()));
    std::fs::create_dir_all(&rendezvous).unwrap();
    let host = host::Host::start(&program, &rendezvous, "site-reel");
    for (size_name, size) in sizes {
        for ((theme_name, theme), (lang_name, lang)) in themes.into_iter().zip(langs) {
            let settings = Settings { lang, theme, namespace: "site-reel".into() };
            let config = ReaderConfig { namespace: "site-reel".into(), local_dir: Some(rendezvous.clone()), period: Duration::from_millis(200), timeout: Duration::from_secs(5) };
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
            let path = folder.join(format!("console-reel-{theme_name}-{lang_name}-{size_name}.png"));
            harness.render().unwrap().save(&path).unwrap();
            println!("{}", path.display());
        }
    }
    println!("{}", host.stop().trim_end());
    let _ = std::fs::remove_dir_all(&rendezvous);
}

#[cfg(not(unix))]
fn main() {
    eprintln!("captures: the console reads the loopback of the machine, not supported on this platform yet");
    std::process::exit(1);
}
