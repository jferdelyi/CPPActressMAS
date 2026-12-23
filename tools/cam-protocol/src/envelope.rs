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

//! The envelope: what travels between environments (include/CPPActressMAS/transport/Envelope.h, codec/envelope.proto).

use crate::error::{Error, Result};

/// The major version of the envelope; another one is refused.
pub const VERSION_MAJOR: u8 = 1;

/// The minor version written by this library: 1.1 carries the name of the sender agent, 1.2 the kind of a presence,
/// 1.3 the proof that a migrated agent started and the hold announced by an acceptance, 1.4 the messages of network
/// scope that a migrated agent got at its origin.
pub const VERSION_MINOR: u8 = 4;

/// The longest string of an envelope, in bytes.
pub const MAX_STRING_BYTES: usize = 65535;

/// The most items of a list of an envelope (queued envelopes, agents of a presence).
pub const MAX_LIST_ITEMS: usize = 65535;

/// The default largest envelope accepted (TransportConfig::m_max_envelope_bytes).
pub const MAX_ENVELOPE_BYTES: usize = 1 << 20;

/// An enum of the wire: its values are those of envelope.proto, the first one is the default.
macro_rules! wire_enum {
    ($(#[$meta:meta])* $name:ident { $first:ident = $first_value:literal $(, $variant:ident = $value:literal)* $(,)? }) => {
        $(#[$meta])*
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
        pub enum $name {
            #[default]
            $first = $first_value,
            $($variant = $value,)*
        }

        impl $name {
            /// The value of a wire number, or nothing for an unknown one.
            pub fn from_wire(value: u64) -> Option<Self> {
                match value {
                    $first_value => Some(Self::$first),
                    $($value => Some(Self::$variant),)*
                    _ => None,
                }
            }

            /// The wire number.
            pub fn to_wire(self) -> u64 {
                self as u64
            }
        }
    };
}

wire_enum!(
    /// The kind of an envelope.
    EnvelopeKind {
        Message = 0, AgentOffer = 1, AgentAccept = 2, AgentReject = 3, AgentCommit = 4, AgentAbort = 5, Presence = 6,
        Directory = 7, Query = 8, Reply = 9, AgentCommitted = 10
    }
);

wire_enum!(
    /// The flow an envelope belongs to, for its sequence.
    StreamKind { In = 0, Agent = 1, Query = 2, Presence = 3, All = 4 }
);

wire_enum!(
    /// How a message names its receiver.
    TargetKind { Id = 0, Name = 1, Fragment = 2, Broadcast = 3, Environment = 4 }
);

wire_enum!(
    /// Whether a message stays in its environment or may cross the network.
    Scope { Local = 0, Network = 1 }
);

wire_enum!(
    /// The encoding of the content bytes (cam::ContentEncoding).
    ContentEncoding { Raw = 0, BjData = 1, Bson = 2, Cbor = 3, MessagePack = 4, Ubjson = 5, Text = 6, Json = 7 }
);

wire_enum!(
    /// What a directory event says of an agent.
    DirectoryEventKind { AgentAdded = 0, AgentRemoved = 1, AgentMoved = 2 }
);

wire_enum!(
    /// What announces a presence (since 1.2): an environment, or a client, a member of the space that hosts no agent and
    /// that the lists of environments leave out. A presence without a kind is that of an environment.
    PresenceKind { Environment = 0, Client = 1 }
);

/// An agent named in a presence.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct AgentEntry {
    /// Its id.
    pub id: String,
    /// Its name.
    pub name: String,
}

/// The payload of an agent offer: the agent on the move, its state and the messages it had not consumed.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct AgentTransfer {
    /// The id of the transfer.
    pub transfer_id: String,
    /// The wire name of the agent type.
    pub type_name: String,
    /// The id of the agent.
    pub agent_id: String,
    /// The name of the agent.
    pub agent_name: String,
    /// The encoding of the state.
    pub state_encoding: ContentEncoding,
    /// The saved state.
    pub state: Vec<u8>,
    /// The messages not consumed yet.
    pub queue: Vec<Envelope>,
    /// True when the agent publishes observables.
    pub uses_observables: bool,
    /// Its observables.
    pub observables: Vec<u8>,
}

