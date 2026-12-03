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

//! The `cam` program as a user runs it: its output and its exit code. The tests that need a C++ environment run the
//! admin host of tests/rust/admin_host.cpp (CAM_ADMIN_HOST, set by ctest rust.cam) and are ignored by a plain
//! `cargo test`; each test has a rendezvous folder of its own (CAM_LOCAL_DIR).

use std::io::{BufRead, BufReader};
#[cfg(unix)]
use std::os::unix::net::UnixListener;
#[cfg(windows)]
use uds_windows::UnixListener;
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::sync::atomic::{AtomicU32, Ordering};

/// A rendezvous folder of the test alone, short enough for a socket path, removed at the end of the test.
struct Folder(PathBuf);

impl std::ops::Deref for Folder {
    type Target = Path;

    fn deref(&self) -> &Path {
        &self.0
    }
}

impl Drop for Folder {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}

fn private_dir() -> Folder {
    static COUNTER: AtomicU32 = AtomicU32::new(0);
    let folder = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-cli-{}-{}", std::process::id(), COUNTER.fetch_add(1, Ordering::Relaxed)));
    let _ = std::fs::remove_dir_all(&folder);
    std::fs::create_dir_all(&folder).unwrap();
    Folder(folder)
}

/// Run cam with its arguments: its output (standard output then error) and its exit code.
fn cam(folder: &Path, arguments: &str) -> (String, i32) {
    let output = Command::new(env!("CARGO_BIN_EXE_cam"))
        .args(arguments.split_whitespace())
        .env("CAM_LOCAL_DIR", folder)
        .output()
        .expect("cam runs");
    let text = String::from_utf8_lossy(&output.stdout).into_owned() + &String::from_utf8_lossy(&output.stderr);
    (text, output.status.code().unwrap_or(-1))
}

struct Host {
    child: Child,
    stdin: Option<ChildStdin>,
    stdout: BufReader<ChildStdout>,
}

impl Host {
    fn start(folder: &Path, namespace: &str) -> Self {
        Self::start_with(folder, namespace, &[])
    }

    /// Started with more arguments: `zenoh <port>` to join Zenoh, listening on 127.0.0.1:<port>.
    fn start_with(folder: &Path, namespace: &str, arguments: &[&str]) -> Self {
        let program = std::env::var_os("CAM_ADMIN_HOST").expect("needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)");
        let mut child = Command::new(program).arg(namespace).args(arguments).env("CAM_LOCAL_DIR", folder).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
        let stdin = child.stdin.take();
        let mut stdout = BufReader::new(child.stdout.take().unwrap());
        let mut line = String::new();
        stdout.read_line(&mut line).unwrap();
        assert!(line.starts_with("ready "), "the host said {line:?}");
        Self { child, stdin, stdout }
    }

    fn stop(mut self) -> String {
        drop(self.stdin.take());
        let mut output = String::new();
        for line in (&mut self.stdout).lines() {
            output.push_str(&line.unwrap());
            output.push('\n');
        }
        assert!(self.child.wait().unwrap().success(), "{output}");
        output
    }
}

#[test]
fn a_badly_written_command_exits_with_2_and_says_why() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "node list");
    assert_eq!(code, 2, "{text}");
    assert!(text.contains("commande inconnue : node list"), "{text}");
    let (text, code) = cam(&folder, "--lang en agent info site");
    assert_eq!(code, 2);
    assert!(text.contains("agent info needs the environment then the agent"), "{text}");
}

#[test]
fn the_help_and_the_version_exit_with_0() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "--help");
    assert_eq!(code, 0);
    assert!(text.contains("cam env list") || text.contains("env list"), "{text}");
    let (text, code) = cam(&folder, "--version");
    assert_eq!(code, 0);
    assert!(text.starts_with("cam 0.1.0 (cam-admin 1, envelope protobuf 1.2)"), "{text}");
}

#[test]
fn doctor_in_an_empty_namespace_warns_but_passes() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "-n nobody doctor");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("attention  dossier de rendez-vous"), "{text}");
    assert!(text.contains("attention  versions d'enveloppe : aucun environnement annoncé"), "{text}");
    assert!(text.contains("5 vérifications sur 5 passent"), "{text}");
}

