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

//! What every way of joining a namespace shares (the machine bus, Zenoh, MQTT): the kinds of address, a frame and what
//! comes in, the link a client holds, what it gives to join, and the settings of each network. Below the modules that
//! use them, so that none of them depends on another through these.

use std::sync::mpsc::Sender;
use std::thread::JoinHandle;
use std::time::Duration;

/// The kind of address of a frame (AddressKind of the C++), from its key in the fixed-level scheme.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AddressKind {
    /// `cam/v1/<ns>/env/<id>/in`: a message to one environment, a reply.
    EnvIn = 0,
    /// `cam/v1/<ns>/env/<id>/agent`: an incoming migration.
    EnvAgent = 1,
    /// `cam/v1/<ns>/env/<id>/query`: a request (transports with request and reply).
    EnvQuery = 2,
    /// `cam/v1/<ns>/env/<id>/presence`: the presence of an environment, its directory events.
    EnvPresence = 3,
    /// `cam/v1/<ns>/all/in`: the network scope (broadcast, name, fragment).
    AllIn = 4,
    /// `cam/v1/<ns>/node/<id>/presence`: the presence of a node.
    NodePresence = 5,
}

impl AddressKind {
    /// The kind of a frame byte, or nothing for a byte that is not an address.
    pub fn from_byte(byte: u8) -> Option<Self> {
        match byte {
            0 => Some(Self::EnvIn),
            1 => Some(Self::EnvAgent),
            2 => Some(Self::EnvQuery),
            3 => Some(Self::EnvPresence),
            4 => Some(Self::AllIn),
            5 => Some(Self::NodePresence),
            _ => None,
        }
    }

    /// The key of an address of this kind (Address::to_key of the C++), for a namespace and a target.
    pub fn key(self, namespace: &str, target: &str) -> String {
        match self {
            Self::EnvIn => format!("cam/v1/{namespace}/env/{target}/in"),
            Self::EnvAgent => format!("cam/v1/{namespace}/env/{target}/agent"),
            Self::EnvQuery => format!("cam/v1/{namespace}/env/{target}/query"),
            Self::EnvPresence => format!("cam/v1/{namespace}/env/{target}/presence"),
            Self::AllIn => format!("cam/v1/{namespace}/all/in"),
            Self::NodePresence => format!("cam/v1/{namespace}/node/{target}/presence"),
        }
    }

    /// The kind and the target of a key of a namespace (Address::parse of the C++), or nothing for another key.
    pub fn parse_key(key: &str, namespace: &str) -> Option<(Self, String)> {
        let rest = key.strip_prefix("cam/v1/")?.strip_prefix(namespace)?.strip_prefix('/')?;
        if rest == "all/in" {
            return Some((Self::AllIn, String::new()));
        }
        let (scope, rest) = rest.split_once('/')?;
        let (target, leaf) = rest.split_once('/')?;
        let kind = match (scope, leaf) {
            ("env", "in") => Self::EnvIn,
            ("env", "agent") => Self::EnvAgent,
            ("env", "query") => Self::EnvQuery,
            ("env", "presence") => Self::EnvPresence,
            ("node", "presence") => Self::NodePresence,
            _ => return None,
        };
        crate::envelope::is_valid_identifier(target).then(|| (kind, target.to_string()))
    }
}

/// A frame of the bus.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Frame {
    /// The kind of its address (an AddressKind), or HELLO.
    pub kind: u8,
    /// The target of its address (an environment or node id), or the node id of a hello.
    pub target: String,
    /// The encoded envelope.
    pub payload: Vec<u8>,
}

/// What the bus hands to its owner.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum BusEvent {
    /// A frame of another process (never a hello).
    Frame(Frame),
    /// Another process is gone: the node id it announced.
    NodeLost(String),
    /// An environment of another process is gone, the process still there (a Zenoh liveliness token withdrawn).
    EnvironmentLost(String),
}

/// Hands an event to the client.
#[expect(clippy::let_underscore_must_use, reason = "the client is gone: nobody is left to tell")]
pub(crate) fn tell(client: &Sender<BusEvent>, event: BusEvent) {
    let _ = client.send(event);
}

/// Waits for the end of a thread of a link that closes.
#[expect(clippy::let_underscore_must_use, reason = "a thread that panicked already said why, and the link closes all the same")]
pub(crate) fn wait_for_end(thread: JoinHandle<()>) {
    let _ = thread.join();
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
    /// The files of its certificates; none: nothing is encrypted.
    pub certificates: Option<ZenohCertificates>,
}

/// The certificates of a Zenoh session, both ends of a link showing theirs: the three files, or the session is refused.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct ZenohCertificates {
    /// The certificate of the authority that signed those of every program.
    pub ca_file: String,
    /// The certificate of this program.
    pub certificate_file: String,
    /// Its private key.
    pub key_file: String,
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
