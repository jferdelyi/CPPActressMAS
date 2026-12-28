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
use crate::link::{AddressKind, BusEvent};
// Defined with the link, below every network; their paths here stay
pub use crate::link::{Joining, Link, MqttSettings, ZenohCertificates, ZenohMode, ZenohOptions};
use std::path::PathBuf;
use std::sync::mpsc::Receiver;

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

/// The parts of a URL, `<scheme>://<host>:<port>/<path>?<query>`: empty when they are not there, but the scheme.
struct UrlParts<'a> {
    scheme: &'a str,
    authority: &'a str,
    host: &'a str,
    port: &'a str,
    path: &'a str,
    query: &'a str,
}

fn split_url(url: &str) -> Result<UrlParts<'_>> {
    let Some((scheme, rest)) = url.split_once("://").filter(|(scheme, _)| !scheme.is_empty()) else {
        return Err(invalid(format!("transport URL without scheme: {url}")));
    };
    let (rest, query) = rest.split_once('?').unwrap_or((rest, ""));
    let (authority, path) = rest.split_once('/').unwrap_or((rest, ""));
    // The colons of an IPv6 address between brackets are not the one of a port
    let (host, port) = match authority.rsplit_once(':') {
        Some((host, port)) if !authority.contains(']') => (host, port),
        _ => (authority, ""),
    };
    Ok(UrlParts { scheme, authority, host, port, path, query })
}

/// The peers and the options of a zenoh URL before its query: its address, on the port of Zenoh by default. No address at
/// all names no peer; a port alone is a peer without its host.
fn zenoh_of(url: &str, parts: &UrlParts) -> Result<ZenohOptions> {
    let mut options = ZenohOptions { mode: ZenohMode::Peer, connect: Vec::new(), listen: Vec::new(), multicast_scouting: false, certificates: None };
    if !parts.authority.is_empty() {
        if parts.host.is_empty() {
            return Err(invalid(format!("zenoh URL without host: {url}")));
        }
        options.connect.push(format!("tcp/{}:{}", parts.host, if parts.port.is_empty() { "7447" } else { parts.port }));
    }
    Ok(options)
}

/// The broker of an mqtt URL before its query, on the port of its scheme by default.
fn mqtt_of(url: &str, parts: &UrlParts) -> Result<MqttSettings> {
    if parts.host.is_empty() {
        return Err(invalid(format!("mqtt URL without host: {url}")));
    }
    let tls = parts.scheme == "mqtts";
    let port = match parts.port {
        "" if tls => 8883,
        "" => 1883,
        port => match port.parse() {
            Ok(port) => port,
            Err(_) => return Err(invalid(format!("invalid port: {port}"))),
        },
    };
    Ok(MqttSettings { host: parts.host.to_string(), port, tls, username: String::new(), password: String::new(), ca_file: String::new(), certificate_file: String::new(), key_file: String::new() })
}

fn check_codec(value: &str) -> Result<()> {
    match value {
        "protobuf" => Ok(()),
        "compact" | "json" => Err(Error::new(ErrorKind::UnsupportedCodec, format!("the codec {value} is not read by the tools: protobuf only"))),
        _ => Err(Error::new(ErrorKind::UnsupportedCodec, format!("unknown envelope codec: {value}"))),
    }
}

/// An option of the query of a zenoh URL.
fn set_zenoh(options: &mut ZenohOptions, key: &str, value: &str) -> Result<()> {
    match (key, value) {
        ("mode", "peer") => options.mode = ZenohMode::Peer,
        ("mode", "client") => options.mode = ZenohMode::Client,
        ("mode", _) => return Err(invalid(format!("unknown zenoh mode: {value}"))),
        ("scouting", "multicast") => options.multicast_scouting = true,
        ("scouting", _) => return Err(invalid(format!("unknown zenoh scouting: {value}"))),
        ("listen", _) => options.listen.extend(split_list(value)),
        ("connect", _) => options.connect.extend(split_list(value)),
        ("ca", _) => options.certificates.get_or_insert_default().ca_file = value.to_string(),
        ("cert", _) => options.certificates.get_or_insert_default().certificate_file = value.to_string(),
        ("key", _) => options.certificates.get_or_insert_default().key_file = value.to_string(),
        _ => return Err(unknown_option(key)),
    }
    Ok(())
}