#[test]
fn an_empty_namespace_has_no_environment() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "-n nobody env list");
    assert_eq!(code, 0);
    assert_eq!(text.trim(), "Aucun environnement dans l'espace « nobody » sur cette machine.");
    let (text, code) = cam(&folder, "-n nobody --json env list");
    assert_eq!((text.trim(), code), ("[]", 0));
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_lists_the_environment_its_agents_and_shows_one_agent() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-read");

    let (text, code) = cam(&folder, "-n cli-read env list");
    assert_eq!(code, 0, "{text}");
    assert!(text.starts_with("NOM   AGENTS  ID\nsite  3"), "{text}");

    let (text, code) = cam(&folder, "-n cli-read agent list site");
    assert_eq!(code, 0, "{text}");
    for name in ["sensor-1", "sensor-2", "sensor-3"] {
        assert!(text.contains(name), "{text}");
    }
    assert!(text.contains("vivant"), "{text}");

    let (text, code) = cam(&folder, "-n cli-read agent info site sensor-2");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains(r#"Observables     : {"celsius":21.5}"#), "{text}");

    let (text, code) = cam(&folder, "-n cli-read --json agent list site");
    assert_eq!(code, 0, "{text}");
    let answer: serde_json::Value = serde_json::from_str(text.trim()).unwrap();
    assert_eq!(answer["agents"].as_array().unwrap().len(), 3);

    let (text, code) = cam(&folder, "-n cli-read -v env info site");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("Mode               : parallèle") && text.contains("Statistiques du transport :"), "{text}");

    let (text, code) = cam(&folder, "-n cli-read --lang en agent list site");
    assert_eq!(code, 0);
    assert!(text.starts_with("NAME") && text.contains("alive"), "{text}");

    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_lists_no_client_while_others_run_beside_the_environment() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-clients");
    // A console of the namespace (a Rust client) and a C++ client alone in its process, both running
    let config = cam_protocol::admin::ClientConfig {
        namespace: "cli-clients".into(),
        name: "console".into(),
        network: cam_protocol::network::Network::Machine { local_dir: Some(folder.to_path_buf()) },
        ..cam_protocol::admin::ClientConfig::default()
    };
    let console = cam_protocol::admin::AdminClient::join(config).unwrap();
    let desk = Host::start_with(&folder, "cli-clients", &["client"]);

    let (text, code) = cam(&folder, "-n cli-clients env list");
    assert_eq!(code, 0, "{text}");
    assert!(text.starts_with("NOM   AGENTS  ID\nsite  3"), "{text}");
    assert_eq!(text.lines().count(), 2, "{text}");
    for name in ["console", "desk"] {
        let (text, code) = cam(&folder, &format!("-n cli-clients env info {name}"));
        assert_eq!(code, 1, "{text}");
        assert!(text.contains(&format!("Aucun environnement « {name} »")), "{text}");
    }

    // Neither the environment nor the C++ client listed the console, the other client or a command of cam
    console.leave();
    let output = desk.stop();
    assert!(output.contains("others 1 site\n"), "{output}");
    let output = host.stop();
    assert!(output.contains("others 0\n"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn an_unknown_environment_or_agent_exits_with_1_and_says_what_to_do() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-errors");
    let (text, code) = cam(&folder, "-n cli-errors agent list nowhere");
    assert_eq!(code, 1, "{text}");
    assert!(text.contains("Aucun environnement « nowhere » dans l'espace « cli-errors ». `cam env list` les donne."), "{text}");
    let (text, code) = cam(&folder, "-n cli-errors agent info site sensor-9");
    assert_eq!(code, 1, "{text}");
    assert!(text.contains("Aucun agent « sensor-9 » dans « site »."), "{text}");
    host.stop();
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn doctor_passes_on_a_running_system_and_warns_of_a_socket_left_by_a_dead_process() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-doctor");
    let (text, code) = cam(&folder, "-n cli-doctor doctor");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("ok         administration : 1 environnement répond"), "{text}");
    assert!(text.contains("5 vérifications sur 5 passent"), "{text}");

    // A socket file whose process is gone: bound, then closed without being removed
    let stale = folder.join("cli-doctor").join("deadbeef-000.sock");
    drop(UnixListener::bind(&stale).unwrap());
    let (text, code) = cam(&folder, "-n cli-doctor --report doctor");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("attention  sockets : 1 processus à l'écoute ; laissées par un processus arrêté : deadbeef-000.sock"), "{text}");
    assert!(text.contains("Rapport") && text.contains("platform") && text.contains("environment site"), "{text}");

    let (text, _) = cam(&folder, "-n cli-doctor --lang en doctor");
    assert!(text.contains("All 5 checks passed"), "{text}");
    host.stop();
}

#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn cam_lists_a_cpp_host_and_doctor_checks_it_over_zenoh() {
    // The host listens on 127.0.0.1:17482; cam reaches it by its URL, then by CAM_URL, as a person does
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-zenoh", &["zenoh", "17482"]);
    let (text, code) = cam(&folder, "--lang en --url zenoh://127.0.0.1:17482/cli-zenoh env list");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("site") && text.contains('3'), "{text}");
    let output = Command::new(env!("CARGO_BIN_EXE_cam"))
        .args(["--lang", "en", "doctor"])
        .env("CAM_URL", "zenoh://127.0.0.1:17482/cli-zenoh")
        .env("CAM_LOCAL_DIR", &*folder)
        .output()
        .expect("cam runs");
    let text = String::from_utf8_lossy(&output.stdout).into_owned();
    assert_eq!(output.status.code(), Some(0), "{text}");
    assert!(text.contains("network : Zenoh · tcp/127.0.0.1:17482: joined"), "{text}");
    assert!(text.contains("All 4 checks passed"), "{text}");
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs nothing but a closed port, run with the Zenoh tests (rust.cam.zenoh)"]
fn a_zenoh_peer_not_reached_exits_with_1_and_names_the_network_over_zenoh() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "--lang en --url zenoh://127.0.0.1:17483/cli-zenoh env list");
    assert_eq!(code, 1, "{text}");
    assert!(text.contains("Network not reached: no zenoh peer reached at tcp/127.0.0.1:17483"), "{text}");
}
