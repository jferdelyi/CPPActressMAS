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

//! A client of the administration channel (docs/ADMIN.md), on the machine bus or Zenoh. It joins a namespace as a client, a
//! member of the space that is not an environment (protocol 1.2), as cam::Client does in C++: it announces its presence,
//! learns the environments from theirs, sends a request to the id of an environment and waits for the answer of
//! cam-admin, addressed to a reply id of its own. It also sends a message to an agent, outside the channel, as any
//! member of the space can.

use crate::envelope::{
    ContentEncoding, Envelope, EnvelopeKind, MAX_ENVELOPE_BYTES, Payload, Presence, PresenceKind, StreamKind, TargetKind, VERSION_MINOR, is_valid_namespace,
};
use crate::error::{Error, ErrorKind, Result};
use crate::identity::{generate_agent_id, generate_epoch, generate_uuid};
use crate::machine_bus::{AddressKind, BusEvent};
use crate::network::{Joining, Link, Network};
use crate::protobuf;
use serde_json::Value;
use std::collections::{BTreeMap, HashMap};
use std::sync::mpsc::{Receiver, RecvTimeoutError};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

/// How a client joins.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ClientConfig {
    /// The namespace joined.
    pub namespace: String,
    /// The name of the client, announced in its presence.
    pub name: String,
    /// The largest envelope accepted.
    pub max_envelope_bytes: usize,
    /// The network: the loopback of the machine by default.
    pub network: Network,
    /// How long the first link to a peer named by the network is awaited (TransportConfig::m_connect_timeout of the C++).
    pub connect_timeout: Duration,
}

impl Default for ClientConfig {
    fn default() -> Self {
        Self { namespace: "default".into(), name: "cam".into(), max_envelope_bytes: MAX_ENVELOPE_BYTES, network: Network::default(), connect_timeout: Duration::from_secs(5) }
    }
}

/// An environment of the namespace, from its presence.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EnvironmentInfo {
    /// Its id.
    pub id: String,
    /// Its name.
    pub name: String,
    /// The node (process) that hosts it.
    pub node_id: String,
    /// The number of agents (and adapters) its presence names.
    pub agents: usize,
    /// When its presence was written, in milliseconds since the epoch.
    pub timestamp_ms: u64,
    /// The version of the envelope of its presence: major, minor.
    pub version: (u8, u8),
}

/// The content of a message to an agent, as MessageContent of the C++: a text (`Message::as_text()` reads it) or JSON
/// (`Message::as_json()`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum MessageContent {
    /// A text, encoded in UTF-8.
    Text(String),
    /// A JSON value.
    Json(Value),
}

/// A client of the administration channel, joined to a namespace.
pub struct AdminClient {
    config: ClientConfig,
    link: Box<dyn Link>,
    events: Receiver<BusEvent>,
    node_id: String,
    id: String,
    epoch: u32,
    sequences: HashMap<String, u64>,
    presences: BTreeMap<String, EnvironmentInfo>,
    /// The other clients of the namespace, by id, with their node: never environments, they still say a process was heard.
    clients: BTreeMap<String, String>,
    replies: Vec<Envelope>,
    rejected: usize,
    joined: bool,
}

fn now_ms() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |elapsed| u64::try_from(elapsed.as_millis()).unwrap_or(u64::MAX))
}

impl AdminClient {
    /// Join a namespace: open its network, which announces the presence of the client to every process.
    pub fn join(config: ClientConfig) -> Result<Self> {
        if !is_valid_namespace(&config.namespace) {
            return Err(Error::new(ErrorKind::InvalidConfiguration, format!("invalid namespace {}", config.namespace)));
        }
        let node_id = generate_uuid();
        let id = generate_uuid();
        let mut sequences = HashMap::new();
        let parts = (node_id.clone(), id.clone(), generate_epoch());
        let presence = presence_envelope(&config, &parts, &mut sequences, true);
        let joining = Joining {
            namespace: config.namespace.clone(),
            node_id: node_id.clone(),
            environment_id: id.clone(),
            presence: protobuf::encode(&presence),
            max_envelope_bytes: config.max_envelope_bytes,
            connect_timeout: config.connect_timeout,
        };
        let (link, events) = crate::network::open(&config.network, &joining)?;
        let epoch = parts.2;
        Ok(Self {
            config,
            link,
            events,
            node_id,
            id,
            epoch,
            sequences,
            presences: BTreeMap::new(),
            clients: BTreeMap::new(),
            replies: Vec::new(),
            rejected: 0,
            joined: true,
        })
    }

