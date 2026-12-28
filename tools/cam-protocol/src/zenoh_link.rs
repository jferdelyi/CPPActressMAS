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

//! The Zenoh link (transports/transport/zenoh/ZenohTransport.cpp): a session in peer or client mode; the keys of the
//! addresses; a liveliness token for the node of the client and one for its environment; the presence of the client
//! served to whoever asks; the presences of the others asked when their token appears, their departure when it goes.
//! As in the C++, only what another process sends is heard, and nothing is sent back to this one.

use crate::error::{Error, ErrorKind, Result};
use crate::link::{AddressKind, BusEvent, Frame, Joining, Link, ZenohCertificates, ZenohMode, ZenohOptions, tell, wait_for_end};
use std::collections::BTreeSet;
use std::sync::mpsc::{Receiver, Sender, channel};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};
use zenoh::Wait;
use zenoh::liveliness::LivelinessToken;
use zenoh::pubsub::Subscriber;
use zenoh::qos::{CongestionControl, Priority};
use zenoh::query::{QueryTarget, Queryable};
use zenoh::sample::{Locality, SampleKind};

/// How long a presence asked is awaited (ZenohTransport::request_presence of the C++).
const PRESENCE_TIMEOUT: Duration = Duration::from_secs(2);

/// What the link knows of the namespace: the nodes alive, the environments whose presence is asked and not answered.
#[derive(Default)]
struct Known {
    nodes: BTreeSet<String>,
    asked: BTreeSet<String>,
}

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

fn zenoh_error(what: &str, error: &zenoh::Error) -> Error {
    Error::new(ErrorKind::Io, format!("{what}: {error}"))
}

/// A value of the configuration of Zenoh: a text or a list of texts, in JSON.
fn json(value: impl Into<serde_json::Value>) -> String {
    value.into().to_string()
}

/// Refuse what would leave a part of the session unchecked or in clear, as the C++ does: a file missing, a point in clear
/// beside the certificates, an encrypted point without them.
fn check_certificates(options: &ZenohOptions) -> Result<()> {
    let refused = |reason: String| Err(Error::new(ErrorKind::InvalidConfiguration, reason));
    if let Some(files) = &options.certificates {
        for (what, file) in [("the authority (ca=)", &files.ca_file), ("the certificate (cert=)", &files.certificate_file), ("the key (key=)", &files.key_file)] {
            if file.is_empty() {
                return refused(format!("zenoh with certificates needs three files: {what} is missing"));
            }
            if let Err(error) = std::fs::File::open(file) {
                return refused(format!("cannot read {file}: {error}"));
            }
        }
    }
    for point in options.connect.iter().chain(&options.listen) {
        match (options.certificates.is_some(), point.starts_with("tls/")) {
            (true, false) => return refused(format!("with certificates, a zenoh endpoint is tls/host:port: {point}")),
            (false, true) => return refused(format!("a tls/ endpoint needs certificates: {point}")),
            _ => {}
        }
    }
    Ok(())
}

/// True for an endpoint that only this machine reaches: `tcp/127.0.0.1:7447`, `tls/localhost:7447`, `tcp/[::1]:7447`.
fn is_of_the_machine(endpoint: &str) -> bool {
    let address = endpoint.split_once('/').map_or(endpoint, |(_, address)| address);
    let host = address.rsplit_once(':').map_or(address, |(host, _)| host);
    // 127.example.org is a name, which anyone may own: digits and dots only
    host == "localhost" || host == "[::1]" || (host.starts_with("127.") && host.chars().all(|letter| letter.is_ascii_digit() || letter == '.'))
}

/// Where the others may link to a peer that names no place to listen: on the machine when all it reaches is there,
/// everywhere otherwise, and never in clear with certificates.
fn default_listen(options: &ZenohOptions) -> String {
    let scheme = if options.certificates.is_some() { "tls" } else { "tcp" };
    if options.multicast_scouting || options.connect.is_empty() || !options.connect.iter().all(|point| is_of_the_machine(point)) {
        return format!("{scheme}/[::]:0");
    }
    format!("{scheme}/{}:0", if options.connect[0].contains("/[::1]") { "[::1]" } else { "127.0.0.1" })
}