/// The payload of an accept, a reject, a commit or an abort of a transfer, and of the proof of arrival (since 1.3).
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct AgentControl {
    /// The id of the transfer.
    pub transfer_id: String,
    /// The id of the agent.
    pub agent_id: String,
    /// True when accepted.
    pub accepted: bool,
    /// Why, when refused.
    pub reason: String,
    /// In an acceptance, since 1.3: how long the destination keeps the agent waiting for its confirmation, in
    /// milliseconds, and its promise to answer that confirmation with a proof of arrival; 0 when not announced.
    pub hold_ms: u32,
    /// In a confirmation, since 1.4: how far the origin had delivered the messages of network scope of each sender
    /// when the agent left it; empty when not announced.
    pub delivered: Vec<StreamPosition>,
}

/// How far an environment had delivered the messages of network scope of a sender: its stream to all, up to a
/// sequence (since 1.4).
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct StreamPosition {
    /// The environment that sent them.
    pub environment_id: String,
    /// The epoch of its stream.
    pub epoch: u32,
    /// The last sequence delivered.
    pub sequence: u64,
}

/// The payload of a presence: a member of the space (an environment, or a client since 1.2) announces itself and its
/// agents.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Presence {
    /// The node (process) of the environment.
    pub node_id: String,
    /// The id of the environment.
    pub environment_id: String,
    /// The name of the environment.
    pub environment_name: String,
    /// The namespace.
    pub namespace: String,
    /// False when the environment leaves.
    pub online: bool,
    /// Its current turn, when it has one.
    pub turn: Option<u64>,
    /// When the presence was written, in milliseconds since the epoch.
    pub timestamp_ms: u64,
    /// Its agents (for a client, its adapters).
    pub agents: Vec<AgentEntry>,
    /// An environment or a client (since 1.2).
    pub kind: PresenceKind,
}

/// The payload of a directory event.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct DirectoryEvent {
    /// What happened.
    pub event: DirectoryEventKind,
    /// The id of the agent.
    pub agent_id: String,
    /// The name of the agent.
    pub agent_name: String,
    /// Where the agent is now.
    pub environment_id: String,
    /// Where it was, for a move.
    pub previous_environment_id: String,
}

/// The typed payload of an envelope (a message carries none).
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub enum Payload {
    /// No payload.
    #[default]
    None,
    /// An agent offer.
    Transfer(AgentTransfer),
    /// A control of a transfer.
    Control(AgentControl),
    /// A presence.
    Presence(Presence),
    /// A directory event.
    Directory(DirectoryEvent),
}

/// What travels between environments.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Envelope {
    /// The major version (1).
    pub version_major: u8,
    /// The minor version.
    pub version_minor: u8,
    /// The kind.
    pub kind: EnvelopeKind,
    /// The environment that sent it.
    pub sender_environment: String,
    /// The environment it came from first, when forwarded.
    pub origin_environment: String,
    /// The epoch of the sender: the sequences of a restarted environment do not mix with the old ones.
    pub epoch: u32,
    /// The flow it belongs to.
    pub stream_kind: StreamKind,
    /// The target of the flow (an environment id), empty on the all stream.
    pub stream_target: String,
    /// Its sequence in the flow, from 1.
    pub sequence: u64,
    /// The conversation it belongs to.
    pub conversation_id: String,
    /// The agent that sent it.
    pub sender_agent: String,
    /// The name of the agent that sent it (since 1.1), empty when unknown.
    pub sender_name: String,
    /// How the receiver is named.
    pub target_kind: TargetKind,
    /// The id of the receiver (an agent, or an environment for TargetKind::Environment).
    pub target_id: String,
    /// The name or fragment of the receiver.
    pub target_name: String,
    /// True when only the first agent of a name receives it.
    pub first_only: bool,
    /// Local or network.
    pub scope: Scope,
    /// The encoding of the content.
    pub content_encoding: ContentEncoding,
    /// The content.
    pub content: Vec<u8>,
    /// The priority.
    pub priority: u32,
    /// The typed payload.
    pub payload: Payload,
}