    /// The node id of the client.
    pub fn node_id(&self) -> &str {
        &self.node_id
    }

    /// The id of the client in the namespace (the one its presence announces).
    pub fn id(&self) -> &str {
        &self.id
    }

    /// The node ids of the processes of the namespace the client knows now.
    pub fn linked_nodes(&self) -> Vec<String> {
        self.link.linked_nodes()
    }

    /// The envelopes received that could not be decoded.
    pub fn rejected(&self) -> usize {
        self.rejected
    }

    /// Learn the environments: wait until the network waits for nothing more (a hello, a presence asked), every process
    /// has announced an environment or a client, and nothing more came for `quiet`; at most `timeout`. On the machine bus a process
    /// sends the presences it keeps right after its hello; on Zenoh each environment answers when its token appears.
    pub fn discover(&mut self, quiet: Duration, timeout: Duration) {
        let deadline = Instant::now() + timeout;
        loop {
            let now = Instant::now();
            if now >= deadline {
                return;
            }
            match self.events.recv_timeout(quiet.min(deadline - now)) {
                Ok(event) => self.handle(event),
                Err(RecvTimeoutError::Timeout) => {
                    if self.discovered() {
                        return;
                    }
                }
                Err(RecvTimeoutError::Disconnected) => return,
            }
        }
    }

    /// True when the network waits for nothing more and every process has announced an environment or a client.
    fn discovered(&self) -> bool {
        self.link.pending() == 0
            && self.link.linked_nodes().iter().all(|node| {
                self.presences.values().any(|environment| &environment.node_id == node) || self.clients.values().any(|client| client == node)
            })
    }

    /// The environments of the namespace, online, by name then id (no client: neither this one nor another).
    pub fn environments(&self) -> Vec<EnvironmentInfo> {
        let mut environments: Vec<EnvironmentInfo> = self.presences.values().cloned().collect();
        environments.sort_by(|left, right| left.name.cmp(&right.name).then_with(|| left.id.cmp(&right.id)));
        environments
    }

    /// The environment that a text names: its id, its name, or the start of its id.
    pub fn find(&self, query: &str) -> Result<EnvironmentInfo> {
        if let Some(found) = self.presences.get(query) {
            return Ok(found.clone());
        }
        for candidates in [
            self.environments().into_iter().filter(|environment| environment.name == query).collect::<Vec<_>>(),
            self.environments().into_iter().filter(|environment| environment.id.starts_with(query)).collect::<Vec<_>>(),
        ] {
            match candidates.as_slice() {
                [] => {}
                [only] => return Ok(only.clone()),
                several => {
                    let ids: Vec<&str> = several.iter().map(|environment| environment.id.as_str()).collect();
                    return Err(Error::new(ErrorKind::Ambiguous, format!("several environments match {query}: {}", ids.join(", "))));
                }
            }
        }
        Err(Error::new(ErrorKind::UnknownEnvironment, format!("no environment {query} in namespace {}", self.config.namespace)))
    }

    /// Ask an environment, by its id, and wait for the answer of its administration service, at most `timeout`.
    pub fn ask(&mut self, environment_id: &str, request: &Value, timeout: Duration) -> Result<Value> {
        let reply_id = self.send_request(environment_id, request)?;
        self.wait_for(&reply_id, environment_id, Instant::now() + timeout, timeout)
    }

