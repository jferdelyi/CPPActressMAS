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

use serde_json::{Value, json};
use std::io::{BufRead, BufReader};
#[cfg(unix)]
use std::os::unix::net::UnixListener;
#[cfg(windows)]
use uds_windows::UnixListener;
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::sync::atomic::{AtomicU32, Ordering};
use std::time::{Duration, Instant};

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
    cam_with(folder, &arguments.split_whitespace().collect::<Vec<_>>())
}

/// Run cam with its arguments as they are, one of them with spaces or quotes (a JSON) as a shell would pass it.
fn cam_with(folder: &Path, arguments: &[&str]) -> (String, i32) {
    let output = Command::new(env!("CARGO_BIN_EXE_cam")).args(arguments).env("CAM_LOCAL_DIR", folder).output().expect("cam runs");
    let text = String::from_utf8_lossy(&output.stdout).into_owned() + &String::from_utf8_lossy(&output.stderr);
    (text, output.status.code().unwrap_or(-1))
}

/// The raw answer of a cam command run with --json, asked again until it shows what is awaited (at most 10 s): an action
/// applies at a turn boundary, a message reaches its agent at its next turn.
fn json_until(folder: &Path, arguments: &[&str], awaited: impl Fn(&Value) -> bool) -> Value {
    let deadline = Instant::now() + Duration::from_secs(10);
    loop {
        let (text, code) = cam_with(folder, &[&["--json"], arguments].concat());
        let answer: Value = serde_json::from_str(text.trim()).unwrap_or(Value::Null);
        if (code == 0 && awaited(&answer)) || Instant::now() >= deadline {
            return answer;
        }
        std::thread::sleep(Duration::from_millis(50));
    }
}

/// The names of the agents in the answer to `agents`.
fn names(answer: &Value) -> Vec<String> {
    answer["agents"].as_array().map_or_else(Vec::new, |agents| agents.iter().filter_map(|agent| agent["name"].as_str().map(str::to_string)).collect())
}

/// The value of a labelled line of cam: « Rôle               : action » gives « action ».
fn field<'a>(text: &'a str, label: &str) -> Option<&'a str> {
    text.lines()
        .filter_map(|line| line.split_once(" : "))
        .find(|(name, _)| name.trim_end() == label)
        .map(|(_, value)| value)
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
    let (text, code) = cam(&folder, "--lang fr node list");
    assert_eq!(code, 2, "{text}");
    assert!(text.contains("commande inconnue : node list"), "{text}");
    let (text, code) = cam(&folder, "--lang en agent info site");
    assert_eq!(code, 2);
    assert!(text.contains("agent info needs the environment then the agent"), "{text}");
}

#[test]
fn cam_speaks_english_unless_french_is_asked() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "node list");
    assert_eq!(code, 2, "{text}");
    assert!(text.starts_with("cam: unknown command: node list"), "{text}");
    let (text, code) = cam(&folder, "--lang fr node list");
    assert_eq!(code, 2, "{text}");
    assert!(text.starts_with("cam : commande inconnue : node list"), "{text}");
    let (text, code) = cam(&folder, "-n nobody agent list site");
    assert_eq!(code, 1, "{text}");
    assert!(text.starts_with("cam: ") && !text.starts_with("cam : "), "{text}");
    let (text, code) = cam(&folder, "-n nobody env list");
    assert_eq!(code, 0, "{text}");
    assert_eq!(text.trim(), "No environment in namespace \"nobody\" on this machine.");
}

#[test]
fn the_help_and_the_version_exit_with_0() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "--lang fr --help");
    assert_eq!(code, 0);
    assert!(text.contains("cam env list") || text.contains("env list"), "{text}");
    let (text, code) = cam(&folder, "--lang fr --version");
    assert_eq!(code, 0);
    assert!(text.starts_with("cam 0.1.0 (cam-admin 1, envelope protobuf 1.2)"), "{text}");
}

