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

//! Two clients of the tools on MQTT, without any C++, through the broker that CAM_MQTT_HOST and CAM_MQTT_PORT give
//! (the isolated broker of the C++ tests): one finds the other by its retained presence, then sees it leave; a client
//! that dies without leaving is seen gone through its last will. Without a broker, the tests say SKIP, as the MQTT tests
//! of the C++; run by ctest (rust.cam.mqtt), which reports them skipped. A broker that nobody runs needs none: that test
//! runs everywhere.

use cam_protocol::ErrorKind;
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::network::Network;
use std::io::{BufRead, BufReader, Write};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

/// The URL of the broker of the tests and a namespace of this run alone (two machines may share the broker).
fn broker() -> Option<(String, String)> {
    let host = std::env::var("CAM_MQTT_HOST").ok()?;
    let port = std::env::var("CAM_MQTT_PORT").ok()?;
    let namespace = format!("rs-mqtt-{:x}", cam_protocol::identity::random_u64() & 0xFF_FFFF);
    Some((format!("mqtt://{host}:{port}/{namespace}"), namespace))
}

fn join(url: &str, name: &str) -> AdminClient {
    let parsed = Network::parse(url).unwrap();
    AdminClient::join(ClientConfig { namespace: parsed.namespace.unwrap(), name: name.into(), network: parsed.network, ..ClientConfig::default() }).unwrap()
}

/// Discover until the condition holds, at most five seconds.
fn discover_until(client: &mut AdminClient, condition: impl Fn(&AdminClient) -> bool) -> bool {
    let deadline = Instant::now() + Duration::from_secs(5);
    while Instant::now() < deadline {
        client.discover(Duration::from_millis(100), Duration::from_millis(500));
        if condition(client) {
            return true;
        }
    }
    false
}

#[test]
#[ignore = "needs an MQTT broker: CAM_MQTT_HOST and CAM_MQTT_PORT, run by ctest (rust.cam.mqtt)"]
fn two_clients_meet_then_one_sees_the_other_leave_over_mqtt() {
    let Some((url, _)) = broker() else {
        println!("SKIP: CAM_MQTT_HOST and CAM_MQTT_PORT are not set; the MQTT tests need a broker");
        return;
    };
    let first = join(&url, "premier");
    let mut second = join(&url, "second");

    // Its presence, retained by the broker: the presence of a client, heard (the discovery ends well before its deadline)
    // but listed nowhere as an environment
    let first_node = first.node_id().to_string();
    assert!(discover_until(&mut second, |client| client.linked_nodes().contains(&first_node)), "{:?}", second.linked_nodes());
    let started = Instant::now();
    second.discover(Duration::from_millis(100), Duration::from_secs(5));
    assert!(started.elapsed() < Duration::from_secs(3), "{:?}", started.elapsed());
    assert!(second.environments().is_empty(), "{:?}", second.environments());

    // Offline, then its retained presence cleared: a newcomer does not see it either
    first.leave();
    assert!(discover_until(&mut second, |client| !client.linked_nodes().contains(&first_node)), "{:?}", second.linked_nodes());
    let mut third = join(&url, "troisieme");
    third.discover(Duration::from_millis(300), Duration::from_secs(1));
    assert!(!third.linked_nodes().contains(&first_node), "{:?}", third.linked_nodes());
    second.leave();
    third.leave();
}

#[test]
#[ignore = "needs an MQTT broker: CAM_MQTT_HOST and CAM_MQTT_PORT, run by ctest (rust.cam.mqtt)"]
fn a_client_that_dies_is_seen_gone_through_its_last_will_over_mqtt() {
    let Some((url, _)) = broker() else {
        println!("SKIP: CAM_MQTT_HOST and CAM_MQTT_PORT are not set; the MQTT tests need a broker");
        return;
    };
    let mut watcher = join(&url, "veilleur");

    // The test binary again, as the client that dies: it joins, says its ids, then waits for a line
    let mut child = Command::new(std::env::current_exe().unwrap())
        .args(["--exact", "a_client_that_dies_without_leaving_over_mqtt", "--include-ignored", "--nocapture"])
        .env("CAM_MQTT_DYING_URL", &url)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .spawn()
        .unwrap();
    let mut lines = BufReader::new(child.stdout.take().unwrap()).lines();
    let ids = lines.by_ref().map_while(Result::ok).find_map(|line| line.strip_prefix("joined ").map(str::to_string)).unwrap();
    let (id, node) = ids.split_once(' ').unwrap();
    assert!(discover_until(&mut watcher, |client| client.linked_nodes().contains(&node.to_string())), "{:?}", watcher.linked_nodes());
    assert!(watcher.environments().iter().all(|seen| seen.id != id), "{:?}", watcher.environments());

    // It dies without leaving: only the last will that the broker holds says that it is gone
    writeln!(child.stdin.take().unwrap()).unwrap();
    assert!(child.wait().is_ok());
    assert!(discover_until(&mut watcher, |client| !client.linked_nodes().contains(&node.to_string())), "{:?}", watcher.linked_nodes());
    watcher.leave();
}

/// The client that dies, started by the test above: nothing to do when run alone.
#[test]
#[ignore = "started by a_client_that_dies_is_seen_gone_through_its_last_will_over_mqtt"]
fn a_client_that_dies_without_leaving_over_mqtt() {
    let Ok(url) = std::env::var("CAM_MQTT_DYING_URL") else {
        return;
    };
    let client = join(&url, "mourant");
    println!("joined {} {}", client.id(), client.node_id());
    let mut line = String::new();
    std::io::stdin().read_line(&mut line).unwrap();
    // Ends the process at once: no destructor runs, the client neither leaves nor disconnects
    std::process::exit(0);
}

#[test]
fn a_broker_that_nobody_runs_is_refused_in_time() {
    let started = Instant::now();
    let parsed = Network::parse("mqtt://127.0.0.1:1/rs-mqtt-alone").unwrap();
    let config = ClientConfig { namespace: "rs-mqtt-alone".into(), network: parsed.network, connect_timeout: Duration::from_secs(2), ..ClientConfig::default() };
    assert_eq!(AdminClient::join(config).err().map(|error| error.kind), Some(ErrorKind::Unreachable));
    assert!(started.elapsed() < Duration::from_secs(5), "{:?}", started.elapsed());
}
