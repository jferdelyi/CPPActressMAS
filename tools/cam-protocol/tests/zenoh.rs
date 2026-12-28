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

//! Two clients of the tools on Zenoh, without any C++: peers on 127.0.0.1 (ports 17500 to 17504, 17513 to 17515), no
//! multicast. One finds the other by its liveliness token and its presence, then sees it leave; a peer that nobody
//! listens to is refused in time; doctor examines a namespace on Zenoh; an environment that leaves its process, as the
//! C++ declares them, is gone while its process stays. The C++ side is in tests/host.rs (the tests
//! named `over_zenoh`).

#[cfg(unix)]
#[path = "../../support/certificates.rs"]
mod certificates;
#[cfg(unix)]
#[path = "../../support/temporary_folder.rs"]
mod temporary_folder;

use cam_protocol::ErrorKind;
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::doctor::{CheckName, Status, checks, examine};
use cam_protocol::lang::Lang;
use cam_protocol::network::{Network, ZenohMode, ZenohOptions};
use std::time::{Duration, Instant};

fn zenoh(listen: &[&str], connect: &[&str]) -> Network {
    Network::Zenoh(ZenohOptions { mode: ZenohMode::Peer, connect: connect.iter().map(|point| point.to_string()).collect(), listen: listen.iter().map(|point| point.to_string()).collect(), multicast_scouting: false, certificates: None })
}