#[test]
fn doctor_in_an_empty_namespace_warns_but_passes() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "--lang fr -n nobody doctor");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("attention  dossier de rendez-vous"), "{text}");
    assert!(text.contains("attention  versions d'enveloppe : aucun environnement annoncé"), "{text}");
    assert!(text.contains("5 vérifications sur 5 passent"), "{text}");
}

#[test]
fn an_empty_namespace_has_no_environment() {
    let folder = private_dir();
    let (text, code) = cam(&folder, "--lang fr -n nobody env list");
    assert_eq!(code, 0);
    assert_eq!(text.trim(), "Aucun environnement dans l'espace « nobody » sur cette machine.");
    let (text, code) = cam(&folder, "--lang fr -n nobody --json env list");
    assert_eq!((text.trim(), code), ("[]", 0));
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_lists_the_environment_its_agents_and_shows_one_agent() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-read");

    let (text, code) = cam(&folder, "--lang fr -n cli-read env list");
    assert_eq!(code, 0, "{text}");
    assert!(text.starts_with("NOM   AGENTS  ID\nsite  3"), "{text}");

    let (text, code) = cam(&folder, "--lang fr -n cli-read agent list site");
    assert_eq!(code, 0, "{text}");
    for name in ["sensor-1", "sensor-2", "sensor-3"] {
        assert!(text.contains(name), "{text}");
    }
    assert!(text.contains("vivant"), "{text}");

    let (text, code) = cam(&folder, "--lang fr -n cli-read agent info site sensor-2");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains(r#"Observables     : {"celsius":21.5}"#), "{text}");

    let (text, code) = cam(&folder, "--lang fr -n cli-read --json agent list site");
    assert_eq!(code, 0, "{text}");
    let answer: serde_json::Value = serde_json::from_str(text.trim()).unwrap();
    assert_eq!(answer["agents"].as_array().unwrap().len(), 3);

    let (text, code) = cam(&folder, "--lang fr -n cli-read -v env info site");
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

    let (text, code) = cam(&folder, "--lang fr -n cli-clients env list");
    assert_eq!(code, 0, "{text}");
    assert!(text.starts_with("NOM   AGENTS  ID\nsite  3"), "{text}");
    assert_eq!(text.lines().count(), 2, "{text}");
    for name in ["console", "desk"] {
        let (text, code) = cam(&folder, &format!("--lang fr -n cli-clients env info {name}"));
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
    let (text, code) = cam(&folder, "--lang fr -n cli-errors agent list nowhere");
    assert_eq!(code, 1, "{text}");
    assert!(text.contains("Aucun environnement « nowhere » dans l'espace « cli-errors ». `cam env list` les donne."), "{text}");
    let (text, code) = cam(&folder, "--lang fr -n cli-errors agent info site sensor-9");
    assert_eq!(code, 1, "{text}");
    assert!(text.contains("Aucun agent « sensor-9 » dans « site »."), "{text}");
    host.stop();
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn doctor_passes_on_a_running_system_and_warns_of_a_socket_left_by_a_dead_process() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-doctor");
    let (text, code) = cam(&folder, "--lang fr -n cli-doctor doctor");
    assert_eq!(code, 0, "{text}");
    assert!(text.contains("ok         administration : 1 environnement répond"), "{text}");
    assert!(text.contains("5 vérifications sur 5 passent"), "{text}");

    // A socket file whose process is gone: bound, then closed without being removed
    let stale = folder.join("cli-doctor").join("deadbeef-000.sock");
    drop(UnixListener::bind(&stale).unwrap());
    let (text, code) = cam(&folder, "--lang fr -n cli-doctor --report doctor");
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

#[test]
fn the_help_lists_the_actions_in_both_languages() {
    let folder = private_dir();
    for (lang, said) in [("fr", "n tours (défaut : 1)"), ("en", "n turns (default: 1)")] {
        let (text, code) = cam(&folder, &format!("--lang {lang} --help"));
        assert_eq!(code, 0, "{text}");
        for command in ["env pause <env>", "env step <env> [n]", "env create <env> <nom>", "env stop <env>", "type list <env>", "agent add <env> <type> <nom>", "agent move", "msg send"] {
            let command = if lang == "en" { command.replace("<nom>", "<name>") } else { command.to_string() };
            assert!(text.contains(&command), "{lang} {command}: {text}");
        }
        assert!(text.contains(said), "{lang}: {text}");
    }
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_pauses_an_environment_runs_it_turn_by_turn_and_resumes_it() {
    let folder = private_dir();
    let host = Host::start(&folder, "cli-pause");

    let (text, code) = cam(&folder, "--lang fr -n cli-pause env pause site");
    assert_eq!((text.trim(), code), ("En pause : site.", 0));
    let (text, code) = cam(&folder, "--lang fr -n cli-pause env info site");
    assert_eq!(code, 0, "{text}");
    assert_eq!((field(&text, "En pause"), field(&text, "Rôle")), (Some("oui"), Some("action")), "{text}");

    // Some turns, then held again: the raw answer says how many
    let (text, code) = cam(&folder, "--lang fr -n cli-pause env step site 3");
    assert_eq!((text.trim(), code), ("site : 3 tours, puis en pause.", 0));
    let (text, code) = cam(&folder, "--lang fr -n cli-pause --json env step site 2");
    assert_eq!(code, 0, "{text}");
    let answer: Value = serde_json::from_str(text.trim()).unwrap();
    assert_eq!((answer["op"].as_str(), answer["turns"].as_i64(), answer["paused"].as_bool()), (Some("step"), Some(2), Some(true)), "{answer}");
    let (text, code) = cam(&folder, "-n cli-pause --lang en env step site");
    assert_eq!((text.trim(), code), ("site: 1 turn, then paused.", 0));

    let (text, code) = cam(&folder, "--lang fr -n cli-pause env resume site");
    assert_eq!((text.trim(), code), ("Repris : site.", 0));
    let (text, code) = cam(&folder, "-n cli-pause --lang en env info site");
    assert_eq!(code, 0, "{text}");
    assert_eq!((field(&text, "Paused"), field(&text, "Role")), (Some("no"), Some("act")), "{text}");

    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_lists_the_types_adds_an_agent_with_its_state_and_removes_it() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-agents", &["labo"]);

    let (text, code) = cam(&folder, "--lang fr -n cli-agents type list site");
    assert_eq!(code, 0, "{text}");
    assert!(text.lines().any(|line| line == "Display"), "{text}");

    let (text, code) = cam_with(&folder, &["--lang", "fr", "-n", "cli-agents", "agent", "add", "site", "Display", "display-2", "--state", r#"{"last":"hi"}"#]);
    assert_eq!(code, 0, "{text}");
    assert!(text.starts_with("Ajouté : display-2 (Display) dans « site », id "), "{text}");
    let answer = json_until(&folder, &["-n", "cli-agents", "agent", "info", "site", "display-2"], |answer| answer["observables"]["last"] == "hi");
    assert_eq!((&answer["saved_state"], &answer["observables"]["last"]), (&json!({"last": "hi"}), &json!("hi")), "{answer}");

    let (text, code) = cam(&folder, "--lang fr -n cli-agents agent remove site display-2");
    assert_eq!((text.trim(), code), ("Retiré : display-2 de « site ».", 0));
    let answer = json_until(&folder, &["-n", "cli-agents", "agent", "list", "site"], |answer| !names(answer).contains(&"display-2".to_string()));
    assert!(!names(&answer).contains(&"display-2".to_string()) && names(&answer).contains(&"display-1".to_string()), "{answer}");

    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_creates_an_environment_through_the_program_of_another_and_stops_it() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-create", &["labo"]);
    let listed = |answer: &Value| answer.as_array().is_some_and(|environments| environments.iter().any(|environment| environment["name"] == "essai"));

    let (text, code) = cam(&folder, "--lang fr -n cli-create env create site essai");
    assert_eq!((text.trim(), code), ("Créé : « essai ».", 0));
    let answer = json_until(&folder, &["-n", "cli-create", "env", "list"], listed);
    assert!(listed(&answer), "{answer}");

    // A name online, and a program that gave its environment no factory, are refused
    let (text, code) = cam(&folder, "--lang fr -n cli-create env create site essai");
    assert_eq!((text.trim(), code), ("cam : Un environnement « essai » est déjà en ligne.", 1));
    let (text, code) = cam(&folder, "--lang en -n cli-create env create labo other");
    assert_eq!((text.trim(), code), ("cam: The program of \"labo\" creates no environment: it gave it no factory (set_environment_factory).", 1));

    let (text, code) = cam(&folder, "--lang fr -n cli-create env stop essai");
    assert_eq!((text.trim(), code), ("Arrêté : essai.", 0));
    let answer = json_until(&folder, &["-n", "cli-create", "env", "list"], |answer| answer.is_array() && !listed(answer));
    assert!(answer.is_array() && !listed(&answer), "{answer}");

    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_moves_an_agent_to_another_environment() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-move", &["labo"]);

    let (text, code) = cam(&folder, "--lang fr -n cli-move agent move site display-1 labo");
    assert_eq!((text.trim(), code), ("En route : display-1 de « site » vers « labo ».", 0));
    let answer = json_until(&folder, &["-n", "cli-move", "agent", "list", "labo"], |answer| names(answer).contains(&"display-1".to_string()));
    assert_eq!(names(&answer), vec!["display-1".to_string()], "{answer}");
    let answer = json_until(&folder, &["-n", "cli-move", "agent", "list", "site"], |answer| !names(answer).contains(&"display-1".to_string()));
    assert!(!names(&answer).contains(&"display-1".to_string()), "{answer}");

    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn cam_sends_a_text_or_json_message_to_an_agent() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-msg", &["labo"]);
    let info = ["-n", "cli-msg", "agent", "info", "site", "display-1"];

    let (text, code) = cam(&folder, "--lang fr -n cli-msg msg send site display-1 bonjour");
    assert_eq!((text.trim(), code), ("Envoyé à display-1 dans « site ».", 0));
    let answer = json_until(&folder, &info, |answer| answer["observables"]["last"] == "bonjour");
    assert_eq!(answer["observables"]["last"], "bonjour", "{answer}");

    // JSON goes as JSON with --as-json, as a text without: the agent sees an object, then a string
    let (text, code) = cam_with(&folder, &["--lang", "fr", "-n", "cli-msg", "msg", "send", "site", "display-1", r#"{"n":1}"#, "--as-json"]);
    assert_eq!(code, 0, "{text}");
    let answer = json_until(&folder, &info, |answer| answer["observables"]["last"] == json!({"n": 1}));
    assert_eq!(answer["observables"]["last"], json!({"n": 1}), "{answer}");
    let (text, code) = cam_with(&folder, &["--lang", "fr", "-n", "cli-msg", "msg", "send", "site", "display-1", r#"{"n":2}"#]);
    assert_eq!(code, 0, "{text}");
    let answer = json_until(&folder, &info, |answer| answer["observables"]["last"] == r#"{"n":2}"#);
    assert_eq!(answer["observables"]["last"], r#"{"n":2}"#, "{answer}");

    // A content with spaces that starts with a dash, after --; the raw output says what was sent
    let (text, code) = cam_with(&folder, &["--lang", "fr", "-n", "cli-msg", "--json", "msg", "send", "site", "display-1", "--", "-5 degrés"]);
    assert_eq!(code, 0, "{text}");
    let sent: Value = serde_json::from_str(text.trim()).unwrap();
    assert_eq!((sent["sent"].as_bool(), sent["encoding"].as_str()), (Some(true), Some("text")), "{sent}");
    let answer = json_until(&folder, &info, |answer| answer["observables"]["last"] == "-5 degrés");
    assert_eq!(answer["observables"]["last"], "-5 degrés", "{answer}");

    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn an_action_badly_aimed_exits_with_1_and_says_why() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-refused", &["labo"]);
    for (line, said) in [
        ("agent add site Nothing n-1", "« site » n'accepte pas le type « Nothing ». `cam type list site` les donne."),
        ("agent add site Display cam-admin", "Le nom cam-admin est réservé au service d'administration."),
        ("agent move site display-1 site", "display-1 est déjà dans « site »."),
        ("agent move site sensor-1 labo", "sensor-1 ne peut pas voyager : son type n'est pas enregistré (register_agent_type)."),
        ("agent move site display-1 nowhere", "Aucun environnement « nowhere » dans l'espace « cli-refused »."),
        ("agent remove site ghost", "Aucun agent « ghost » dans « site »."),
        ("msg send site ghost bonjour", "Aucun agent « ghost » dans « site »."),
    ] {
        let (text, code) = cam(&folder, &format!("--lang fr -n cli-refused {line}"));
        assert_eq!(code, 1, "{line}: {text}");
        assert!(text.contains(said), "{line}: {text}");
    }
    let (text, code) = cam(&folder, "--lang fr -n cli-refused env step site 0");
    assert_eq!(code, 2, "{text}");
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

/// Over a network, which reads by default (docs/ADMIN.md): an action refused, a message (not an action) delivered.
fn an_action_is_refused_and_a_message_delivered_over(folder: &Path, url: &str) {
    let (text, code) = cam(folder, &format!("--lang fr --url {url} env pause site"));
    assert_eq!(code, 1, "{text}");
    assert!(text.contains("« site » refuse pause : ce client n'a que le rôle lecture."), "{text}");
    let (text, code) = cam(folder, &format!("--lang fr --url {url} env info site"));
    assert_eq!(code, 0, "{text}");
    assert_eq!((field(&text, "En pause"), field(&text, "Rôle")), (Some("non"), Some("lecture")), "{text}");
    let (text, code) = cam(folder, &format!("--lang fr --url {url} msg send site display-1 bonjour"));
    assert_eq!((text.trim(), code), ("Envoyé à display-1 dans « site ».", 0));
    let answer = json_until(folder, &["--url", url, "agent", "info", "site", "display-1"], |answer| answer["observables"]["last"] == "bonjour");
    assert_eq!(answer["observables"]["last"], "bonjour", "{answer}");
}

#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn an_action_is_refused_and_a_message_delivered_over_zenoh() {
    // The host listens on 127.0.0.1:17489
    let folder = private_dir();
    let host = Host::start_with(&folder, "cli-zenoh-act", &["zenoh", "17489", "labo"]);
    an_action_is_refused_and_a_message_delivered_over(&folder, "zenoh://127.0.0.1:17489/cli-zenoh-act");
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host built with MQTT and a broker: CAM_ADMIN_HOST, CAM_MQTT_HOST, CAM_MQTT_PORT (rust.cam.mqtt)"]
fn an_action_is_refused_and_a_message_delivered_over_mqtt() {
    let (Ok(broker), Ok(port)) = (std::env::var("CAM_MQTT_HOST"), std::env::var("CAM_MQTT_PORT")) else {
        println!("SKIP: CAM_MQTT_HOST and CAM_MQTT_PORT are not set; the MQTT tests need a broker");
        return;
    };
    let namespace = format!("cli-mqtt-act-{}", std::process::id());
    let folder = private_dir();
    let host = Host::start_with(&folder, &namespace, &["mqtt", &broker, &port, "labo"]);
    an_action_is_refused_and_a_message_delivered_over(&folder, &format!("mqtt://{broker}:{port}/{namespace}"));
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}