/// The configuration of a session.
fn configuration(options: &ZenohOptions) -> std::result::Result<zenoh::Config, zenoh::Error> {
    let mut config = zenoh::Config::default();
    config.insert_json5("mode", if options.mode == ZenohMode::Client { "\"client\"" } else { "\"peer\"" })?;
    config.insert_json5("scouting/multicast/enabled", if options.multicast_scouting { "true" } else { "false" })?;
    if !options.connect.is_empty() {
        config.insert_json5("connect/endpoints", &json(options.connect.clone()))?;
    }
    if !options.listen.is_empty() {
        config.insert_json5("listen/endpoints", &json(options.listen.clone()))?;
    } else if options.mode == ZenohMode::Peer {
        config.insert_json5("listen/endpoints", &json(vec![default_listen(options)]))?;
    }
    if let Some(ZenohCertificates { ca_file, certificate_file, key_file }) = &options.certificates {
        // Both ends of every link show theirs; the authority is what is trusted, not the name in a certificate
        config.insert_json5("transport/link/tls/root_ca_certificate", &json(ca_file.as_str()))?;
        config.insert_json5("transport/link/tls/enable_mtls", "true")?;
        config.insert_json5("transport/link/tls/verify_name_on_connect", "false")?;
        for end in ["listen", "connect"] {
            config.insert_json5(&format!("transport/link/tls/{end}_certificate"), &json(certificate_file.as_str()))?;
            config.insert_json5(&format!("transport/link/tls/{end}_private_key"), &json(key_file.as_str()))?;
        }
    }
    Ok(config)
}

/// A namespace joined through Zenoh.
pub struct ZenohLink {
    session: zenoh::Session,
    namespace: String,
    known: Arc<Mutex<Known>>,
    // Alive with the link: dropping them undeclares them, and the others see the client leave
    subscribers: Vec<Subscriber<()>>,
    queryable: Option<Queryable<()>>,
    tokens: Vec<LivelinessToken>,
    asks: Option<Sender<String>>,
    asker: Option<JoinHandle<()>>,
    closed: bool,
}

/// The node and the environment a liveliness key names: `cam/v1/<ns>/live/node/<node>[/env/<environment>]`.
fn parse_live_key<'a>(key: &'a str, prefix: &str) -> Option<(&'a str, Option<&'a str>)> {
    let rest = key.strip_prefix(prefix)?;
    match rest.split_once('/') {
        None => Some((rest, None)),
        Some((node, tail)) => Some((node, Some(tail.strip_prefix("env/")?))),
    }
}

impl ZenohLink {
    /// Open the session, declare the subscribers, the queryable of the presence and the tokens; with peers named,
    /// wait for the first link (an unreachable peer is an error, as a broker would be).
    pub fn open(options: &ZenohOptions, joining: &Joining) -> Result<(Self, Receiver<BusEvent>)> {
        if options.connect.is_empty() && options.listen.is_empty() && !options.multicast_scouting {
            return Err(Error::new(ErrorKind::InvalidConfiguration, "zenoh needs an endpoint: zenoh://host:port, ?listen=tcp/host:port or ?scouting=multicast"));
        }
        check_certificates(options)?;
        let config = configuration(options).map_err(|error| zenoh_error("zenoh configuration refused", &error))?;
        let session = zenoh::open(config).wait().map_err(|error| zenoh_error("zenoh session failed", &error))?;
        let (events, receiver) = channel();
        let mut link = Self { session, namespace: joining.namespace.clone(), known: Arc::new(Mutex::new(Known::default())), subscribers: Vec::new(), queryable: None, tokens: Vec::new(), asks: None, asker: None, closed: false };
        link.declare(joining, &events)?;
        if !options.connect.is_empty() {
            let deadline = Instant::now() + joining.connect_timeout;
            while !link.reached() {
                if Instant::now() >= deadline {
                    link.close();
                    let certificates = if options.certificates.is_some() { ", or it refused the certificate, or its own is refused" } else { "" };
                    return Err(Error::new(ErrorKind::Unreachable, format!("no zenoh peer reached at {}{certificates}", options.connect.join(", "))));
                }
                std::thread::sleep(Duration::from_millis(20));
            }
            // Let the declarations (subscribers, tokens) cross the new link before the first publication
            std::thread::sleep(Duration::from_millis(50));
        }
        Ok((link, receiver))
    }

    /// True once a peer or a router is linked.
    fn reached(&self) -> bool {
        let info = self.session.info();
        info.peers_zid().wait().next().is_some() || info.routers_zid().wait().next().is_some()
    }