    /// Ask several environments at once, each by its id, and wait for every answer, at most `timeout` in all: every
    /// request leaves before the first answer is awaited, so the wait is that of the slowest environment, not the sum of
    /// them. The answers come in the order of the requests; a request to an unknown environment is not sent and gets its
    /// error.
    pub fn ask_all(&mut self, requests: &[(String, Value)], timeout: Duration) -> Vec<Result<Value>> {
        let deadline = Instant::now() + timeout;
        let sent: Vec<Result<String>> = requests.iter().map(|(environment_id, request)| self.send_request(environment_id, request)).collect();
        sent.into_iter()
            .zip(requests)
            .map(|(reply_id, (environment_id, _))| reply_id.and_then(|reply_id| self.wait_for(&reply_id, environment_id, deadline, timeout)))
            .collect()
    }

    /// Send a request to an environment, by its id: the reply address its answer will come to.
    fn send_request(&mut self, environment_id: &str, request: &Value) -> Result<String> {
        // A request to an unknown environment is not sent (Environment::ask_environment of the C++)
        if !self.presences.contains_key(environment_id) {
            return Err(Error::new(ErrorKind::UnknownEnvironment, format!("unknown environment {environment_id}")));
        }
        let reply_id = generate_agent_id();
        let content = serde_json::to_vec(request).map_err(|error| Error::invalid(format!("request not encoded: {error}")))?;
        let envelope = Envelope {
            version_minor: VERSION_MINOR,
            kind: EnvelopeKind::Message,
            sender_environment: self.id.clone(),
            epoch: self.epoch,
            stream_kind: StreamKind::In,
            stream_target: environment_id.to_string(),
            sequence: self.next_sequence(AddressKind::EnvIn, environment_id),
            sender_agent: reply_id.clone(),
            target_kind: TargetKind::Environment,
            target_id: environment_id.to_string(),
            content_encoding: ContentEncoding::Json,
            content,
            ..Envelope::default()
        };
        self.link.publish(AddressKind::EnvIn, environment_id, &protobuf::encode(&envelope));
        Ok(reply_id)
    }

    /// Wait for the answer that comes to a reply address, until `deadline` (`timeout` after the request, for its error).
    fn wait_for(&mut self, reply_id: &str, environment_id: &str, deadline: Instant, timeout: Duration) -> Result<Value> {
        loop {
            if let Some(position) = self.replies.iter().position(|reply| reply.target_id == reply_id) {
                let reply = self.replies.remove(position);
                return answer(&reply);
            }
            let now = Instant::now();
            if now >= deadline {
                return Err(Error::new(ErrorKind::Timeout, format!("no answer from {environment_id} within {} ms", timeout.as_millis())));
            }
            match self.events.recv_timeout(deadline - now) {
                Ok(event) => self.handle(event),
                Err(RecvTimeoutError::Timeout) => {}
                Err(RecvTimeoutError::Disconnected) => return Err(Error::new(ErrorKind::Io, "the network stopped")),
            }
        }
    }

    /// Send a message to an agent of an environment, by their ids, as cam::Client::send does in C++: from a sender id of
    /// its own and the name of the client. Nothing is awaited; a reply of the agent, if it makes one, is not read.
    pub fn send(&mut self, environment_id: &str, agent_id: &str, content: &MessageContent) -> Result<()> {
        // A message to an unknown environment is not sent, as a request is not
        if !self.presences.contains_key(environment_id) {
            return Err(Error::new(ErrorKind::UnknownEnvironment, format!("unknown environment {environment_id}")));
        }
        let sequence = self.next_sequence(AddressKind::EnvIn, environment_id);
        let parts = (self.id.clone(), self.epoch, sequence);
        let envelope = message_envelope(&parts, &self.config.name, environment_id, agent_id, content)?;
        self.link.publish(AddressKind::EnvIn, environment_id, &protobuf::encode(&envelope));
        Ok(())
    }

    /// Leave the namespace: announce the client offline, then close the network.
    pub fn leave(mut self) {
        self.leave_now();
    }