impl Default for Envelope {
    /// An envelope of version 1.0 with every other field at its default, as the C++ Envelope.
    fn default() -> Self {
        Self {
            version_major: VERSION_MAJOR,
            version_minor: 0,
            kind: EnvelopeKind::Message,
            sender_environment: String::new(),
            origin_environment: String::new(),
            epoch: 0,
            stream_kind: StreamKind::In,
            stream_target: String::new(),
            sequence: 0,
            conversation_id: String::new(),
            sender_agent: String::new(),
            sender_name: String::new(),
            target_kind: TargetKind::Id,
            target_id: String::new(),
            target_name: String::new(),
            first_only: false,
            scope: Scope::Local,
            content_encoding: ContentEncoding::Raw,
            content: Vec::new(),
            priority: 0,
            payload: Payload::None,
        }
    }
}

/// True for an identifier of the wire: 1 to 128 printable ASCII characters, none of the key separators or wildcards.
pub fn is_valid_identifier(identifier: &str) -> bool {
    !identifier.is_empty() && identifier.len() <= 128 && identifier.bytes().all(|byte| byte > 0x20 && byte < 0x7f && !b"/+#*".contains(&byte))
}

/// True for a namespace: 1 to 32 characters among lowercase letters, digits and '-'.
pub fn is_valid_namespace(namespace: &str) -> bool {
    !namespace.is_empty() && namespace.len() <= 32 && namespace.bytes().all(|byte| byte.is_ascii_lowercase() || byte.is_ascii_digit() || byte == b'-')
}

/// Check an envelope as every codec does after decoding it (validate_envelope of the C++); `max_content_bytes` bounds
/// its content and the state of an agent it carries.
pub fn validate(envelope: &Envelope, max_content_bytes: usize) -> Result<()> {
    if envelope.version_major != VERSION_MAJOR {
        return Err(Error::new(crate::error::ErrorKind::UnsupportedVersion, "unsupported envelope version"));
    }
    if !is_valid_identifier(&envelope.sender_environment) {
        return Err(Error::invalid("invalid sender environment"));
    }
    if !envelope.origin_environment.is_empty() && !is_valid_identifier(&envelope.origin_environment) {
        return Err(Error::invalid("invalid origin environment"));
    }
    if envelope.stream_kind == StreamKind::All {
        if !envelope.stream_target.is_empty() {
            return Err(Error::invalid("stream target must be empty on the all stream"));
        }
    } else if !is_valid_identifier(&envelope.stream_target) {
        return Err(Error::invalid("invalid stream target"));
    }
    if envelope.content.len() > max_content_bytes {
        return Err(Error::too_large("content larger than the configured maximum"));
    }
    match envelope.kind {
        EnvelopeKind::Message => validate_message(envelope),
        EnvelopeKind::AgentOffer => validate_offer(envelope, max_content_bytes),
        EnvelopeKind::AgentAccept | EnvelopeKind::AgentReject | EnvelopeKind::AgentCommit | EnvelopeKind::AgentAbort | EnvelopeKind::AgentCommitted => validate_control(envelope),
        EnvelopeKind::Presence => validate_presence(envelope),
        EnvelopeKind::Directory => validate_directory(envelope),
        EnvelopeKind::Query | EnvelopeKind::Reply => Ok(()),
    }
}

/// A message: who sends it, to whom, and nothing typed.
fn validate_message(envelope: &Envelope) -> Result<()> {
    if !is_valid_identifier(&envelope.sender_agent) {
        return Err(Error::invalid("invalid sender agent"));
    }
    match envelope.target_kind {
        TargetKind::Id if !is_valid_identifier(&envelope.target_id) => return Err(Error::invalid("invalid target id")),
        TargetKind::Name | TargetKind::Fragment if envelope.target_name.is_empty() || envelope.target_name.len() > MAX_STRING_BYTES => {
            return Err(Error::invalid("invalid target name"));
        }
        TargetKind::Environment if !is_valid_identifier(&envelope.target_id) => return Err(Error::invalid("invalid target environment")),
        _ => {}
    }
    if envelope.payload != Payload::None {
        return Err(Error::invalid("a message carries no typed payload"));
    }
    Ok(())
}