    /// Declares the client in the namespace, in an order that counts: what it listens to first, its tokens last, so that
    /// whoever sees them can already ask its presence.
    fn declare(&mut self, joining: &Joining, events: &Sender<BusEvent>) -> Result<()> {
        self.listen(joining, events)?;
        let asks = self.start_asker(joining, events);
        self.asks = Some(asks.clone());
        self.watch_the_others(joining, events, asks)?;
        self.serve_presence(joining)?;
        self.declare_tokens(joining)
    }

    /// What is addressed to the client, the network scope, and the presence of every environment.
    fn listen(&mut self, joining: &Joining, events: &Sender<BusEvent>) -> Result<()> {
        let namespace = joining.namespace.clone();
        let max_bytes = joining.max_envelope_bytes;
        for key in [AddressKind::EnvIn.key(&namespace, &joining.environment_id), AddressKind::AllIn.key(&namespace, ""), format!("cam/v1/{namespace}/env/*/presence")] {
            let events = events.clone();
            let namespace = namespace.clone();
            let subscriber = self
                .session
                .declare_subscriber(key)
                .allowed_origin(Locality::Remote)
                .callback(move |sample| {
                    let payload = sample.payload().to_bytes();
                    if payload.is_empty() || payload.len() > max_bytes {
                        return;
                    }
                    if let Some((kind, target)) = AddressKind::parse_key(sample.key_expr().as_str(), &namespace) {
                        tell(&events, BusEvent::Frame(Frame { kind: kind as u8, target, payload: payload.into_owned() }));
                    }
                })
                .wait()
                .map_err(|error| zenoh_error("zenoh subscriber refused", &error))?;
            self.subscribers.push(subscriber);
        }
        Ok(())
    }

    /// The presences of the others are asked from a thread of the link, never from a callback of Zenoh: gives where to
    /// ask one.
    fn start_asker(&mut self, joining: &Joining, events: &Sender<BusEvent>) -> Sender<String> {
        let max_bytes = joining.max_envelope_bytes;
        let (asks, asked) = channel::<String>();
        let asker_session = self.session.clone();
        let asker_events = events.clone();
        let asker_known = Arc::clone(&self.known);
        let asker_namespace = joining.namespace.clone();
        self.asker = Some(std::thread::spawn(move || {
            for environment in asked {
                let selector = format!("{}?what=presence", AddressKind::EnvQuery.key(&asker_namespace, &environment));
                if let Ok(replies) = asker_session.get(selector).target(QueryTarget::BestMatching).timeout(PRESENCE_TIMEOUT).wait() {
                    while let Ok(reply) = replies.recv() {
                        if let Ok(sample) = reply.result() {
                            let payload = sample.payload().to_bytes().into_owned();
                            if !payload.is_empty() && payload.len() <= max_bytes {
                                tell(&asker_events, BusEvent::Frame(Frame { kind: AddressKind::EnvPresence as u8, target: environment.clone(), payload }));
                            }
                        }
                    }
                }
                lock(&asker_known).asked.remove(&environment);
            }
        }));
        asks
    }

    /// The liveliness of the other nodes and environments, the history included for the newcomer the client is.
    fn watch_the_others(&mut self, joining: &Joining, events: &Sender<BusEvent>, asks: Sender<String>) -> Result<()> {
        let prefix = live_prefix(&joining.namespace);
        let own_node = joining.node_id.clone();
        let known = Arc::clone(&self.known);
        let live_events = events.clone();
        let live_prefix = prefix.clone();
        let liveliness = self
            .session
            .liveliness()
            .declare_subscriber(format!("{prefix}**"))
            .history(true)
            .callback(move |sample| {
                if let Some((node, environment)) = parse_live_key(sample.key_expr().as_str(), &live_prefix)
                    && node != own_node
                {
                    on_liveliness(node, environment, sample.kind() == SampleKind::Put, &known, &live_events, &asks);
                }
            })
            .wait()
            .map_err(|error| zenoh_error("zenoh liveliness subscriber refused", &error))?;
        self.subscribers.push(liveliness);
        Ok(())
    }