    fn leave_now(&mut self) {
        if !self.joined {
            return;
        }
        self.joined = false;
        let parts = (self.node_id.clone(), self.id.clone(), self.epoch);
        let offline = presence_envelope(&self.config, &parts, &mut self.sequences, false);
        self.link.publish(AddressKind::EnvPresence, &self.id, &protobuf::encode(&offline));
        self.link.close();
    }

    fn next_sequence(&mut self, kind: AddressKind, target: &str) -> u64 {
        next_sequence(&mut self.sequences, &self.config.namespace, kind, target)
    }

    fn handle(&mut self, event: BusEvent) {
        match event {
            BusEvent::NodeLost(node) => {
                self.presences.retain(|_, environment| environment.node_id != node);
                self.clients.retain(|_, client| *client != node);
            }
            BusEvent::EnvironmentLost(environment) => {
                self.presences.remove(&environment);
                self.clients.remove(&environment);
            }
            BusEvent::Frame(frame) => {
                let kind = AddressKind::from_byte(frame.kind);
                let to_me = kind == Some(AddressKind::EnvIn) && frame.target == self.id;
                // The presence of a node (MQTT: its last will) takes its environments with it when it goes offline
                if !matches!(kind, Some(AddressKind::EnvPresence | AddressKind::NodePresence)) && !to_me {
                    return; // for another process
                }
                let envelope = match protobuf::decode(&frame.payload, self.config.max_envelope_bytes) {
                    Ok(envelope) => envelope,
                    Err(_) => {
                        self.rejected += 1;
                        return;
                    }
                };
                if to_me {
                    if envelope.kind == EnvelopeKind::Message && envelope.target_kind == TargetKind::Id {
                        self.replies.push(envelope);
                    }
                    return;
                }
                if let Payload::Presence(presence) = &envelope.payload {
                    self.on_presence(presence, (envelope.version_major, envelope.version_minor));
                }
            }
        }
    }

    fn on_presence(&mut self, presence: &Presence, version: (u8, u8)) {
        if presence.environment_id == self.id {
            return;
        }
        // The presence of a node (its environment id is its node id; MQTT retains it, and its last will says it
        // offline) is not an environment: offline, it takes the environments of the node with it
        if presence.environment_id == presence.node_id {
            if !presence.online {
                let node = presence.node_id.clone();
                self.presences.retain(|_, environment| environment.node_id != node);
                self.clients.retain(|_, client| *client != node);
            }
            return;
        }
        // An offline presence made by a transport (end of a liveliness) has no kind: whatever the member was, it left
        if !presence.online {
            self.presences.remove(&presence.environment_id);
            self.clients.remove(&presence.environment_id);
            return;
        }
        // A client is a member of the space, not an environment: no list shows it, no request goes to it
        if presence.kind == PresenceKind::Client {
            self.presences.remove(&presence.environment_id);
            self.clients.insert(presence.environment_id.clone(), presence.node_id.clone());
            return;
        }
        self.clients.remove(&presence.environment_id);
        self.presences.insert(
            presence.environment_id.clone(),
            EnvironmentInfo {
                id: presence.environment_id.clone(),
                name: presence.environment_name.clone(),
                node_id: presence.node_id.clone(),
                agents: presence.agents.len(),
                timestamp_ms: presence.timestamp_ms,
                version,
            },
        );
    }
}

impl Drop for AdminClient {
    fn drop(&mut self) {
        self.leave_now();
    }
}

/// The next sequence of the flow of an address, from 1 (Endpoint::enqueue of the C++).
fn next_sequence(sequences: &mut HashMap<String, u64>, namespace: &str, kind: AddressKind, target: &str) -> u64 {
    let sequence = sequences.entry(kind.key(namespace, target)).or_insert(0);
    *sequence += 1;
    *sequence
}

