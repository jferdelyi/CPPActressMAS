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
use rumqttc::v5::mqttbytes::v5::{Filter, LastWill, Packet, Publish, Subscribe};
use rumqttc::v5::{Client, Connection, Event, MqttOptions, Request};
use rumqttc::{TlsConfiguration, Transport};
use std::collections::{BTreeSet, VecDeque};
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, Condvar, Mutex, MutexGuard, PoisonError};
use std::thread::JoinHandle;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

const QOS: QoS = QoS::AtLeastOnce;

/// How long the broker is given to hold the presence offline of the node before the client disconnects.
const LEAVE_TIMEOUT: Duration = Duration::from_secs(2);

/// How many requests wait for the connection to send them.
const QUEUE: usize = 64;

/// How long a publication waits for room in the queue; after that, none waits until the broker acknowledges one.
const ROOM_TIMEOUT: Duration = Duration::from_secs(2);

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

fn now_ms() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |elapsed| u64::try_from(elapsed.as_millis()).unwrap_or(u64::MAX))
}

/// What the link knows: whether the broker accepted the client and its subscriptions, whether the connection takes what is sent now, the nodes online and those gone,
/// how many publications the broker acknowledged, the first error before the broker accepted the client.
#[derive(Default)]
struct State {
    connected: bool,
    up: bool,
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
        let (client, connection) = Client::new(options, QUEUE);
        let (events, receiver) = channel();
        let shared = Arc::new(Shared { state: Mutex::new(State::default()), changed: Condvar::new() });
        let reader = {
            let shared = Arc::clone(&shared);
            let joining = joining.clone();
            std::thread::spawn(move || read(connection, &shared, &joining, &events))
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

/// A publication of QoS 1, as the connection takes it.
fn publication(topic: String, retain: bool, payload: Vec<u8>) -> Request {
    Request::Publish(Publish { retain, ..Publish::new(topic, QOS, payload, None) })
}

/// The reader: it drives the connection; at each acceptance by the broker it subscribes and publishes the presences
/// (retained), then it hands what comes in to the client. It never waits for the queue of the client, which it alone
/// empties: its own requests go before those that wait there.
fn read(mut connection: Connection, shared: &Shared, joining: &Joining, events: &Sender<BusEvent>) {
    let namespace = &joining.namespace;
    while let Ok(notification) = connection.recv() {
        match notification {
            Ok(Event::Incoming(Packet::ConnAck(_))) => {
                // What is addressed to the client, the network scope, the presences of every environment and node
                let filters = [AddressKind::EnvIn.key(namespace, &joining.environment_id), AddressKind::AllIn.key(namespace, ""), format!("cam/v1/{namespace}/env/+/presence"), format!("cam/v1/{namespace}/node/+/presence")]
                    .into_iter()
                    .map(|topic| Filter { nolocal: true, ..Filter::new(topic, QOS) });
                let mut requests = VecDeque::from([
                    Request::Subscribe(Subscribe::new_many(filters, None)),
                    publication(AddressKind::NodePresence.key(namespace, &joining.node_id), true, node_presence(namespace, &joining.node_id, true)),
                    publication(AddressKind::EnvPresence.key(namespace, &joining.environment_id), true, joining.presence.clone()),
                ]);
                requests.append(&mut connection.eventloop.pending);
                connection.eventloop.pending = requests;
                let mut state = lock(&shared.state);
                if state.closing {
                    return;
                }
                state.connected = true;
                state.up = true;
                drop(state);
                shared.changed.notify_all();
            }
            Ok(Event::Incoming(Packet::SubAck(_))) => {
                lock(&shared.state).subscribed = true;
                shared.changed.notify_all();
            }
            Ok(Event::Incoming(Packet::PubAck(_))) => {
                let mut state = lock(&shared.state);
                state.acknowledged += 1;
                state.up = true; // the queue moves again
                drop(state);
                shared.changed.notify_all();
            }
            Ok(Event::Incoming(Packet::Publish(publish))) => receive(&publish.topic, &publish.payload, shared, joining, events),
            Ok(_) => {}
            Err(error) => {
                let mut state = lock(&shared.state);
                state.up = false;
                if state.closing {
                    return;
                }
                if !state.connected && state.refused.is_none() {
                    state.refused = Some(error.to_string());
                }
                drop(state);
                shared.changed.notify_all();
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

impl MqttLink {
    /// Hands a request to the connection, true once it took it. The queue full, a request waits for room, a moment
    /// only; while the connection is down, or the broker answers no more, nothing empties the queue: the request is
    /// dropped, false.
    fn ask(&self, request: impl Fn(&Client) -> bool) -> bool {
        let deadline = Instant::now() + ROOM_TIMEOUT;
        while !request(&self.client) {
            let mut state = lock(&self.shared.state);
            state.up = state.up && Instant::now() < deadline;
            if !state.up {
                return false;
            }
            drop(state);
            std::thread::sleep(Duration::from_millis(1));
        }
        true
    }

    fn send(&self, topic: &str, retain: bool, payload: &[u8]) -> bool {
        self.ask(|client| client.try_publish(topic, QOS, retain, payload.to_vec()).is_ok())
    }
}

impl Link for MqttLink {
    fn publish(&self, kind: AddressKind, target: &str, payload: &[u8]) {
        let key = kind.key(&self.namespace, target);
        if kind == AddressKind::EnvPresence {
            if presence_of(payload, payload.len()).is_some_and(|presence| !presence.online) {
                // Tell everyone, then clear the retained presence of the broker
                self.send(&key, false, payload);
                self.send(&key, true, &[]);
            } else {
                self.send(&key, true, payload);
            }
            return;
        }
        self.send(&key, false, payload);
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
        let state = lock(&self.shared.state);
        let (up, before) = (state.up, state.acknowledged);
        drop(state);
        // Tell the others that the node leaves, and give the broker time to hold it before disconnecting. The connection
        // down, the broker already said it (last will)
        if up && self.send(&AddressKind::NodePresence.key(&self.namespace, &self.node_id), true, &node_presence(&self.namespace, &self.node_id, false)) {
            let deadline = Instant::now() + LEAVE_TIMEOUT;
            let mut state = lock(&self.shared.state);
            while state.up && state.acknowledged <= before && Instant::now() < deadline {
                state = self.shared.changed.wait_timeout(state, deadline.saturating_duration_since(Instant::now())).map_or_else(|error| error.into_inner().0, |(state, _)| state);
            }
        }
        lock(&self.shared.state).closing = true;
        self.ask(|client| client.try_disconnect().is_ok());
        // A broker that answers no more, or an address that never does, holds the reader: it is left, and ends by itself
        let deadline = Instant::now() + LEAVE_TIMEOUT;
        if let Some(reader) = self.reader.take() {
            while !reader.is_finished() && Instant::now() < deadline {
                std::thread::sleep(Duration::from_millis(1));
            }
            if reader.is_finished() {
                wait_for_end(reader);
            }
        }
    }
}

impl Drop for MqttLink {
    fn drop(&mut self) {
        self.close();
    }
}

#[cfg(test)]
mod tests {
    //! The link through a cut, with a broker of the test: no other one is needed.

    use super::*;
    use std::io::{Read, Write};
    use std::net::{TcpListener, TcpStream};
    use std::sync::atomic::{AtomicBool, AtomicU8, AtomicUsize, Ordering};

    /// Longer than any delay of the link, on a loaded machine.
    const BOUND: Duration = Duration::from_secs(10);

    const ANSWERS: u8 = 0;
    const CUTS: u8 = 1;
    const SILENT: u8 = 2;

    /// The broker of the test: one connection at a time, no message delivered. It answers; or cuts the connection and
    /// each new one at once; or reads nothing and answers no more, as a frozen program.
    struct SmallBroker {
        port: u16,
        mood: Arc<AtomicU8>,
        stop: Arc<AtomicBool>,
        cuts: Arc<AtomicUsize>,
        received: Arc<Mutex<Vec<String>>>,
        thread: Option<JoinHandle<()>>,
    }

    impl SmallBroker {
        fn start() -> Self {
            let listener = TcpListener::bind("127.0.0.1:0").unwrap();
            listener.set_nonblocking(true).unwrap();
            let port = listener.local_addr().unwrap().port();
            let (mood, stop, cuts, received) = (Arc::new(AtomicU8::new(ANSWERS)), Arc::new(AtomicBool::new(false)), Arc::new(AtomicUsize::new(0)), Arc::new(Mutex::new(Vec::new())));
            let thread = {
                let (mood, stop, cuts, received) = (Arc::clone(&mood), Arc::clone(&stop), Arc::clone(&cuts), Arc::clone(&received));
                std::thread::spawn(move || {
                    while !stop.load(Ordering::Acquire) {
                        match listener.accept() {
                            Ok((stream, _)) => {
                                serve(stream, &mood, &stop, &received);
                                cuts.fetch_add(1, Ordering::AcqRel);
                            }
                            Err(_) => std::thread::sleep(Duration::from_millis(5)),
                        }
                    }
                })
            };
            Self { port, mood, stop, cuts, received, thread: Some(thread) }
        }

        fn set(&self, mood: u8) {
            self.mood.store(mood, Ordering::Release);
        }

        /// The connections that ended.
        fn cuts(&self) -> usize {
            self.cuts.load(Ordering::Acquire)
        }

        /// What the clients sent, each connection from its "connect".
        fn received(&self) -> Vec<String> {
            lock(&self.received).clone()
        }
    }

    impl Drop for SmallBroker {
        fn drop(&mut self) {
            self.stop.store(true, Ordering::Release);
            self.thread.take().unwrap().join().unwrap();
        }
    }

    /// One connection, until the client leaves or the broker cuts it.
    fn serve(mut stream: TcpStream, mood: &AtomicU8, stop: &AtomicBool, received: &Mutex<Vec<String>>) {
        stream.set_nonblocking(false).unwrap();
        stream.set_read_timeout(Some(Duration::from_millis(5))).unwrap();
        let mut bytes = Vec::new();
        let mut buffer = [0_u8; 4096];
        while !stop.load(Ordering::Acquire) {
            match mood.load(Ordering::Acquire) {
                CUTS => return,
                SILENT => {
                    std::thread::sleep(Duration::from_millis(5));
                    continue;
                }
                _ => {}
            }
            match stream.read(&mut buffer) {
                Ok(0) => return,
                Ok(size) => bytes.extend_from_slice(&buffer[..size]),
                Err(error) if matches!(error.kind(), std::io::ErrorKind::WouldBlock | std::io::ErrorKind::TimedOut) => {}
                Err(_) => return,
            }
            while let Some((kind, body)) = take_packet(&mut bytes) {
                let (name, answer) = answer(kind, &body);
                lock(received).push(name);
                if kind == 14 || (!answer.is_empty() && stream.write_all(&answer).is_err()) {
                    return;
                }
            }
        }
    }

    /// The first whole packet received: its type, and what follows its length.
    fn take_packet(bytes: &mut Vec<u8>) -> Option<(u8, Vec<u8>)> {
        let mut length = 0;
        let mut start = 1;
        loop {
            let byte = *bytes.get(start)?;
            length |= usize::from(byte & 0x7F) << (7 * (start - 1));
            start += 1;
            if byte < 0x80 {
                break;
            }
        }
        if bytes.len() < start + length {
            return None;
        }
        let kind = bytes[0] >> 4;
        let body = bytes[start..start + length].to_vec();
        bytes.drain(..start + length);
        Some((kind, body))
    }

    /// The name of a packet, and its acknowledgement in MQTT 5: a CONNECT, a PUBLISH of QoS 1, a SUBSCRIBE to four topics.
    fn answer(kind: u8, body: &[u8]) -> (String, Vec<u8>) {
        match kind {
            // At most twenty publications not acknowledged yet, as Mosquitto
            1 => ("connect".into(), vec![0x20, 6, 0, 0, 3, 0x21, 0, 20]),
            3 => {
                let topic = usize::from(body[0]) * 256 + usize::from(body[1]);
                (String::from_utf8_lossy(&body[2..2 + topic]).into_owned(), vec![0x40, 2, body[2 + topic], body[3 + topic]])
            }
            8 => ("subscribe".into(), vec![0x90, 7, body[0], body[1], 0, 1, 1, 1, 1]),
            _ => (format!("packet {kind}"), Vec::new()),
        }
    }

    fn open(broker: &SmallBroker) -> MqttLink {
        let settings = MqttSettings { host: "127.0.0.1".into(), port: broker.port, tls: false, username: String::new(), password: String::new(), ca_file: String::new(), certificate_file: String::new(), key_file: String::new() };
        let joining = Joining { namespace: "cam-test".into(), node_id: "node".into(), environment_id: "client".into(), presence: b"here".to_vec(), max_envelope_bytes: 1 << 20, connect_timeout: Duration::from_secs(5) };
        MqttLink::open(&settings, &joining).unwrap().0
    }

    fn wait_until(condition: impl Fn() -> bool) -> bool {
        let deadline = Instant::now() + BOUND;
        while !condition() {
            if Instant::now() > deadline {
                return false;
            }
            std::thread::sleep(Duration::from_millis(5));
        }
        true
    }

    /// Runs a call that may never return: false once the bound is over, and its thread is left.
    fn returns(call: impl FnOnce() + Send + 'static) -> bool {
        let (done, wait) = channel();
        std::thread::spawn(move || {
            call();
            done.send(()).unwrap();
        });
        wait.recv_timeout(BOUND).is_ok()
    }

    #[test]
    fn a_link_whose_queue_filled_during_a_cut_subscribes_again_before_anything_else() {
        let broker = SmallBroker::start();
        let link = open(&broker);
        broker.set(CUTS);
        assert!(wait_until(|| broker.cuts() >= 2)); // the connection, then a new one
        for index in 0..QUEUE {
            link.publish(AddressKind::EnvIn, &format!("other-{index}"), b"hello");
        }
        lock(&broker.received).clear();
        broker.set(ANSWERS);
        let again = wait_until(|| broker.received().len() >= 4);
        let received = broker.received();
        // Closed first: a link that is blocked would hold the end of a test that fails
        assert!(returns(move || drop(link)) && again, "after the cut: {received:?}");
        assert_eq!(received[..4], ["connect", "subscribe", "cam/v1/cam-test/node/node/presence", "cam/v1/cam-test/env/client/presence"]);
    }

    #[test]
    fn a_cut_blocks_neither_a_publication_nor_the_closing() {
        let broker = SmallBroker::start();
        let link = open(&broker);
        broker.set(CUTS);
        assert!(wait_until(|| broker.cuts() >= 2));
        assert!(returns(move || {
            for _ in 0..3 * QUEUE {
                link.publish(AddressKind::EnvIn, "other", b"hello");
            }
            drop(link);
        }));
    }

    #[test]
    fn a_broker_that_answers_no_more_holds_neither_the_publications_nor_the_closing() {
        let broker = SmallBroker::start();
        let link = open(&broker);
        broker.set(SILENT);
        assert!(returns(move || {
            for _ in 0..3 * QUEUE {
                link.publish(AddressKind::EnvIn, "other", b"hello");
            }
            drop(link);
        }));
    }

    #[test]
    fn a_burst_longer_than_the_queue_arrives_whole() {
        let broker = SmallBroker::start();
        let link = open(&broker);
        for _ in 0..10 * QUEUE {
            link.publish(AddressKind::EnvIn, "other", b"hello");
        }
        let arrived = || broker.received().iter().filter(|name| name.ends_with("/env/other/in")).count();
        assert!(wait_until(|| arrived() == 10 * QUEUE), "{} arrived", arrived());
    }
}
