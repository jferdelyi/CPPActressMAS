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

//! The client against a real C++ environment on the machine bus: the admin host of tests/rust/admin_host.cpp, three
//! sensors in an environment "site". Run by ctest (rust.cam), which builds the host and names it in CAM_ADMIN_HOST;
//! ignored by a plain `cargo test`.

#[cfg(unix)]
#[path = "../../support/certificates.rs"]
mod certificates;
#[path = "../../support/temporary_folder.rs"]
mod temporary_folder;

use cam_protocol::ErrorKind;
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::network::Network;
use serde_json::{Value, json};
use std::io::{BufRead, BufReader, Write};
use std::path::Path;
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};
use std::time::{Duration, Instant};
use temporary_folder::TemporaryFolder;

const NEEDS_HOST: &str = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)";

/// A rendezvous folder of the test alone, short enough for a socket path.
fn private_dir() -> TemporaryFolder {
    let folder = TemporaryFolder::new(cam_protocol::machine_bus::short_temp_dir().join(format!("cam-rs-{}-{:x}", std::process::id(), cam_protocol::identity::random_u64() & 0xFFFF_FFFF)));
    std::fs::create_dir_all(&folder).unwrap();
    folder
}

struct Host {
    child: Child,
    stdin: Option<ChildStdin>,
    stdout: BufReader<ChildStdout>,
    id: String,
}

impl Host {
    fn start(local_dir: &Path, namespace: &str) -> Self {
        Self::start_with(local_dir, namespace, &[])
    }

    /// Started with more arguments: `zenoh <port>` to join Zenoh, listening on 127.0.0.1:<port>.
    fn start_with(local_dir: &Path, namespace: &str, arguments: &[&str]) -> Self {
        let program = std::env::var_os("CAM_ADMIN_HOST").expect(NEEDS_HOST);
        let mut child = Command::new(program).arg(namespace).args(arguments).env("CAM_LOCAL_DIR", local_dir).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().expect("the admin host starts");
        let stdin = child.stdin.take();
        let mut stdout = BufReader::new(child.stdout.take().unwrap());
        let mut line = String::new();
        stdout.read_line(&mut line).unwrap();
        let id = line.trim().strip_prefix("ready ").unwrap_or_else(|| panic!("the host said {line:?}")).to_string();
        Self { child, stdin, stdout, id }
    }

    /// Close its standard input; it stops and prints the counters of its endpoint.
    fn stop(mut self) -> String {
        if let Some(mut stdin) = self.stdin.take() {
            stdin.flush().unwrap();
        }
        let mut output = String::new();
        for line in (&mut self.stdout).lines() {
            output.push_str(&line.unwrap());
            output.push('\n');
        }
        assert!(self.child.wait().unwrap().success(), "{output}");
        output
    }
}

fn request(operation: &str) -> Value {
    json!({"cam-admin": 1, "op": operation})
}

fn join(local_dir: &Path, namespace: &str) -> AdminClient {
    AdminClient::join(ClientConfig { namespace: namespace.into(), network: Network::Machine { local_dir: Some(local_dir.to_path_buf()) }, ..ClientConfig::default() }).unwrap()
}