    /// The presence of the client, served to whoever asks (on the key of the query, which accepts only the replies
    /// whose key intersects its own).
    fn serve_presence(&mut self, joining: &Joining) -> Result<()> {
        let presence = joining.presence.clone();
        let queryable = self
            .session
            .declare_queryable(AddressKind::EnvQuery.key(&joining.namespace, &joining.environment_id))
            .complete(true)
            .allowed_origin(Locality::Remote)
            .callback(move |query| {
                if query.parameters().as_str().contains("what=presence") {
                    let_go(query.reply(query.key_expr().clone(), presence.clone()).wait());
                }
            })
            .wait()
            .map_err(|error| zenoh_error("zenoh queryable refused", &error))?;
        self.queryable = Some(queryable);
        Ok(())
    }

    /// The tokens of the client: its node, then its environment.
    fn declare_tokens(&mut self, joining: &Joining) -> Result<()> {
        let prefix = live_prefix(&joining.namespace);
        for key in [format!("{prefix}{}", joining.node_id), format!("{prefix}{}/env/{}", joining.node_id, joining.environment_id)] {
            let token = self.session.liveliness().declare_token(key).wait().map_err(|error| zenoh_error("zenoh token refused", &error))?;
            self.tokens.push(token);
        }
        Ok(())
    }
}

/// A node or an environment that appears or goes: its presence is asked once, its end is told.
fn on_liveliness(node: &str, environment: Option<&str>, alive: bool, known: &Mutex<Known>, events: &Sender<BusEvent>, asks: &Sender<String>) {
    let mut known = lock(known);
    match (environment, alive) {
        (None, true) => {
            known.nodes.insert(node.to_string());
        }
        (None, false) => {
            known.nodes.remove(node);
            tell(events, BusEvent::NodeLost(node.to_string()));
        }
        (Some(environment), true) => {
            known.nodes.insert(node.to_string());
            if known.asked.insert(environment.to_string()) {
                ask_presence(asks, environment.to_string());
            }
        }
        (Some(environment), false) => {
            known.asked.remove(environment);
            tell(events, BusEvent::EnvironmentLost(environment.to_string()));
        }
    }
}

/// Where the liveliness keys of a namespace start.
fn live_prefix(namespace: &str) -> String {
    format!("cam/v1/{namespace}/live/node/")
}

/// Asks the thread of the link for the presence of an environment.
#[expect(clippy::let_underscore_must_use, reason = "the thread has ended: the link is closing")]
fn ask_presence(asks: &Sender<String>, environment: String) {
    let _ = asks.send(environment);
}

/// Lets go of what a session answers to a publication, a reply or its closing.
#[expect(clippy::let_underscore_must_use, reason = "refused only by a session already closed: nobody is left to receive")]
fn let_go(answer: zenoh::Result<()>) {
    let _ = answer;
}

impl Link for ZenohLink {
    fn publish(&self, kind: AddressKind, target: &str, payload: &[u8]) {
        // The C++ also restricts the destination to the other processes; that option is unstable in the crate, and the
        // subscribers of this client hear the other processes only, so nothing comes back to it
        let_go(self.session.put(kind.key(&self.namespace, target), payload.to_vec()).congestion_control(CongestionControl::Block).priority(Priority::Data).wait());
    }

    fn linked_nodes(&self) -> Vec<String> {
        lock(&self.known).nodes.iter().cloned().collect()
    }

    fn pending(&self) -> usize {
        lock(&self.known).asked.len()
    }

    fn close(&mut self) {
        if self.closed {
            return;
        }
        self.closed = true;
        // The tokens go first: the others see the client leave
        self.tokens.clear();
        self.queryable = None;
        self.subscribers.clear();
        self.asks = None;
        if let Some(asker) = self.asker.take() {
            wait_for_end(asker);
        }
        let_go(self.session.close().wait());
    }
}

impl Drop for ZenohLink {
    fn drop(&mut self) {
        self.close();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_liveliness_key_names_a_node_or_an_environment_of_a_node() {
        let prefix = "cam/v1/site/live/node/";
        assert_eq!(parse_live_key("cam/v1/site/live/node/n1", prefix), Some(("n1", None)));
        assert_eq!(parse_live_key("cam/v1/site/live/node/n1/env/e1", prefix), Some(("n1", Some("e1"))));
        assert_eq!(parse_live_key("cam/v1/site/live/node/n1/other/e1", prefix), None);
        assert_eq!(parse_live_key("cam/v1/lyon/live/node/n1", prefix), None);
    }
}