/// The agent that an offer carries.
fn validate_offer(envelope: &Envelope, max_content_bytes: usize) -> Result<()> {
    let Payload::Transfer(transfer) = &envelope.payload else {
        return Err(Error::invalid("agent offer without transfer payload"));
    };
    if !is_valid_identifier(&transfer.transfer_id) || !is_valid_identifier(&transfer.agent_id) || transfer.type_name.is_empty() || transfer.type_name.len() > MAX_STRING_BYTES {
        return Err(Error::invalid("invalid agent transfer"));
    }
    if transfer.state.len() > max_content_bytes || transfer.observables.len() > max_content_bytes {
        return Err(Error::too_large("agent state larger than the configured maximum"));
    }
    Ok(())
}

/// A step of the migration of an agent.
fn validate_control(envelope: &Envelope) -> Result<()> {
    let Payload::Control(control) = &envelope.payload else {
        return Err(Error::invalid("agent control without control payload"));
    };
    if !is_valid_identifier(&control.transfer_id) || !is_valid_identifier(&control.agent_id) {
        return Err(Error::invalid("invalid agent control"));
    }
    if control.delivered.iter().any(|position| !is_valid_identifier(&position.environment_id)) {
        return Err(Error::invalid("invalid delivered position in agent control"));
    }
    Ok(())
}

/// An environment and its agents.
fn validate_presence(envelope: &Envelope) -> Result<()> {
    let Payload::Presence(presence) = &envelope.payload else {
        return Err(Error::invalid("presence without presence payload"));
    };
    if !is_valid_identifier(&presence.node_id) || !is_valid_identifier(&presence.environment_id) || !is_valid_namespace(&presence.namespace) {
        return Err(Error::invalid("invalid presence"));
    }
    if presence.agents.iter().any(|agent| !is_valid_identifier(&agent.id)) {
        return Err(Error::invalid("invalid agent id in presence"));
    }
    Ok(())
}