/// Discover until an environment shows up, at most five seconds.
fn discover_one(client: &mut AdminClient) {
    let deadline = Instant::now() + Duration::from_secs(5);
    while client.environments().is_empty() && Instant::now() < deadline {
        client.discover(Duration::from_millis(100), Duration::from_secs(1));
    }
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn the_client_reads_the_environment_its_agents_and_one_agent_of_a_cpp_host() {
    let folder = private_dir();
    let host = Host::start(&folder, "rs-read");
    let mut client = join(&folder, "rs-read");
    discover_one(&mut client);
    let environments = client.environments();
    assert_eq!(environments.len(), 1, "{environments:?}");
    assert_eq!(environments[0].id, host.id);
    assert_eq!(environments[0].name, "site");
    assert_eq!(client.find("site").unwrap().id, host.id);
    assert_eq!(client.find(&host.id[..8]).unwrap().id, host.id);

    let environment = client.ask(&host.id, &request("environment"), Duration::from_secs(5)).unwrap();
    assert_eq!(environment["name"], "site");
    assert_eq!(environment["agents"], 3);
    let agents = client.ask(&host.id, &request("agents"), Duration::from_secs(5)).unwrap();
    let mut names: Vec<&str> = agents["agents"].as_array().unwrap().iter().map(|agent| agent["name"].as_str().unwrap()).collect();
    names.sort_unstable();
    assert_eq!(names, ["sensor-1", "sensor-2", "sensor-3"]);
    let first = &agents["agents"].as_array().unwrap()[0];
    let mut one = request("agent");
    one["id"] = first["id"].clone();
    let agent = client.ask(&host.id, &one, Duration::from_secs(5)).unwrap();
    assert!(agent["observables"]["celsius"].is_number(), "{agent}");
    assert_eq!(agent["saved_state"], agent["observables"]);

    client.leave();
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0 out_of_order 0"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn the_client_sees_a_host_that_starts_after_it() {
    let folder = private_dir();
    let mut client = join(&folder, "rs-late");
    client.discover(Duration::from_millis(50), Duration::from_millis(200));
    assert!(client.environments().is_empty());
    let host = Host::start(&folder, "rs-late");
    discover_one(&mut client);
    assert_eq!(client.environments().first().map(|environment| environment.id.clone()), Some(host.id.clone()));
    let agents = client.ask(&host.id, &request("agents"), Duration::from_secs(5)).unwrap();
    assert_eq!(agents["agents"].as_array().unwrap().len(), 3);
    client.leave();
    host.stop();
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn an_unknown_environment_is_refused_without_a_request_and_an_unknown_operation_is_answered() {
    let folder = private_dir();
    let host = Host::start(&folder, "rs-errors");
    let mut client = join(&folder, "rs-errors");
    discover_one(&mut client);
    assert_eq!(client.ask("no-such-environment", &request("agents"), Duration::from_secs(1)).unwrap_err().kind, ErrorKind::UnknownEnvironment);
    assert_eq!(client.find("nowhere").unwrap_err().kind, ErrorKind::UnknownEnvironment);
    let answer = client.ask(&host.id, &request("freeze"), Duration::from_secs(5)).unwrap();
    assert_eq!(answer["error"], "unknown operation freeze");
    client.leave();
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0"), "{output}");
}

/// Against a C++ client alone in its process ("client" given to the host): the discovery ends well before its deadline,
/// no environment is listed nor found, and the C++ client lists none either, the Rust client included.
fn a_cpp_client_alone_is_heard_and_listed_nowhere(host: Host, mut client: AdminClient) {
    let started = Instant::now();
    client.discover(Duration::from_millis(100), Duration::from_secs(5));
    assert!(started.elapsed() < Duration::from_secs(3), "{:?}", started.elapsed());
    assert_eq!(client.linked_nodes().len(), 1, "{:?}", client.linked_nodes());
    assert!(client.environments().is_empty(), "{:?}", client.environments());
    assert_eq!(client.find("desk").unwrap_err().kind, ErrorKind::UnknownEnvironment);
    assert_eq!(client.ask(&host.id, &request("agents"), Duration::from_secs(1)).unwrap_err().kind, ErrorKind::UnknownEnvironment);
    client.leave();
    let output = host.stop();
    assert!(output.contains("others 0\n"), "{output}");
}

#[test]
#[ignore = "needs the C++ admin host: CAM_ADMIN_HOST, set by ctest (rust.cam)"]
fn a_cpp_client_alone_in_its_process_is_heard_and_listed_nowhere() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "rs-client", &["client"]);
    let client = join(&folder, "rs-client");
    a_cpp_client_alone_is_heard_and_listed_nowhere(host, client);
}

#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn a_cpp_client_alone_in_its_process_is_heard_and_listed_nowhere_over_zenoh() {
    let folder = private_dir();
    let host = Host::start_with(&folder, "rs-zenoh-client", &["zenoh", "17506", "client"]);
    let network = Network::parse("zenoh://127.0.0.1:17506/rs-zenoh-client").unwrap().network;
    let client = AdminClient::join(ClientConfig { namespace: "rs-zenoh-client".into(), network, ..ClientConfig::default() }).unwrap();
    a_cpp_client_alone_is_heard_and_listed_nowhere(host, client);
}