/// The presence of the client: a client, which names no agent (Member::announce_presence of the C++).
fn presence_envelope(config: &ClientConfig, parts: &(String, String, u32), sequences: &mut HashMap<String, u64>, online: bool) -> Envelope {
    let (node_id, id, epoch) = parts;
    Envelope {
        version_minor: VERSION_MINOR,
        kind: EnvelopeKind::Presence,
        sender_environment: id.clone(),
        epoch: *epoch,
        stream_kind: StreamKind::Presence,
        stream_target: id.clone(),
        sequence: next_sequence(sequences, &config.namespace, AddressKind::EnvPresence, id),
        payload: Payload::Presence(Presence {
            node_id: node_id.clone(),
            environment_id: id.clone(),
            environment_name: config.name.clone(),
            namespace: config.namespace.clone(),
            online,
            turn: None,
            timestamp_ms: now_ms(),
            agents: Vec::new(),
            kind: PresenceKind::Client,
        }),
        ..Envelope::default()
    }
}

/// A message by id to an agent of an environment, on the flow into that environment: `parts` are the id of the client,
/// its epoch and the sequence of the flow (Environment::send of the C++, to an agent of another environment).
fn message_envelope(parts: &(String, u32, u64), sender_name: &str, environment_id: &str, agent_id: &str, content: &MessageContent) -> Result<Envelope> {
    let (id, epoch, sequence) = parts;
    let (content_encoding, content) = match content {
        MessageContent::Text(text) => (ContentEncoding::Text, text.as_bytes().to_vec()),
        MessageContent::Json(value) => (ContentEncoding::Json, serde_json::to_vec(value).map_err(|error| Error::invalid(format!("content not encoded: {error}")))?),
    };
    Ok(Envelope {
        version_minor: VERSION_MINOR,
        kind: EnvelopeKind::Message,
        sender_environment: id.clone(),
        epoch: *epoch,
        stream_kind: StreamKind::In,
        stream_target: environment_id.to_string(),
        sequence: *sequence,
        sender_agent: generate_agent_id(),
        sender_name: sender_name.to_string(),
        target_kind: TargetKind::Id,
        target_id: agent_id.to_string(),
        content_encoding,
        content,
        ..Envelope::default()
    })
}

