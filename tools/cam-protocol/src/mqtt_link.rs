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

//! The MQTT link (transports/transport/mqtt/MqttTransport.cpp): MQTT 5 through a broker, QoS 1, the keys of the
//! addresses as topics. The presences of the node of the client and of its environment are retained by the broker; the
//! presence offline of the node is its last will; a presence that goes offline is published, then its retained copy is
//! cleared. The subscriptions leave out what the client publishes itself (no local).

use crate::envelope::{Envelope, EnvelopeKind, Payload, Presence, PresenceKind, StreamKind, VERSION_MINOR};
use crate::error::{Error, ErrorKind, Result};
use crate::link::{AddressKind, BusEvent, Frame, Joining, Link, MqttSettings, tell, wait_for_end};
use crate::protobuf;
use rumqttc::v5::mqttbytes::QoS;
use rumqttc::v5::mqttbytes::v5::{Filter, LastWill, Packet};
use rumqttc::v5::{Client, ClientError, Connection, Event, MqttOptions};
use rumqttc::{TlsConfiguration, Transport};
use std::collections::BTreeSet;
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, Condvar, Mutex, MutexGuard, PoisonError};
use std::thread::JoinHandle;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

const QOS: QoS = QoS::AtLeastOnce;

/// How long the broker is given to hold the presence offline of the node before the client disconnects.
const LEAVE_TIMEOUT: Duration = Duration::from_secs(2);

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

fn now_ms() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |elapsed| u64::try_from(elapsed.as_millis()).unwrap_or(u64::MAX))
}

/// What the link knows: whether the broker accepted the client and its subscriptions, the nodes online and those gone,
/// how many publications the broker acknowledged, the first error before the broker accepted the client.
#[derive(Default)]
struct State {
    connected: bool,
    subscribed: bool,
    closing: bool,
    nodes: BTreeSet<String>,
    gone: BTreeSet<String>,
    acknowledged: u64,
    refused: Option<String>,
}

struct Shared {
    state: Mutex<State>,
    changed: Condvar,
}

/// A namespace joined through an MQTT broker.
pub struct MqttLink {
    client: Client,
    namespace: String,
    node_id: String,
    shared: Arc<Shared>,
    reader: Option<JoinHandle<()>>,
    closed: bool,
}

/// The presence of a node: a presence whose environment is the node itself (MqttTransport::node_presence of the C++).
fn node_presence(namespace: &str, node_id: &str, online: bool) -> Vec<u8> {
    protobuf::encode(&Envelope {
        version_minor: VERSION_MINOR,
        kind: EnvelopeKind::Presence,
        sender_environment: node_id.to_string(),
        stream_kind: StreamKind::Presence,
        stream_target: node_id.to_string(),
        sequence: if online { 1 } else { 2 },
        payload: Payload::Presence(Presence {
            node_id: node_id.to_string(),
            environment_id: node_id.to_string(),
            environment_name: String::new(),
            namespace: namespace.to_string(),
            online,
            turn: None,
            timestamp_ms: now_ms(),
            agents: Vec::new(),
            kind: PresenceKind::Environment,
        }),
        ..Envelope::default()
    })
}

/// The presence an envelope carries, if it is a presence.
fn presence_of(payload: &[u8], max_bytes: usize) -> Option<Presence> {
    match protobuf::decode(payload, max_bytes).ok()?.payload {
        Payload::Presence(presence) => Some(presence),
        _ => None,
    }
}

/// The TLS of the client: rustls with the ring provider, the certificate of the authority given or those of the
/// system, the certificate and the key of the client when given.
fn tls_config(settings: &MqttSettings) -> Result<rustls::ClientConfig> {
    use rustls::pki_types::pem::PemObject;
    use rustls::pki_types::{CertificateDer, PrivateKeyDer};
    let tls_error = |what: &str, error: &dyn std::fmt::Display| Error::new(ErrorKind::InvalidConfiguration, format!("{what}: {error}"));
    let mut roots = rustls::RootCertStore::empty();
    if settings.ca_file.is_empty() {
        // A system store often holds a certificate too old to be read: the others are enough
        roots.add_parsable_certificates(rustls_native_certs::load_native_certs().certs);
    } else {
        for certificate in CertificateDer::pem_file_iter(&settings.ca_file).map_err(|error| tls_error("cannot read the ca file", &error))? {
            roots.add(certificate.map_err(|error| tls_error("cannot read the ca file", &error))?).map_err(|error| tls_error("invalid ca certificate", &error))?;
        }
    }
    let builder = rustls::ClientConfig::builder_with_provider(Arc::new(rustls::crypto::ring::default_provider())).with_safe_default_protocol_versions().map_err(|error| tls_error("TLS refused", &error))?.with_root_certificates(roots);
    if settings.certificate_file.is_empty() {
        return Ok(builder.with_no_client_auth());
    }
    let certificates =
        CertificateDer::pem_file_iter(&settings.certificate_file).map_err(|error| tls_error("cannot read the certificate", &error))?.collect::<std::result::Result<Vec<_>, _>>().map_err(|error| tls_error("cannot read the certificate", &error))?;
    let key = PrivateKeyDer::from_pem_file(&settings.key_file).map_err(|error| tls_error("cannot read the key", &error))?;
    builder.with_client_auth_cert(certificates, key).map_err(|error| tls_error("invalid certificate or key", &error))
}