#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn the_client_reads_a_cpp_host_over_zenoh() {
    // The host listens on 127.0.0.1:17505 (the meeting point of its NetworkConfig); the client connects there, as
    // cam --url zenoh://127.0.0.1:17505/rs-zenoh-host does
    let folder = private_dir();
    let host = Host::start_with(&folder, "rs-zenoh-host", &["zenoh", "17505"]);
    let network = Network::parse("zenoh://127.0.0.1:17505/rs-zenoh-host").unwrap().network;
    let mut client = AdminClient::join(ClientConfig { namespace: "rs-zenoh-host".into(), network, ..ClientConfig::default() }).unwrap();
    discover_one(&mut client);
    let environments = client.environments();
    assert_eq!(environments.len(), 1, "{environments:?}");
    assert_eq!((environments[0].id.as_str(), environments[0].name.as_str()), (host.id.as_str(), "site"));

    let agents = client.ask(&host.id, &request("agents"), Duration::from_secs(5)).unwrap();
    let mut names: Vec<&str> = agents["agents"].as_array().unwrap().iter().map(|agent| agent["name"].as_str().unwrap()).collect();
    names.sort_unstable();
    assert_eq!(names, ["sensor-1", "sensor-2", "sensor-3"]);
    let mut one = request("agent");
    one["id"] = agents["agents"][0]["id"].clone();
    let agent = client.ask(&host.id, &one, Duration::from_secs(5)).unwrap();
    assert!(agent["observables"]["celsius"].is_number(), "{agent}");

    client.leave();
    let output = host.stop();
    assert!(output.contains("rejected 0 lost 0 duplicates 0 out_of_order 0"), "{output}");
}

#[cfg(unix)]
#[test]
#[ignore = "needs the C++ admin host built with Zenoh: CAM_ADMIN_HOST, set by ctest (rust.cam.zenoh)"]
fn the_client_reads_a_cpp_host_with_certificates_over_zenoh() {
    let folder = private_dir();
    let keys = folder.join("certificates");
    certificates::make(&keys);
    let host = Host::start_with(&folder, "rs-zenoh-tls-host", &["zenoh-tls", "17516", &keys.display().to_string()]);
    let join = |query: &str| {
        let network = Network::parse(&format!("zenoh://127.0.0.1:17516/rs-zenoh-tls-host{query}")).unwrap().network;
        AdminClient::join(ClientConfig { namespace: "rs-zenoh-tls-host".into(), network, connect_timeout: Duration::from_millis(1500), ..ClientConfig::default() })
    };
    assert_eq!(join("").err().map(|error| error.kind), Some(ErrorKind::Unreachable));
    assert_eq!(join(&format!("?{}", certificates::query(&keys, "stranger"))).err().map(|error| error.kind), Some(ErrorKind::Unreachable));

    let mut client = join(&format!("?{}", certificates::query(&keys, "elsewhere"))).unwrap();
    discover_one(&mut client);
    let agents = client.ask(&host.id, &request("agents"), Duration::from_secs(5)).unwrap();
    assert_eq!(agents["agents"].as_array().map(Vec::len), Some(3), "{agents}");
    client.leave();
    host.stop();
}

/// The broker of the MQTT tests (CAM_MQTT_HOST, CAM_MQTT_PORT), or nothing: the test then says SKIP.
fn mqtt_broker() -> Option<(String, String)> {
    Some((std::env::var("CAM_MQTT_HOST").ok()?, std::env::var("CAM_MQTT_PORT").ok()?))
}

#[test]
#[ignore = "needs the C++ admin host built with MQTT and a broker: CAM_ADMIN_HOST, CAM_MQTT_HOST, CAM_MQTT_PORT (rust.cam.mqtt)"]
fn the_client_reads_a_cpp_host_then_sees_its_last_will_over_mqtt() {
    let Some((host_name, port)) = mqtt_broker() else {
        println!("SKIP: CAM_MQTT_HOST and CAM_MQTT_PORT are not set; the MQTT tests need a broker");
        return;
    };
    let namespace = format!("rs-mqtt-host-{:x}", cam_protocol::identity::random_u64() & 0xFF_FFFF);
    let folder = private_dir();
    let mut host = Host::start_with(&folder, &namespace, &["mqtt", &host_name, &port]);
    let network = Network::parse(&format!("mqtt://{host_name}:{port}/{namespace}")).unwrap().network;
    let mut client = AdminClient::join(ClientConfig { namespace: namespace.clone(), network, ..ClientConfig::default() }).unwrap();
    discover_one(&mut client);
    let environments = client.environments();
    assert_eq!(environments.len(), 1, "{environments:?}");
    assert_eq!((environments[0].id.as_str(), environments[0].name.as_str()), (host.id.as_str(), "site"));
    let agents = client.ask(&host.id, &request("agents"), Duration::from_secs(5)).unwrap();
    assert_eq!(agents["agents"].as_array().map(Vec::len), Some(3), "{agents}");

    // The host killed: the broker sends its last will, the presence offline of its node, and its environment goes
    host.child.kill().unwrap();
    host.child.wait().unwrap();
    let deadline = Instant::now() + Duration::from_secs(90);
    while !client.environments().is_empty() && Instant::now() < deadline {
        client.discover(Duration::from_millis(200), Duration::from_secs(1));
    }
    assert!(client.environments().is_empty(), "{:?}", client.environments());
    client.leave();
}