/// The JSON value of an answer: the answer takes the encoding of the request (JSON), or a JSON text.
fn answer(reply: &Envelope) -> Result<Value> {
    match reply.content_encoding {
        ContentEncoding::Json | ContentEncoding::Text => {
            serde_json::from_slice(&reply.content).map_err(|error| Error::invalid(format!("answer not JSON: {error}")))
        }
        other => Err(Error::new(ErrorKind::NotSupported, format!("answer in the encoding {other:?}, not read by this library"))),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::machine_bus::{Frame, MachineBus};
    use serde_json::json;
    use std::sync::Mutex;
    use std::sync::mpsc::{Sender, channel};

    /// A network that answers the requests only once it has received `wanted` of them, each with the environment it was
    /// sent to: a client that waits for an answer before it sends its next request never gets one.
    struct AnswersTogether {
        wanted: usize,
        client_id: String,
        seen: Mutex<Vec<Envelope>>,
        events: Sender<BusEvent>,
    }

    impl Link for AnswersTogether {
        fn publish(&self, _kind: AddressKind, _target: &str, payload: &[u8]) {
            let mut seen = self.seen.lock().unwrap();
            seen.push(protobuf::decode(payload, MAX_ENVELOPE_BYTES).unwrap());
            if seen.len() < self.wanted {
                return;
            }
            // The answers in the reverse order of the requests: each one is found by its reply address
            for request in seen.iter().rev() {
                let reply = Envelope {
                    kind: EnvelopeKind::Message,
                    sender_environment: request.target_id.clone(),
                    stream_target: self.client_id.clone(),
                    sender_agent: "cam-admin".into(),
                    target_kind: TargetKind::Id,
                    target_id: request.sender_agent.clone(),
                    content_encoding: ContentEncoding::Json,
                    content: serde_json::to_vec(&json!({"answered": request.target_id})).unwrap(),
                    ..Envelope::default()
                };
                let frame = Frame { kind: AddressKind::EnvIn as u8, target: self.client_id.clone(), payload: protobuf::encode(&reply) };
                self.events.send(BusEvent::Frame(frame)).unwrap();
            }
        }

        fn linked_nodes(&self) -> Vec<String> {
            Vec::new()
        }

        fn pending(&self) -> usize {
            0
        }

        fn close(&mut self) {}
    }

    /// A client on that network, knowing `count` environments: their ids.
    fn answered_together(wanted: usize, count: usize) -> (AdminClient, Vec<String>) {
        let (events_in, events) = channel();
        let id = generate_uuid();
        let link = AnswersTogether { wanted, client_id: id.clone(), seen: Mutex::new(Vec::new()), events: events_in };
        let ids: Vec<String> = (0..count).map(|_| generate_uuid()).collect();
        let presences = ids
            .iter()
            .map(|environment| {
                let info = EnvironmentInfo { id: environment.clone(), name: environment.clone(), node_id: generate_uuid(), agents: 0, timestamp_ms: 0, version: (1, 2) };
                (environment.clone(), info)
            })
            .collect();
        let client = AdminClient {
            config: ClientConfig::default(),
            link: Box::new(link),
            events,
            node_id: generate_uuid(),
            id,
            epoch: 1,
            sequences: HashMap::new(),
            presences,
            clients: BTreeMap::new(),
            replies: Vec::new(),
            rejected: 0,
            joined: false,
        };
        (client, ids)
    }

    fn agents_of(environments: &[&String]) -> Vec<(String, Value)> {
        environments.iter().map(|environment| ((*environment).clone(), crate::request::agents())).collect()
    }

    #[test]
    fn ask_all_sends_every_request_before_it_waits_and_gives_the_answers_in_the_order_asked() {
        let (mut client, ids) = answered_together(3, 3);
        let answers = client.ask_all(&agents_of(&ids.iter().collect::<Vec<_>>()), Duration::from_secs(2));
        let answered: Vec<Value> = answers.into_iter().map(|answer| answer.unwrap()["answered"].clone()).collect();
        assert_eq!(answered, ids.iter().map(|id| json!(id)).collect::<Vec<_>>());
        assert_eq!(client.rejected(), 0);
    }

    #[test]
    fn ask_all_gives_an_unknown_environment_its_error_and_the_others_their_answer() {
        let (mut client, ids) = answered_together(2, 2);
        let nowhere = generate_uuid();
        let answers = client.ask_all(&agents_of(&[&ids[0], &nowhere, &ids[1]]), Duration::from_secs(2));
        assert_eq!(answers.len(), 3);
        assert_eq!(answers[0].as_ref().unwrap()["answered"], json!(ids[0]));
        assert_eq!(answers[1].as_ref().unwrap_err().kind, ErrorKind::UnknownEnvironment);
        assert_eq!(answers[2].as_ref().unwrap()["answered"], json!(ids[1]));
    }

    #[test]
    fn ask_all_ends_at_its_deadline_when_an_environment_never_answers() {
        // Three asked, the network waits for four: none answers
        let (mut client, ids) = answered_together(4, 3);
        let started = Instant::now();
        let answers = client.ask_all(&agents_of(&ids.iter().collect::<Vec<_>>()), Duration::from_millis(200));
        assert!(started.elapsed() < Duration::from_secs(2), "one deadline for all, not one each");
        assert!(answers.iter().all(|answer| answer.as_ref().unwrap_err().kind == ErrorKind::Timeout));
    }

    #[test]
    fn the_sequences_of_a_flow_start_at_one_and_follow_each_other() {
        let mut sequences = HashMap::new();
        assert_eq!(next_sequence(&mut sequences, "demo", AddressKind::EnvIn, "e1"), 1);
        assert_eq!(next_sequence(&mut sequences, "demo", AddressKind::EnvIn, "e1"), 2);
        assert_eq!(next_sequence(&mut sequences, "demo", AddressKind::EnvIn, "e2"), 1);
        assert_eq!(next_sequence(&mut sequences, "demo", AddressKind::EnvPresence, "e1"), 1);
    }

    #[test]
    fn the_presence_of_the_client_is_a_valid_envelope_without_agents() {
        let mut sequences = HashMap::new();
        let parts = (generate_uuid(), generate_uuid(), 7);
        let envelope = presence_envelope(&ClientConfig::default(), &parts, &mut sequences, true);
        let decoded = protobuf::decode(&protobuf::encode(&envelope), MAX_ENVELOPE_BYTES).unwrap();
        let Payload::Presence(presence) = decoded.payload else { panic!("no presence") };
        assert!(presence.online && presence.agents.is_empty());
        assert_eq!(presence.kind, PresenceKind::Client);
        assert_eq!(decoded.version_minor, 2);
        assert_eq!(presence.environment_name, "cam");
        assert_eq!(decoded.sequence, 1);
    }

    #[test]
    fn a_message_to_an_agent_goes_by_its_id_into_its_environment_as_text_or_json() {
        let agent = generate_agent_id();
        let parts = (generate_uuid(), 7, 4);
        for (content, encoding, bytes) in [
            (MessageContent::Text("bonjour".into()), ContentEncoding::Text, b"bonjour".to_vec()),
            (MessageContent::Json(serde_json::json!({"n": 1})), ContentEncoding::Json, br#"{"n":1}"#.to_vec()),
        ] {
            let envelope = message_envelope(&parts, "cam", "env-site", &agent, &content).unwrap();
            crate::envelope::validate(&envelope, MAX_ENVELOPE_BYTES).unwrap();
            let decoded = protobuf::decode(&protobuf::encode(&envelope), MAX_ENVELOPE_BYTES).unwrap();
            assert_eq!((decoded.kind, decoded.target_kind, decoded.target_id.as_str()), (EnvelopeKind::Message, TargetKind::Id, agent.as_str()));
            assert_eq!((decoded.stream_kind, decoded.stream_target.as_str(), decoded.sequence), (StreamKind::In, "env-site", 4));
            assert_eq!((decoded.sender_environment.as_str(), decoded.epoch, decoded.sender_name.as_str()), (parts.0.as_str(), 7, "cam"));
            assert_eq!((decoded.content_encoding, decoded.content), (encoding, bytes));
            assert!(!decoded.sender_agent.is_empty() && decoded.sender_agent != agent);
        }
    }

    #[test]
    fn a_message_to_an_unknown_environment_is_not_sent() {
        let folder = crate::machine_bus::short_temp_dir().join(format!("cam-admin-{}-send", std::process::id()));
        let _ = std::fs::remove_dir_all(&folder);
        let config = ClientConfig { namespace: "send".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, ..ClientConfig::default() };
        let mut client = AdminClient::join(config).unwrap();
        let sent = client.send("nowhere", &generate_agent_id(), &MessageContent::Text("bonjour".into()));
        assert_eq!(sent.err().map(|error| error.kind), Some(ErrorKind::UnknownEnvironment));
        client.leave();
        let _ = std::fs::remove_dir_all(&folder);
    }

    #[test]
    fn an_answer_in_json_is_read_and_another_encoding_is_refused() {
        let mut reply = Envelope { content_encoding: ContentEncoding::Json, content: br#"{"cam-admin":1,"op":"agents"}"#.to_vec(), ..Envelope::default() };
        assert_eq!(answer(&reply).unwrap()["op"], "agents");
        reply.content_encoding = ContentEncoding::MessagePack;
        assert_eq!(answer(&reply).unwrap_err().kind, ErrorKind::NotSupported);
    }

    #[test]
    fn discovery_waits_for_the_first_presence_of_a_process_that_already_said_hello() {
        let folder = crate::machine_bus::short_temp_dir().join(format!("cam-admin-{}-late", std::process::id()));
        let _ = std::fs::remove_dir_all(&folder);
        let namespace_folder = folder.join("late");
        // A process that says hello at once but announces its environment 300 ms later, as a new environment does at
        // its first turn boundary
        let (peer, _peer_events) = MachineBus::open(&namespace_folder, "dddddddd-0000-4000-8000-000000000004", MAX_ENVELOPE_BYTES, Vec::new()).unwrap();
        let config = ClientConfig { namespace: "late".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, ..ClientConfig::default() };
        let mut client = AdminClient::join(config).unwrap();
        let presence = Envelope {
            version_minor: VERSION_MINOR,
            kind: EnvelopeKind::Presence,
            sender_environment: "env-late".into(),
            epoch: 5,
            stream_kind: StreamKind::Presence,
            stream_target: "env-late".into(),
            sequence: 1,
            payload: Payload::Presence(Presence {
                node_id: "dddddddd-0000-4000-8000-000000000004".into(),
                environment_id: "env-late".into(),
                environment_name: "late".into(),
                namespace: "late".into(),
                online: true,
                ..Presence::default()
            }),
            ..Envelope::default()
        };
        let announcer = std::thread::spawn(move || {
            std::thread::sleep(Duration::from_millis(300));
            peer.publish(AddressKind::EnvPresence, "env-late", &protobuf::encode(&presence));
            peer
        });
        client.discover(Duration::from_millis(100), Duration::from_secs(3));
        let names: Vec<String> = client.environments().into_iter().map(|environment| environment.name).collect();
        assert_eq!(names, ["late"]);
        client.leave();
        drop(announcer.join().unwrap());
        let _ = std::fs::remove_dir_all(&folder);
    }

    #[test]
    fn a_process_that_announced_only_a_client_is_heard_and_shows_no_environment() {
        let folder = crate::machine_bus::short_temp_dir().join(format!("cam-admin-{}-client", std::process::id()));
        let _ = std::fs::remove_dir_all(&folder);
        let namespace_folder = folder.join("lone");
        // A process with a client only, a console of the namespace for instance: it sends its presence after the hello
        let presence = Envelope {
            version_minor: VERSION_MINOR,
            kind: EnvelopeKind::Presence,
            sender_environment: "client-lone".into(),
            epoch: 6,
            stream_kind: StreamKind::Presence,
            stream_target: "client-lone".into(),
            sequence: 1,
            payload: Payload::Presence(Presence {
                node_id: "dddddddd-0000-4000-8000-000000000005".into(),
                environment_id: "client-lone".into(),
                environment_name: "console".into(),
                namespace: "lone".into(),
                online: true,
                kind: PresenceKind::Client,
                ..Presence::default()
            }),
            ..Envelope::default()
        };
        let snapshot = vec![(AddressKind::EnvPresence as u8, "client-lone".to_string(), protobuf::encode(&presence))];
        let (peer, _peer_events) = MachineBus::open(&namespace_folder, "dddddddd-0000-4000-8000-000000000005", MAX_ENVELOPE_BYTES, snapshot).unwrap();
        let config = ClientConfig { namespace: "lone".into(), network: Network::Machine { local_dir: Some(folder.clone()) }, ..ClientConfig::default() };
        let mut client = AdminClient::join(config).unwrap();
        let started = Instant::now();
        client.discover(Duration::from_millis(100), Duration::from_secs(5));
        // Heard: the discovery did not wait for an environment of that process until its deadline
        assert!(started.elapsed() < Duration::from_secs(3), "{:?}", started.elapsed());
        assert!(client.environments().is_empty());
        assert_eq!(client.find("console").err().map(|error| error.kind), Some(ErrorKind::UnknownEnvironment));
        assert_eq!(client.ask("client-lone", &crate::request::agents(), Duration::from_secs(1)).err().map(|error| error.kind), Some(ErrorKind::UnknownEnvironment));
        client.leave();
        drop(peer);
        let _ = std::fs::remove_dir_all(&folder);
    }

    #[test]
    fn a_namespace_with_forbidden_characters_is_refused_before_anything_opens() {
        let config = ClientConfig { namespace: "Site Lyon".into(), ..ClientConfig::default() };
        assert_eq!(AdminClient::join(config).err().map(|error| error.kind), Some(ErrorKind::InvalidConfiguration));
    }
}
