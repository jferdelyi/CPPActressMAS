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

//! The networks a client joins a namespace through, read from a URL as `Environment::connect` of the C++ reads it
//! (transport/Facade.cpp): the loopback of the machine (no URL, or `loopback://<namespace>`), Zenoh
//! (`zenoh://host:port/<namespace>`) and MQTT (`mqtt://host:port/<namespace>`, `mqtts://` with TLS). Each one is a
//! `Link`: what the administration client asks of a network.

use crate::envelope::is_valid_namespace;
use crate::error::{Error, ErrorKind, Result};
use crate::machine_bus::{AddressKind, BusEvent};
use std::path::PathBuf;
use std::sync::mpsc::Receiver;
use std::time::Duration;

/// The mode of a Zenoh session.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ZenohMode {
    /// A peer, the default: it links to the others directly.
    Peer,
    /// A client of a router or a peer.
    Client,
}

/// How a Zenoh session meets the others (ZenohOptions of the C++).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ZenohOptions {
    /// Its mode.
    pub mode: ZenohMode,
    /// The endpoints it connects to (`tcp/host:port`).
    pub connect: Vec<String>,
    /// The endpoints it listens on.
    pub listen: Vec<String>,
    /// Whether it looks for the others by multicast.
    pub multicast_scouting: bool,
}

/// How a client reaches an MQTT broker (TransportConfig of the C++, its MQTT part).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MqttSettings {
    /// The broker.
    pub host: String,
    /// Its port: 1883, 8883 with TLS.
    pub port: u16,
    /// TLS (`mqtts://`).
    pub tls: bool,
    /// The user name, empty for none.
    pub username: String,
    /// The password, empty for none.
    pub password: String,
    /// TLS: the certificate of the authority that signed the broker (empty: the certificates of the system).
    pub ca_file: String,
    /// TLS: the certificate of the client (empty: none).
    pub certificate_file: String,
    /// TLS: the private key of the client (empty: none).
    pub key_file: String,
}

/// A network a namespace is reached through.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Network {
    /// The loopback of the machine: its rendezvous folders under this folder, otherwise under CAM_LOCAL_DIR or the
    /// folder of the system.
    Machine {
        /// The folder of the rendezvous folders, in place of CAM_LOCAL_DIR (the tests give their own).
        local_dir: Option<PathBuf>,
    },
    /// Zenoh.
    Zenoh(ZenohOptions),
    /// MQTT 5, through a broker.
    Mqtt(MqttSettings),
}

impl Default for Network {
    fn default() -> Self {
        Self::Machine { local_dir: None }
    }
}

/// What a URL names: a network and a namespace.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NetworkUrl {
    /// The network.
    pub network: Network,
    /// The namespace, when the URL names one (in its path, or by `ns=`).
    pub namespace: Option<String>,
}

fn invalid(message: String) -> Error {
    Error::new(ErrorKind::InvalidUrl, message)
}

/// The items `key=value` of the query of a URL, in their order (parse_query of the C++).
fn parse_query(query: &str) -> Vec<(&str, &str)> {
    if query.is_empty() {
        return Vec::new();
    }
    query.split('&').map(|item| item.split_once('=').unwrap_or((item, ""))).collect()
}

/// The values of a list separated by commas, the empty ones left out (split_list of the C++).
fn split_list(text: &str) -> impl Iterator<Item = String> + '_ {
    text.split(',').filter(|value| !value.is_empty()).map(String::from)
}