/// An agent that came, left or moved.
fn validate_directory(envelope: &Envelope) -> Result<()> {
    let Payload::Directory(event) = &envelope.payload else {
        return Err(Error::invalid("directory event without payload"));
    };
    if !is_valid_identifier(&event.agent_id) || !is_valid_identifier(&event.environment_id) {
        return Err(Error::invalid("invalid directory event"));
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_identifier_refuses_the_key_separators_and_wildcards() {
        assert!(is_valid_identifier("MmNKy9XnjAp6KcS"));
        for invalid in ["", "a/b", "a+b", "a#b", "a*b", "a b", "été"] {
            assert!(!is_valid_identifier(invalid), "{invalid}");
        }
        assert!(is_valid_identifier(&"a".repeat(128)));
        assert!(!is_valid_identifier(&"a".repeat(129)));
    }

    #[test]
    fn a_namespace_is_lowercase_letters_digits_and_dashes() {
        assert!(is_valid_namespace("site-lyon-2"));
        for invalid in ["", "Site", "site_lyon", &"a".repeat(33)] {
            assert!(!is_valid_namespace(invalid), "{invalid}");
        }
    }

    #[test]
    fn a_message_to_an_environment_needs_its_id() {
        let mut envelope = Envelope { sender_environment: "env-a".into(), stream_target: "env-b".into(), sender_agent: "reply-1".into(), target_kind: TargetKind::Environment, ..Envelope::default() };
        assert_eq!(validate(&envelope, MAX_ENVELOPE_BYTES).unwrap_err().message, "invalid target environment");
        envelope.target_id = "env-b".into();
        assert!(validate(&envelope, MAX_ENVELOPE_BYTES).is_ok());
    }

    /// Why an envelope of this kind and this payload is refused, on a stream of its environment.
    fn refusal(kind: EnvelopeKind, payload: Payload) -> String {
        let envelope = Envelope { kind, payload, sender_environment: "env-a".into(), stream_target: "env-b".into(), sender_agent: "a".into(), target_id: "b".into(), ..Envelope::default() };
        validate(&envelope, 3).err().map(|error| error.message).unwrap_or_default()
    }

    #[test]
    fn the_stream_and_the_size_of_an_envelope_are_checked() {
        let good = Envelope { kind: EnvelopeKind::Query, sender_environment: "env-a".into(), stream_target: "env-b".into(), ..Envelope::default() };
        assert!(validate(&good, 3).is_ok());
        assert_eq!(validate(&Envelope { origin_environment: "a/b".into(), ..good.clone() }, 3).unwrap_err().message, "invalid origin environment");
        assert_eq!(validate(&Envelope { stream_kind: StreamKind::All, ..good.clone() }, 3).unwrap_err().message, "stream target must be empty on the all stream");
        assert_eq!(validate(&Envelope { content: vec![0; 4], ..good }, 3).unwrap_err().message, "content larger than the configured maximum");
    }

    #[test]
    fn each_payload_is_refused_with_its_reason() {
        let transfer = AgentTransfer { transfer_id: "t".into(), agent_id: "a".into(), type_name: "Sensor".into(), ..AgentTransfer::default() };
        let presence = Presence { node_id: "n".into(), environment_id: "env-a".into(), namespace: "site".into(), ..Presence::default() };
        let control = AgentControl { transfer_id: "t".into(), agent_id: "a".into(), ..AgentControl::default() };
        let event = DirectoryEvent { agent_id: "a".into(), environment_id: "env-a".into(), ..DirectoryEvent::default() };
        assert_eq!(refusal(EnvelopeKind::Message, Payload::Control(control.clone())), "a message carries no typed payload");
        assert_eq!(refusal(EnvelopeKind::AgentOffer, Payload::Transfer(transfer.clone())), "");
        assert_eq!(refusal(EnvelopeKind::AgentOffer, Payload::Transfer(AgentTransfer { type_name: String::new(), ..transfer.clone() })), "invalid agent transfer");
        assert_eq!(refusal(EnvelopeKind::AgentOffer, Payload::Transfer(AgentTransfer { state: vec![0; 4], ..transfer })), "agent state larger than the configured maximum");
        assert_eq!(refusal(EnvelopeKind::AgentCommit, Payload::Control(control.clone())), "");
        assert_eq!(refusal(EnvelopeKind::AgentCommit, Payload::Control(AgentControl { agent_id: "a/b".into(), ..control })), "invalid agent control");
        assert_eq!(refusal(EnvelopeKind::Presence, Payload::Presence(presence.clone())), "");
        assert_eq!(refusal(EnvelopeKind::Presence, Payload::Presence(Presence { namespace: "Site 1".into(), ..presence.clone() })), "invalid presence");
        let stranger = AgentEntry { id: "a/b".into(), ..AgentEntry::default() };
        assert_eq!(refusal(EnvelopeKind::Presence, Payload::Presence(Presence { agents: vec![stranger], ..presence })), "invalid agent id in presence");
        assert_eq!(refusal(EnvelopeKind::Directory, Payload::Directory(event.clone())), "");
        assert_eq!(refusal(EnvelopeKind::Directory, Payload::Directory(DirectoryEvent { agent_id: "a/b".into(), ..event })), "invalid directory event");
        assert_eq!(refusal(EnvelopeKind::AgentOffer, Payload::None), "agent offer without transfer payload");
        assert_eq!(refusal(EnvelopeKind::AgentCommit, Payload::None), "agent control without control payload");
        assert_eq!(refusal(EnvelopeKind::Presence, Payload::None), "presence without presence payload");
        assert_eq!(refusal(EnvelopeKind::Directory, Payload::None), "directory event without payload");
    }
}