fn join(name: &str, network: Network) -> AdminClient {
    AdminClient::join(ClientConfig { namespace: "rs-zenoh".into(), name: name.into(), network, ..ClientConfig::default() }).unwrap()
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
fn two_clients_meet_on_zenoh_then_one_sees_the_other_leave() {
    let first = join("premier", zenoh(&["tcp/127.0.0.1:17500"], &[]));
    let mut second = join("second", zenoh(&[], &["tcp/127.0.0.1:17500"]));

    // Its token, then its presence asked and served: the presence of a client, heard (the discovery ends well before its
    // deadline) but listed nowhere as an environment
    assert!(discover_until(&mut second, |client| client.linked_nodes() == [first.node_id().to_string()]), "{:?}", second.linked_nodes());
    let started = Instant::now();
    second.discover(Duration::from_millis(100), Duration::from_secs(5));
    assert!(started.elapsed() < Duration::from_secs(3), "{:?}", started.elapsed());
    assert!(second.environments().is_empty(), "{:?}", second.environments());

    // Its tokens withdrawn: gone
    first.leave();
    assert!(discover_until(&mut second, |client| client.linked_nodes().is_empty()), "{:?}", second.linked_nodes());
    second.leave();
}

#[test]
fn a_zenoh_peer_that_nobody_listens_to_is_refused_in_time() {
    let started = Instant::now();
    let config = ClientConfig { namespace: "rs-zenoh-alone".into(), network: zenoh(&[], &["tcp/127.0.0.1:17501"]), connect_timeout: Duration::from_millis(500), ..ClientConfig::default() };
    let refused = AdminClient::join(config).err().map(|error| error.kind);
    assert_eq!(refused, Some(ErrorKind::Unreachable));
    assert!(started.elapsed() < Duration::from_secs(5), "{:?}", started.elapsed());
}

#[test]
fn doctor_checks_the_network_then_the_processes_seen_on_zenoh() {
    let peer = AdminClient::join(ClientConfig { namespace: "rs-zenoh-doctor".into(), name: "pair".into(), network: zenoh(&["tcp/127.0.0.1:17502"], &[]), ..ClientConfig::default() }).unwrap();
    let findings = examine(&zenoh(&[], &["tcp/127.0.0.1:17502"]), "rs-zenoh-doctor", Duration::from_millis(200), Duration::from_millis(500)).unwrap();
    let said = checks(&findings, Lang::En, "--timeout", &|error| error.message.clone());
    // No folder nor sockets on a network: the network joined, then the processes seen, the versions, the administration
    let names: Vec<CheckName> = said.iter().map(|check| check.name).collect();
    assert_eq!(names, [CheckName::Network, CheckName::Links, CheckName::Versions, CheckName::Administration]);
    assert_eq!((said[0].status, said[0].detail.as_str()), (Status::Ok, "Zenoh · tcp/127.0.0.1:17502: joined"));
    assert_eq!((said[1].status, said[1].detail.as_str()), (Status::Ok, "1 process seen"));
    peer.leave();

    // A peer that nobody listens to: the check of the network fails, and nothing else is said
    let findings = examine(&zenoh(&[], &["tcp/127.0.0.1:17503"]), "rs-zenoh-doctor", Duration::from_millis(100), Duration::from_millis(200)).unwrap();
    let said = checks(&findings, Lang::En, "--timeout", &|error| error.message.clone());
    assert_eq!(said.len(), 1, "{said:?}");
    assert_eq!((said[0].name, said[0].status), (CheckName::Network, Status::Error));
    assert!(said[0].detail.starts_with("Zenoh · tcp/127.0.0.1:17503: no zenoh peer reached"), "{}", said[0].detail);
}

#[test]
fn an_environment_that_leaves_while_its_process_stays_is_gone_on_zenoh() {
    use cam_protocol::envelope::{Envelope, EnvelopeKind, Payload, Presence, PresenceKind, StreamKind};
    use zenoh::Wait;
    // A process as the C++ declares it on Zenoh: the token of its node, the token of its environment, its presence
    // served on the query address of the environment
    let mut config = zenoh::Config::default();
    config.insert_json5("listen/endpoints", "[\"tcp/127.0.0.1:17504\"]").unwrap();
    config.insert_json5("scouting/multicast/enabled", "false").unwrap();
    let session = zenoh::open(config).wait().unwrap();
    let (node, environment) = ("dddddddd-0000-4000-8000-000000000001", "eeeeeeee-0000-4000-8000-000000000001");
    let presence = cam_protocol::protobuf::encode(&Envelope {
        kind: EnvelopeKind::Presence,
        sender_environment: environment.into(),
        epoch: 7,
        stream_kind: StreamKind::Presence,
        stream_target: environment.into(),
        sequence: 1,
        payload: Payload::Presence(Presence {
            node_id: node.into(),
            environment_id: environment.into(),
            environment_name: "site".into(),
            namespace: "rs-zenoh-env".into(),
            online: true,
            turn: None,
            timestamp_ms: 1,
            agents: Vec::new(),
            kind: PresenceKind::Environment,
        }),
        ..Envelope::default()
    });
    let _queryable = session
        .declare_queryable(format!("cam/v1/rs-zenoh-env/env/{environment}/query"))
        .callback(move |query| {
            query.reply(query.key_expr().clone(), presence.clone()).wait().unwrap();
        })
        .wait()
        .unwrap();
    let _node_token = session.liveliness().declare_token(format!("cam/v1/rs-zenoh-env/live/node/{node}")).wait().unwrap();
    let environment_token = session.liveliness().declare_token(format!("cam/v1/rs-zenoh-env/live/node/{node}/env/{environment}")).wait().unwrap();

    let mut client = AdminClient::join(ClientConfig { namespace: "rs-zenoh-env".into(), network: zenoh(&[], &["tcp/127.0.0.1:17504"]), ..ClientConfig::default() }).unwrap();
    assert!(discover_until(&mut client, |client| client.environments().len() == 1), "{:?}", client.environments());
    // Its environment gone, its process still there
    drop(environment_token);
    assert!(discover_until(&mut client, |client| client.environments().is_empty()), "{:?}", client.environments());
    assert_eq!(client.linked_nodes(), [node.to_string()]);
    client.leave();
    session.close().wait().unwrap();
}

/// Join a namespace by a URL.
#[cfg(unix)]
fn join_url(name: &str, url: &str) -> cam_protocol::Result<AdminClient> {
    let network = Network::parse(url)?.network;
    AdminClient::join(ClientConfig { namespace: "rs-zenoh-tls".into(), name: name.into(), network, connect_timeout: Duration::from_millis(1500), ..ClientConfig::default() })
}

#[cfg(unix)]
fn certificates_of(test: &str) -> temporary_folder::TemporaryFolder {
    let folder = temporary_folder::TemporaryFolder::new(std::env::temp_dir().join(format!("cam-rs-{test}-{}", std::process::id())));
    certificates::make(&folder);
    folder
}

#[cfg(unix)]
#[test]
fn with_certificates_only_a_client_that_the_authority_signed_comes_in() {
    let folder = certificates_of("tls");
    let signed = |name: &str| certificates::query(&folder, name);
    let first = join_url("premier", &format!("zenoh://?listen=tls/127.0.0.1:17513&{}", signed("member"))).unwrap();
    let mut second = join_url("second", &format!("zenoh://127.0.0.1:17513?{}", signed("elsewhere"))).unwrap();
    assert!(discover_until(&mut second, |client| client.linked_nodes() == [first.node_id().to_string()]), "{:?}", second.linked_nodes());

    let refused = |url: String| join_url("third", &url).err().map(|error| error.kind);
    assert_eq!(refused(format!("zenoh://127.0.0.1:17513?{}", signed("stranger"))), Some(ErrorKind::Unreachable));
    assert_eq!(refused(format!("zenoh://127.0.0.1:17513?{}", signed("expired"))), Some(ErrorKind::Unreachable));
    assert_eq!(refused("zenoh://127.0.0.1:17513".into()), Some(ErrorKind::Unreachable));
    second.leave();
    first.leave();
}

#[cfg(unix)]
#[test]
fn a_setting_that_would_leave_a_part_in_clear_is_refused_before_anything_opens() {
    let folder = certificates_of("tls-settings");
    let files = certificates::query(&folder, "member");
    let missing = |name: &str| files.split('&').filter(|option| !option.starts_with(name)).collect::<Vec<_>>().join("&");
    for url in [
        format!("zenoh://127.0.0.1:17514?{}", missing("ca=")),
        format!("zenoh://127.0.0.1:17514?{}", missing("cert=")),
        format!("zenoh://127.0.0.1:17514?{}", missing("key=")),
        format!("zenoh://127.0.0.1:17514?{}", files.replace("member.key", "absent.key")),
        format!("zenoh://127.0.0.1:17514?listen=tcp/127.0.0.1:17515&{files}"),
        "zenoh://?listen=tls/127.0.0.1:17515".into(),
    ] {
        assert_eq!(join_url("refused", &url).err().map(|error| error.kind), Some(ErrorKind::InvalidConfiguration), "{url}");
    }
}