impl Network {
    /// The network and the namespace a URL names, refused as `Environment::connect` refuses it: a scheme it does not
    /// know, an option of another transport, an invalid namespace. Of the codecs, the tools read protobuf only.
    pub fn parse(url: &str) -> Result<NetworkUrl> {
        let Some((scheme, rest)) = url.split_once("://").filter(|(scheme, _)| !scheme.is_empty()) else {
            return Err(invalid(format!("transport URL without scheme: {url}")));
        };
        let (rest, query) = rest.split_once('?').unwrap_or((rest, ""));
        let (authority, path) = rest.split_once('/').unwrap_or((rest, ""));
        let (host, port) = match authority.rsplit_once(':') {
            Some((host, port)) if !authority.contains(']') => (host, port),
            _ => (authority, ""),
        };
        let mut namespace = None;
        let mut network = match scheme {
            "loopback" => {
                if !authority.is_empty() {
                    namespace = Some(authority.to_string());
                }
                Self::default()
            }
            "zenoh" => {
                let mut options = ZenohOptions { mode: ZenohMode::Peer, connect: Vec::new(), listen: Vec::new(), multicast_scouting: false };
                if !authority.is_empty() {
                    options.connect.push(format!("tcp/{host}:{}", if port.is_empty() { "7447" } else { port }));
                }
                if !path.is_empty() {
                    namespace = Some(path.to_string());
                }
                Self::Zenoh(options)
            }
            "mqtt" | "mqtts" => {
                if authority.is_empty() {
                    return Err(invalid(format!("mqtt URL without host: {url}")));
                }
                let tls = scheme == "mqtts";
                let port = if port.is_empty() { if tls { 8883 } else { 1883 } } else { port.parse().map_err(|_| invalid(format!("invalid port: {port}")))? };
                if !path.is_empty() {
                    namespace = Some(path.to_string());
                }
                Self::Mqtt(MqttSettings { host: host.to_string(), port, tls, username: String::new(), password: String::new(), ca_file: String::new(), certificate_file: String::new(), key_file: String::new() })
            }
            other => return Err(Error::new(ErrorKind::NotSupported, format!("unknown transport scheme: {other}"))),
        };
        for (key, value) in parse_query(query) {
            match (&mut network, key) {
                (_, "ns" | "namespace") => namespace = Some(value.to_string()),
                (_, "codec") => match value {
                    "protobuf" => {}
                    "compact" | "json" => return Err(Error::new(ErrorKind::UnsupportedCodec, format!("the codec {value} is not read by the tools: protobuf only"))),
                    _ => return Err(Error::new(ErrorKind::UnsupportedCodec, format!("unknown envelope codec: {value}"))),
                },
                (Self::Zenoh(options), "mode") => {
                    options.mode = match value {
                        "peer" => ZenohMode::Peer,
                        "client" => ZenohMode::Client,
                        _ => return Err(invalid(format!("unknown zenoh mode: {value}"))),
                    };
                }
                (Self::Zenoh(options), "scouting") => {
                    if value != "multicast" {
                        return Err(invalid(format!("unknown zenoh scouting: {value}")));
                    }
                    options.multicast_scouting = true;
                }
                (Self::Zenoh(options), "listen") => options.listen.extend(split_list(value)),
                (Self::Zenoh(options), "connect") => options.connect.extend(split_list(value)),
                (Self::Mqtt(settings), "user") => settings.username = value.to_string(),
                (Self::Mqtt(settings), "password") => settings.password = value.to_string(),
                (Self::Mqtt(settings), "ca") => settings.ca_file = value.to_string(),
                (Self::Mqtt(settings), "cert") => settings.certificate_file = value.to_string(),
                (Self::Mqtt(settings), "key") => settings.key_file = value.to_string(),
                (Self::Mqtt(_), "verify") => {
                    // The C++ lets a program skip the check of the broker; the tools always check it
                    if value == "0" || value == "false" {
                        return Err(Error::new(ErrorKind::NotSupported, "verify=0 is not supported by the tools: the broker is always checked"));
                    }
                }
                (Self::Mqtt(_), "mqtt") => match value {
                    "5" => {}
                    "3.1.1" => return Err(Error::new(ErrorKind::NotSupported, "mqtt=3.1.1 is not supported by the tools: MQTT 5 only")),
                    _ => return Err(invalid(format!("unknown MQTT version: {value}"))),
                },
                _ => return Err(invalid(format!("unknown transport option: {key}"))),
            }
        }
        if let Some(namespace) = &namespace
            && !is_valid_namespace(namespace)
        {
            return Err(Error::new(ErrorKind::InvalidConfiguration, format!("invalid namespace {namespace}")));
        }
        Ok(NetworkUrl { network, namespace })
    }

    /// The network in a few words, for a header or a report: `Zenoh · tcp/10.0.0.2:7447`, `MQTT · 10.0.0.4:1883`;
    /// nothing for the loopback of the machine, which the tools say in their language.
    pub fn describe(&self) -> Option<String> {
        match self {
            Self::Machine { .. } => None,
            Self::Zenoh(options) => {
                let mut points: Vec<&str> = options.connect.iter().chain(&options.listen).map(String::as_str).collect();
                if options.multicast_scouting {
                    points.push("multicast");
                }
                Some(format!("Zenoh · {}", points.join(", ")))
            }
            Self::Mqtt(settings) => Some(format!("{} · {}:{}", if settings.tls { "MQTTS" } else { "MQTT" }, settings.host, settings.port)),
        }
    }