impl MqttLink {
    /// Connect to the broker (its last will set), wait until it accepts the client, at most the connect timeout; then
    /// the reader subscribes and publishes the presences, at each connection.
    pub fn open(settings: &MqttSettings, joining: &Joining) -> Result<(Self, Receiver<BusEvent>)> {
        let namespace = joining.namespace.clone();
        let mut options = MqttOptions::new(format!("cam-{namespace}-{}", joining.node_id), settings.host.clone(), settings.port);
        options.set_keep_alive(Duration::from_secs(30));
        options.set_last_will(LastWill::new(AddressKind::NodePresence.key(&namespace, &joining.node_id), node_presence(&namespace, &joining.node_id, false), QOS, true, None));
        if !settings.username.is_empty() {
            options.set_credentials(settings.username.clone(), settings.password.clone());
        }
        if settings.tls {
            options.set_transport(Transport::tls_with_config(TlsConfiguration::Rustls(Arc::new(tls_config(settings)?))));
        }
        let (client, connection) = Client::new(options, 64);
        let (events, receiver) = channel();
        let shared = Arc::new(Shared { state: Mutex::new(State::default()), changed: Condvar::new() });
        let reader = {
            let client = client.clone();
            let shared = Arc::clone(&shared);
            let joining = joining.clone();
            std::thread::spawn(move || read(connection, &client, &shared, &joining, &events))
        };
        let mut link = Self { client, namespace, node_id: joining.node_id.clone(), shared, reader: Some(reader), closed: false };
        // Accepted by the broker and subscribed, or refused, or nothing: at most the connect timeout
        let deadline = Instant::now() + joining.connect_timeout;
        let mut state = lock(&link.shared.state);
        while !(state.connected && state.subscribed) && state.refused.is_none() && Instant::now() < deadline {
            state = link.shared.changed.wait_timeout(state, deadline.saturating_duration_since(Instant::now())).map_or_else(|error| error.into_inner().0, |(state, _)| state);
        }
        let failure = match (&state.refused, state.connected && state.subscribed) {
            (_, true) => None,
            (Some(refused), false) => Some(Error::new(ErrorKind::Unreachable, format!("MQTT broker {}:{} not reached: {refused}", settings.host, settings.port))),
            (None, false) => Some(Error::new(ErrorKind::Unreachable, format!("no MQTT broker reached at {}:{}", settings.host, settings.port))),
        };
        drop(state);
        if let Some(failure) = failure {
            link.close();
            return Err(failure);
        }
        Ok((link, receiver))
    }
}

/// Hands a request to the connection, which the reader drives.
#[expect(clippy::let_underscore_must_use, reason = "refused only once the reader has ended: the link is closing")]
fn ask(request: std::result::Result<(), ClientError>) {
    let _ = request;
}