/// An option of the query of an mqtt URL.
fn set_mqtt(settings: &mut MqttSettings, key: &str, value: &str) -> Result<()> {
    match (key, value) {
        ("user", _) => settings.username = value.to_string(),
        ("password", _) => settings.password = value.to_string(),
        ("ca", _) => settings.ca_file = value.to_string(),
        ("cert", _) => settings.certificate_file = value.to_string(),
        ("key", _) => settings.key_file = value.to_string(),
        // The C++ lets a program skip the check of the broker; the tools always check it
        ("verify", "0" | "false") => return Err(Error::new(ErrorKind::NotSupported, "verify=0 is not supported by the tools: the broker is always checked")),
        ("verify", _) | ("mqtt", "5") => {}
        ("mqtt", "3.1.1") => return Err(Error::new(ErrorKind::NotSupported, "mqtt=3.1.1 is not supported by the tools: MQTT 5 only")),
        ("mqtt", _) => return Err(invalid(format!("unknown MQTT version: {value}"))),
        _ => return Err(unknown_option(key)),
    }
    Ok(())
}

fn unknown_option(key: &str) -> Error {
    invalid(format!("unknown transport option: {key}"))
}

/// The network and the namespace of a URL before its query.
fn network_of(url: &str, parts: &UrlParts) -> Result<(Network, Option<String>)> {
    let named = |text: &str| (!text.is_empty()).then(|| text.to_string());
    match parts.scheme {
        "loopback" => Ok((Network::default(), named(parts.authority))),
        "zenoh" => Ok((Network::Zenoh(zenoh_of(url, parts)?), named(parts.path))),
        "mqtt" | "mqtts" => Ok((Network::Mqtt(mqtt_of(url, parts)?), named(parts.path))),
        other => Err(Error::new(ErrorKind::NotSupported, format!("unknown transport scheme: {other}"))),
    }
}

/// An option of the query of a URL that its network reads: the loopback has none.
fn set_option(network: &mut Network, key: &str, value: &str) -> Result<()> {
    match network {
        Network::Zenoh(options) => set_zenoh(options, key, value),
        Network::Mqtt(settings) => set_mqtt(settings, key, value),
        Network::Machine { .. } => Err(unknown_option(key)),
    }
}

/// Once every option is read: with certificates, the address of a zenoh URL is the encrypted one, and an mqtt URL in clear
/// is refused.
fn use_certificates(network: &mut Network, parts: &UrlParts) -> Result<()> {
    match network {
        Network::Zenoh(options) if options.certificates.is_some() && !parts.authority.is_empty() => {
            if let Some(address) = options.connect[0].strip_prefix("tcp/") {
                options.connect[0] = format!("tls/{address}");
            }
            Ok(())
        }
        Network::Mqtt(settings) if !settings.tls && !(settings.ca_file.is_empty() && settings.certificate_file.is_empty() && settings.key_file.is_empty()) => Err(invalid("mqtt:// is in clear and uses no certificate: mqtts://".into())),
        _ => Ok(()),
    }
}

impl Network {
    /// The network and the namespace a URL names, refused as `Environment::connect` refuses it: a scheme it does not
    /// know, an option of another transport, an invalid namespace. Of the codecs, the tools read protobuf only.
    pub fn parse(url: &str) -> Result<NetworkUrl> {
        let parts = split_url(url)?;
        let (mut network, mut namespace) = network_of(url, &parts)?;
        for (key, value) in parse_query(parts.query) {
            match key {
                "ns" | "namespace" => namespace = Some(value.to_string()),
                "codec" => check_codec(value)?,
                _ => set_option(&mut network, key, value)?,
            }
        }
        use_certificates(&mut network, &parts)?;
        match namespace {
            Some(namespace) if !is_valid_namespace(&namespace) => Err(Error::new(ErrorKind::InvalidConfiguration, format!("invalid namespace {namespace}"))),
            namespace => Ok(NetworkUrl { network, namespace }),
        }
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
        assert_eq!(zenoh("zenoh://h?mode=client&mode=peer").0.mode, ZenohMode::Peer);
        assert_eq!(Network::parse("zenoh://h?scouting=multicast").unwrap().network.describe().as_deref(), Some("Zenoh · tcp/h:7447, multicast"));
    }

    #[test]
    fn a_zenoh_url_with_certificates_names_an_encrypted_peer_as_in_the_cpp() {
        let (options, namespace) = zenoh("zenoh://10.0.0.2/site?ca=/etc/ca.crt&cert=/etc/me.crt&key=/etc/me.key");
        assert_eq!((options.connect, namespace.as_str()), (vec!["tls/10.0.0.2:7447".to_string()], "site"));
        assert_eq!(options.certificates, Some(ZenohCertificates { ca_file: "/etc/ca.crt".into(), certificate_file: "/etc/me.crt".into(), key_file: "/etc/me.key".into() }));
        // One file is enough to leave the clear, and a point written in clear stays as written: the session refuses it
        assert_eq!(zenoh("zenoh://h?ca=/etc/ca.crt&connect=tcp/i:1").0.connect, ["tls/h:7447", "tcp/i:1"]);
    }