    /// The network of a text a person wrote: a URL (it has `://`), or a namespace of the loopback of the machine; and
    /// the namespace, the one of the URL or else the one given.
    pub fn of_text(text: &str, namespace: &str) -> Result<(Self, String)> {
        let text = text.trim();
        if !text.contains("://") {
            return Ok((Self::default(), if text.is_empty() { namespace.to_string() } else { text.to_string() }));
        }
        let parsed = Self::parse(text)?;
        Ok((parsed.network, parsed.namespace.unwrap_or_else(|| namespace.to_string())))
    }
}

/// What the administration client asks of a network: publish to an address, know the processes there, leave. What
/// comes in arrives on the receiver given with the link.
pub trait Link: Send {
    /// Send an encoded envelope to an address of the namespace.
    fn publish(&self, kind: AddressKind, target: &str, payload: &[u8]);

    /// The node ids of the processes of the namespace this link knows.
    fn linked_nodes(&self) -> Vec<String>;

    /// The announcements the link still waits for (a link without its hello, a presence asked and not answered yet):
    /// discovery is over when there is none left and every process has announced an environment.
    fn pending(&self) -> usize;

    /// Stop and leave.
    fn close(&mut self);
}

/// What a client gives a network to join it: who it is and its presence, which the network hands to the others.
#[derive(Debug, Clone)]
pub struct Joining {
    /// The namespace.
    pub namespace: String,
    /// The node id of the client.
    pub node_id: String,
    /// The id of the environment the client announces.
    pub environment_id: String,
    /// Its presence, encoded.
    pub presence: Vec<u8>,
    /// The largest envelope accepted.
    pub max_envelope_bytes: usize,
    /// How long the first link to a peer named by the URL is awaited.
    pub connect_timeout: Duration,
}