/// The reader: it drives the connection; at each acceptance by the broker it subscribes and publishes the presences
/// (retained), then it hands what comes in to the client.
fn read(mut connection: Connection, client: &Client, shared: &Shared, joining: &Joining, events: &Sender<BusEvent>) {
    let namespace = &joining.namespace;
    for notification in connection.iter() {
        match notification {
            Ok(Event::Incoming(Packet::ConnAck(_))) => {
                // What is addressed to the client, the network scope, the presences of every environment and node
                let filters = [AddressKind::EnvIn.key(namespace, &joining.environment_id), AddressKind::AllIn.key(namespace, ""), format!("cam/v1/{namespace}/env/+/presence"), format!("cam/v1/{namespace}/node/+/presence")]
                    .into_iter()
                    .map(|topic| Filter { nolocal: true, ..Filter::new(topic, QOS) });
                ask(client.subscribe_many(filters));
                ask(client.publish(AddressKind::NodePresence.key(namespace, &joining.node_id), QOS, true, node_presence(namespace, &joining.node_id, true)));
                ask(client.publish(AddressKind::EnvPresence.key(namespace, &joining.environment_id), QOS, true, joining.presence.clone()));
                lock(&shared.state).connected = true;
                shared.changed.notify_all();
            }
            Ok(Event::Incoming(Packet::SubAck(_))) => {
                lock(&shared.state).subscribed = true;
                shared.changed.notify_all();
            }
            Ok(Event::Incoming(Packet::PubAck(_))) => {
                lock(&shared.state).acknowledged += 1;
                shared.changed.notify_all();
            }
            Ok(Event::Incoming(Packet::Publish(publish))) => receive(&publish.topic, &publish.payload, shared, joining, events),
            Ok(_) => {}
            Err(error) => {
                let mut state = lock(&shared.state);
                if state.closing {
                    return;
                }
                if !state.connected && state.refused.is_none() {
                    state.refused = Some(error.to_string());
                    shared.changed.notify_all();
                }
                drop(state);
                // The connection is tried again at the next turn of the loop
                std::thread::sleep(Duration::from_millis(200));
            }
        }
    }
}

/// A message of the broker: an empty one clears a retained presence; the presence of a node tells which nodes are
/// there; the retained presence of an environment whose node is gone is left out.
fn receive(topic: &[u8], payload: &[u8], shared: &Shared, joining: &Joining, events: &Sender<BusEvent>) {
    let Some((kind, target)) = std::str::from_utf8(topic).ok().and_then(|topic| AddressKind::parse_key(topic, &joining.namespace)) else {
        return;
    };
    if payload.is_empty() || payload.len() > joining.max_envelope_bytes {
        return;
    }
    if matches!(kind, AddressKind::NodePresence | AddressKind::EnvPresence)
        && let Some(presence) = presence_of(payload, joining.max_envelope_bytes)
    {
        let mut state = lock(&shared.state);
        let node = presence.node_id.clone();
        match (kind, presence.online) {
            (AddressKind::NodePresence, true) => {
                state.gone.remove(&node);
                state.nodes.insert(node);
            }
            (AddressKind::NodePresence, false) => {
                state.nodes.remove(&node);
                state.gone.insert(node.clone());
                drop(state);
                tell(events, BusEvent::NodeLost(node));
                return;
            }
            (_, true) if state.gone.contains(&node) => return,
            (_, true) => {
                state.nodes.insert(node);
            }
            _ => {}
        }
    }
    tell(events, BusEvent::Frame(Frame { kind: kind as u8, target, payload: payload.to_vec() }));
}

impl Link for MqttLink {
    fn publish(&self, kind: AddressKind, target: &str, payload: &[u8]) {
        let key = kind.key(&self.namespace, target);
        if kind == AddressKind::EnvPresence {
            if presence_of(payload, payload.len()).is_some_and(|presence| !presence.online) {
                // Tell everyone, then clear the retained presence of the broker
                ask(self.client.publish(key.clone(), QOS, false, payload.to_vec()));
                ask(self.client.publish(key, QOS, true, Vec::new()));
            } else {
                ask(self.client.publish(key, QOS, true, payload.to_vec()));
            }
            return;
        }
        ask(self.client.publish(key, QOS, false, payload.to_vec()));
    }

    fn linked_nodes(&self) -> Vec<String> {
        lock(&self.shared.state).nodes.iter().cloned().collect()
    }

    fn pending(&self) -> usize {
        usize::from(!lock(&self.shared.state).subscribed)
    }

    fn close(&mut self) {
        if self.closed {
            return;
        }
        self.closed = true;
        let mut state = lock(&self.shared.state);
        if state.connected {
            // Tell the others that the node leaves, and give the broker time to hold it before disconnecting
            let before = state.acknowledged;
            drop(state);
            ask(self.client.publish(AddressKind::NodePresence.key(&self.namespace, &self.node_id), QOS, true, node_presence(&self.namespace, &self.node_id, false)));
            let deadline = Instant::now() + LEAVE_TIMEOUT;
            state = lock(&self.shared.state);
            while state.acknowledged <= before && Instant::now() < deadline {
                state = self.shared.changed.wait_timeout(state, deadline.saturating_duration_since(Instant::now())).map_or_else(|error| error.into_inner().0, |(state, _)| state);
            }
        }
        state.closing = true;
        drop(state);
        ask(self.client.disconnect());
        if let Some(reader) = self.reader.take() {
            wait_for_end(reader);
        }
    }
}

impl Drop for MqttLink {
    fn drop(&mut self) {
        self.close();
    }
}