    #[test]
    fn the_empty_values_of_a_list_of_endpoints_are_left_out() {
        let (options, _) = zenoh("zenoh://?listen=,tcp/127.0.0.1:7447,,tcp/0.0.0.0:7450,&connect=,");
        assert_eq!(options.listen, ["tcp/127.0.0.1:7447", "tcp/0.0.0.0:7450"]);
        assert!(options.connect.is_empty());
    }

    #[test]
    fn an_mqtt_url_names_its_broker_its_port_and_its_namespace_as_in_the_cpp() {
        let NetworkUrl { network: Network::Mqtt(settings), namespace } = Network::parse("mqtt://broker.local/tournesol").unwrap() else { panic!("not mqtt") };
        assert_eq!((settings.host.as_str(), settings.port, settings.tls, namespace.as_deref()), ("broker.local", 1883, false, Some("tournesol")));
        let NetworkUrl { network: Network::Mqtt(settings), .. } = Network::parse("mqtts://10.0.0.4?ca=/etc/ca.pem&user=jfe&password=secret&mqtt=5").unwrap() else { panic!("not mqtt") };
        assert_eq!((settings.port, settings.tls, settings.ca_file.as_str(), settings.username.as_str(), settings.password.as_str()), (8883, true, "/etc/ca.pem", "jfe", "secret"));
        let NetworkUrl { network: Network::Mqtt(settings), .. } = Network::parse("mqtts://10.0.0.4?cert=/etc/me.pem&key=/etc/me.key").unwrap() else { panic!("not mqtt") };
        assert_eq!((settings.certificate_file.as_str(), settings.key_file.as_str()), ("/etc/me.pem", "/etc/me.key"));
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
            "zenoh://h/site?user=me",
            "mqtt://h/site?ca=/etc/ca.pem",
        ] {
            assert!(Network::parse(url).is_err(), "{url}");
        }
        // A port and no host; a zenoh URL without address names no peer, and is read
        for (url, reason) in [("mqtt://:", "mqtt URL without host: mqtt://:"), ("mqtts://:8883/lab", "mqtt URL without host: mqtts://:8883/lab"), ("zenoh://:7447", "zenoh URL without host: zenoh://:7447")] {
            assert_eq!(Network::parse(url).err().map(|error| error.message).as_deref(), Some(reason));
        }
        assert!(Network::parse("zenoh:///site").is_ok());
        // A codec the C++ knows, but not the tools
        assert_eq!(Network::parse("zenoh://h/site?codec=compact").err().map(|error| error.kind), Some(ErrorKind::UnsupportedCodec));
        assert!(Network::parse("zenoh://h/site?codec=protobuf").is_ok());
        // What the C++ accepts and the tools do not: MQTT 3.1.1, a broker not checked
        assert_eq!(Network::parse("mqtt://h/site?mqtt=3.1.1").err().map(|error| error.kind), Some(ErrorKind::NotSupported));
        assert_eq!(Network::parse("mqtts://h/site?verify=0").err().map(|error| error.kind), Some(ErrorKind::NotSupported));
    }

    #[test]
    fn of_several_faults_the_first_one_read_is_told() {
        for (url, reason) in [
            // The scheme before the options, the address before them too
            ("carrier-pigeon://x?colour=red", "unknown transport scheme: carrier-pigeon"),
            ("mqtt://?colour=red", "mqtt URL without host: mqtt://?colour=red"),
            // The options in their order, before what they make together
            ("zenoh://h/a+b?mode=router&colour=red", "unknown zenoh mode: router"),
            ("mqtt://h/a+b?ca=/etc/ca.pem&colour=red", "unknown transport option: colour"),
            ("loopback://a+b?codec=morse", "unknown envelope codec: morse"),
            // The certificates before the namespace
            ("mqtt://h/a+b?ca=/etc/ca.pem", "mqtt:// is in clear and uses no certificate: mqtts://"),
            ("mqtt://h/a+b", "invalid namespace a+b"),
        ] {
            assert_eq!(Network::parse(url).err().map(|error| error.message).as_deref(), Some(reason), "{url}");
        }
        // The last namespace written is the one kept: the path, then the options
        assert_eq!(Network::parse("zenoh://h/first?ns=second&namespace=third").unwrap().namespace.as_deref(), Some("third"));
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