/// Join a network: the link and what comes in.
pub fn open(network: &Network, joining: &Joining) -> Result<(Box<dyn Link>, Receiver<BusEvent>)> {
    match network {
        Network::Machine { local_dir } => {
            let folder = crate::machine_bus::rendezvous_folder(local_dir.as_deref(), &joining.namespace)?;
            // Every link receives the presence right after the hello, the ones opened now and the ones opened later
            let snapshot = vec![(AddressKind::EnvPresence as u8, joining.environment_id.clone(), joining.presence.clone())];
            let (bus, events) = crate::machine_bus::MachineBus::open(&folder, &joining.node_id, joining.max_envelope_bytes, snapshot)?;
            Ok((Box::new(bus), events))
        }
        Network::Zenoh(options) => {
            let (link, events) = crate::zenoh_link::ZenohLink::open(options, joining)?;
            Ok((Box::new(link), events))
        }
        Network::Mqtt(settings) => {
            let (link, events) = crate::mqtt_link::MqttLink::open(settings, joining)?;
            Ok((Box::new(link), events))
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn zenoh(url: &str) -> (ZenohOptions, String) {
        match Network::parse(url).unwrap() {
            NetworkUrl { network: Network::Zenoh(options), namespace } => (options, namespace.unwrap_or_default()),
            other => panic!("not zenoh: {other:?}"),
        }
    }

    #[test]
    fn a_zenoh_url_names_its_peer_its_port_and_its_namespace_as_in_the_cpp() {
        let (options, namespace) = zenoh("zenoh://10.0.0.2/site");
        assert_eq!((options.connect, options.mode, namespace.as_str()), (vec!["tcp/10.0.0.2:7447".to_string()], ZenohMode::Peer, "site"));
        let (options, namespace) = zenoh("zenoh://10.0.0.2:7448?mode=client&ns=lyon");
        assert_eq!((options.connect, options.mode, namespace.as_str()), (vec!["tcp/10.0.0.2:7448".to_string()], ZenohMode::Client, "lyon"));
        let (options, namespace) = zenoh("zenoh://?listen=tcp/127.0.0.1:7447,tcp/0.0.0.0:7450&connect=tcp/10.0.0.3:7447&scouting=multicast");
        assert_eq!(options.listen, ["tcp/127.0.0.1:7447", "tcp/0.0.0.0:7450"]);
        assert_eq!((options.connect, options.multicast_scouting, namespace.as_str()), (vec!["tcp/10.0.0.3:7447".to_string()], true, ""));
    }

    #[test]
    fn an_mqtt_url_names_its_broker_its_port_and_its_namespace_as_in_the_cpp() {
        let NetworkUrl { network: Network::Mqtt(settings), namespace } = Network::parse("mqtt://broker.local/tournesol").unwrap() else { panic!("not mqtt") };
        assert_eq!((settings.host.as_str(), settings.port, settings.tls, namespace.as_deref()), ("broker.local", 1883, false, Some("tournesol")));
        let NetworkUrl { network: Network::Mqtt(settings), .. } = Network::parse("mqtts://10.0.0.4?ca=/etc/ca.pem&user=jfe&password=secret&mqtt=5").unwrap() else { panic!("not mqtt") };
        assert_eq!((settings.port, settings.tls, settings.ca_file.as_str(), settings.username.as_str(), settings.password.as_str()), (8883, true, "/etc/ca.pem", "jfe", "secret"));
        assert_eq!(Network::parse("mqtt://10.0.0.4:1884").unwrap().network.describe().as_deref(), Some("MQTT · 10.0.0.4:1884"));
    }

    #[test]
    fn a_loopback_url_names_the_machine_and_its_namespace() {
        assert_eq!(Network::parse("loopback://site").unwrap(), NetworkUrl { network: Network::default(), namespace: Some("site".into()) });
        assert_eq!(Network::parse("loopback://").unwrap().namespace, None);
    }

    #[test]
    fn the_urls_the_cpp_refuses_are_refused() {
        // tests/unit/connect.cpp, "the facade refuses an unknown scheme or a malformed URL before anything opens"
        for url in [
            "no-scheme",
            "://no-scheme",
            "mqtt://",
            "mqtt://127.0.0.1:1/unit?mqtt=4",
            "zenoh://?mode=router",
            "zenoh://?scouting=gossip",
            "loopback://unit-connect-bad?colour=red",
            "loopback://unit-connect-bad?ns=a+b",
            "mqtt://127.0.0.1:1/unit?listen=tcp/127.0.0.1:1",
            "loopback://unit-connect-bad?codec=morse",
            "carrier-pigeon://x",
        ] {
            assert!(Network::parse(url).is_err(), "{url}");
        }
        // A codec the C++ knows, but not the tools
        assert_eq!(Network::parse("zenoh://h/site?codec=compact").err().map(|error| error.kind), Some(ErrorKind::UnsupportedCodec));
        assert!(Network::parse("zenoh://h/site?codec=protobuf").is_ok());
        // What the C++ accepts and the tools do not: MQTT 3.1.1, a broker not checked
        assert_eq!(Network::parse("mqtt://h/site?mqtt=3.1.1").err().map(|error| error.kind), Some(ErrorKind::NotSupported));
        assert_eq!(Network::parse("mqtts://h/site?verify=0").err().map(|error| error.kind), Some(ErrorKind::NotSupported));
    }

    #[test]
    fn a_network_is_described_in_a_few_words() {
        assert_eq!(Network::default().describe(), None);
        assert_eq!(Network::parse("zenoh://10.0.0.2/site").unwrap().network.describe().as_deref(), Some("Zenoh · tcp/10.0.0.2:7447"));
    }

    #[test]
    fn a_text_is_a_url_or_a_namespace_of_the_machine() {
        assert_eq!(Network::of_text("site", "default").unwrap(), (Network::default(), "site".to_string()));
        assert_eq!(Network::of_text("  ", "default").unwrap(), (Network::default(), "default".to_string()));
        let (network, namespace) = Network::of_text("zenoh://10.0.0.2", "site").unwrap();
        assert_eq!((network.describe().as_deref(), namespace.as_str()), (Some("Zenoh · tcp/10.0.0.2:7447"), "site"));
        assert_eq!(Network::of_text("zenoh://10.0.0.2/lyon", "site").unwrap().1, "lyon");
        assert_eq!(Network::of_text("zenoh://?mode=router", "site").err().map(|error| error.kind), Some(ErrorKind::InvalidUrl));
    }
}
