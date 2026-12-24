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

//! The protobuf envelope codec (codec id 2, the default): the 4-byte header, then one Envelope message in the proto3
//! wire format, written and read by hand as in src/CPPActressMAS/transport/codec/ProtobufCodec.cpp.

use crate::envelope::{
    AgentControl, AgentEntry, AgentTransfer, ContentEncoding, DirectoryEvent, DirectoryEventKind, Envelope, EnvelopeKind, MAX_LIST_ITEMS, MAX_STRING_BYTES, Payload, Presence, PresenceKind, Scope, StreamKind, StreamPosition, TargetKind, validate,
};
use crate::error::{Error, ErrorKind, Result};

/// The first byte of every envelope, whatever its codec.
pub const MAGIC: u8 = 0xCA;

/// The size of the header of every envelope: magic, codec id, codec major version, reserved.
pub const HEADER_SIZE: usize = 4;

/// The id of this codec in the header.
pub const CODEC_ID: u8 = 2;

/// The major version of this codec.
pub const CODEC_VERSION: u8 = 1;

/// The name of a codec from its id in the header (compact 1, protobuf 2, json 3).
pub fn codec_name(id: u8) -> Option<&'static str> {
    match id {
        1 => Some("compact"),
        2 => Some("protobuf"),
        3 => Some("json"),
        _ => None,
    }
}

const WIRE_VARINT: u64 = 0;
const WIRE_FIXED64: u64 = 1;
const WIRE_LEN: u64 = 2;
const WIRE_FIXED32: u64 = 5;

/// The field numbers of envelope.proto.
mod field {
    pub const VERSION_MAJOR: u64 = 1;
    pub const VERSION_MINOR: u64 = 2;
    pub const KIND: u64 = 3;
    pub const SENDER_ENVIRONMENT: u64 = 4;
    pub const ORIGIN_ENVIRONMENT: u64 = 5;
    pub const EPOCH: u64 = 6;
    pub const STREAM_KIND: u64 = 7;
    pub const STREAM_TARGET: u64 = 8;
    pub const SEQUENCE: u64 = 9;
    pub const CONVERSATION_ID: u64 = 10;
    pub const SENDER_AGENT: u64 = 11;
    pub const TARGET_KIND: u64 = 12;
    pub const TARGET_ID: u64 = 13;
    pub const TARGET_NAME: u64 = 14;
    pub const FIRST_ONLY: u64 = 15;
    pub const SCOPE: u64 = 16;
    pub const CONTENT_ENCODING: u64 = 17;
    pub const CONTENT: u64 = 18;
    pub const PRIORITY: u64 = 19;
    pub const TRANSFER: u64 = 20;
    pub const CONTROL: u64 = 21;
    pub const PRESENCE: u64 = 22;
    pub const DIRECTORY: u64 = 23;
    pub const SENDER_NAME: u64 = 24;

    pub const TRANSFER_ID: u64 = 1;
    pub const TYPE_NAME: u64 = 2;
    pub const AGENT_ID: u64 = 3;
    pub const AGENT_NAME: u64 = 4;
    pub const STATE_ENCODING: u64 = 5;
    pub const STATE: u64 = 6;
    pub const QUEUE: u64 = 7;
    pub const USES_OBSERVABLES: u64 = 8;
    pub const OBSERVABLES: u64 = 9;

    pub const CONTROL_TRANSFER_ID: u64 = 1;
    pub const CONTROL_AGENT_ID: u64 = 2;
    pub const ACCEPTED: u64 = 3;
    pub const REASON: u64 = 4;
    pub const HOLD_MS: u64 = 5;
    pub const DELIVERED: u64 = 6;

    pub const POSITION_ENVIRONMENT_ID: u64 = 1;
    pub const POSITION_EPOCH: u64 = 2;
    pub const POSITION_SEQUENCE: u64 = 3;

    pub const NODE_ID: u64 = 1;
    pub const ENVIRONMENT_ID: u64 = 2;
    pub const ENVIRONMENT_NAME: u64 = 3;
    pub const NAMESPACE: u64 = 4;
    pub const ONLINE: u64 = 5;
    pub const HAS_TURN: u64 = 6;
    pub const TURN: u64 = 7;
    pub const TIMESTAMP_MS: u64 = 8;
    pub const AGENTS: u64 = 9;
    pub const PRESENCE_KIND: u64 = 10;

    pub const ENTRY_ID: u64 = 1;
    pub const ENTRY_NAME: u64 = 2;

    pub const EVENT: u64 = 1;
    pub const EVENT_AGENT_ID: u64 = 2;
    pub const EVENT_AGENT_NAME: u64 = 3;
    pub const EVENT_ENVIRONMENT_ID: u64 = 4;
    pub const PREVIOUS_ENVIRONMENT_ID: u64 = 5;
}

/// Encode an envelope: the header, then the message.
pub fn encode(envelope: &Envelope) -> Vec<u8> {
    let mut out = Vec::with_capacity(128 + envelope.content.len());
    out.extend_from_slice(&[MAGIC, CODEC_ID, CODEC_VERSION, 0]);
    write_envelope(&mut Writer(&mut out), envelope);
    out
}

/// Decode an envelope written by this codec, then validate it.
/// `max_bytes` bounds the whole envelope and each byte array in it.
pub fn decode(bytes: &[u8], max_bytes: usize) -> Result<Envelope> {
    if bytes.len() > max_bytes {
        return Err(Error::too_large("envelope larger than the configured maximum"));
    }
    if bytes.len() < HEADER_SIZE {
        return Err(Error::invalid("envelope shorter than its header"));
    }
    if bytes[0] != MAGIC {
        return Err(Error::invalid("bad envelope magic"));
    }
    if bytes[1] != CODEC_ID {
        let name = codec_name(bytes[1]).map_or_else(|| format!("unknown codec {}", bytes[1]), |name| format!("codec {name}"));
        return Err(Error::new(ErrorKind::UnsupportedCodec, format!("{name} (id {}) is not read by this library", bytes[1])));
    }
    if bytes[2] != CODEC_VERSION {
        return Err(Error::new(ErrorKind::UnsupportedVersion, "unsupported protobuf codec version"));
    }
    read_envelope(&bytes[HEADER_SIZE..], max_bytes, 0)
}

/// The proto3 writer: defaults are omitted, as every proto3 encoder does.
struct Writer<'a>(&'a mut Vec<u8>);

impl Writer<'_> {
    fn varint(&mut self, mut value: u64) {
        while value >= 0x80 {
            self.0.push((value as u8) | 0x80);
            value >>= 7;
        }
        self.0.push(value as u8);
    }

    fn tag(&mut self, field: u64, wire_type: u64) {
        self.varint((field << 3) | wire_type);
    }

    fn uint(&mut self, field: u64, value: u64) {
        if value != 0 {
            self.tag(field, WIRE_VARINT);
            self.varint(value);
        }
    }

    fn boolean(&mut self, field: u64, value: bool) {
        self.uint(field, u64::from(value));
    }

    fn bytes(&mut self, field: u64, bytes: &[u8]) {
        if !bytes.is_empty() {
            self.message(field, bytes);
        }
    }

    fn text(&mut self, field: u64, text: &str) {
        self.bytes(field, text.as_bytes());
    }

    /// A nested message is always written, even empty: its presence carries meaning (oneof, repeated).
    fn message(&mut self, field: u64, bytes: &[u8]) {
        self.tag(field, WIRE_LEN);
        self.varint(bytes.len() as u64);
        self.0.extend_from_slice(bytes);
    }
}

/// Write a nested message into its own buffer.
fn nested(write: impl FnOnce(&mut Writer<'_>)) -> Vec<u8> {
    let mut out = Vec::new();
    write(&mut Writer(&mut out));
    out
}

fn write_envelope(writer: &mut Writer<'_>, envelope: &Envelope) {
    writer.uint(field::VERSION_MAJOR, u64::from(envelope.version_major));
    writer.uint(field::VERSION_MINOR, u64::from(envelope.version_minor));
    writer.uint(field::KIND, envelope.kind.to_wire());
    writer.text(field::SENDER_ENVIRONMENT, &envelope.sender_environment);
    writer.text(field::ORIGIN_ENVIRONMENT, &envelope.origin_environment);
    writer.uint(field::EPOCH, u64::from(envelope.epoch));
    writer.uint(field::STREAM_KIND, envelope.stream_kind.to_wire());
    writer.text(field::STREAM_TARGET, &envelope.stream_target);
    writer.uint(field::SEQUENCE, envelope.sequence);
    writer.text(field::CONVERSATION_ID, &envelope.conversation_id);
    writer.text(field::SENDER_AGENT, &envelope.sender_agent);
    writer.uint(field::TARGET_KIND, envelope.target_kind.to_wire());
    writer.text(field::TARGET_ID, &envelope.target_id);
    writer.text(field::TARGET_NAME, &envelope.target_name);
    writer.boolean(field::FIRST_ONLY, envelope.first_only);
    writer.uint(field::SCOPE, envelope.scope.to_wire());
    writer.uint(field::CONTENT_ENCODING, envelope.content_encoding.to_wire());
    writer.bytes(field::CONTENT, &envelope.content);
    writer.uint(field::PRIORITY, u64::from(envelope.priority));
    match &envelope.payload {
        Payload::None => {}
        Payload::Transfer(transfer) => writer.message(field::TRANSFER, &nested(|nested| write_transfer(nested, transfer))),
        Payload::Control(control) => writer.message(field::CONTROL, &nested(|nested| write_control(nested, control))),
        Payload::Presence(presence) => writer.message(field::PRESENCE, &nested(|nested| write_presence(nested, presence))),
        Payload::Directory(event) => writer.message(field::DIRECTORY, &nested(|nested| write_directory(nested, event))),
    }
    // Since 1.1, absent when empty: after the payload, as the C++ writes it.
    writer.text(field::SENDER_NAME, &envelope.sender_name);
}

fn write_transfer(writer: &mut Writer<'_>, transfer: &AgentTransfer) {
    writer.text(field::TRANSFER_ID, &transfer.transfer_id);
    writer.text(field::TYPE_NAME, &transfer.type_name);
    writer.text(field::AGENT_ID, &transfer.agent_id);
    writer.text(field::AGENT_NAME, &transfer.agent_name);
    writer.uint(field::STATE_ENCODING, transfer.state_encoding.to_wire());
    writer.bytes(field::STATE, &transfer.state);
    for queued in &transfer.queue {
        writer.message(field::QUEUE, &nested(|nested| write_envelope(nested, queued)));
    }
    writer.boolean(field::USES_OBSERVABLES, transfer.uses_observables);
    writer.bytes(field::OBSERVABLES, &transfer.observables);
}

fn write_control(writer: &mut Writer<'_>, control: &AgentControl) {
    writer.text(field::CONTROL_TRANSFER_ID, &control.transfer_id);
    writer.text(field::CONTROL_AGENT_ID, &control.agent_id);
    writer.boolean(field::ACCEPTED, control.accepted);
    writer.text(field::REASON, &control.reason);
    // Since 1.3, absent when not announced
    writer.uint(field::HOLD_MS, u64::from(control.hold_ms));
    // Since 1.4, absent when not announced
    for position in &control.delivered {
        let entry = nested(|nested| {
            nested.text(field::POSITION_ENVIRONMENT_ID, &position.environment_id);
            nested.uint(field::POSITION_EPOCH, u64::from(position.epoch));
            nested.uint(field::POSITION_SEQUENCE, position.sequence);
        });
        writer.message(field::DELIVERED, &entry);
    }
}

fn write_presence(writer: &mut Writer<'_>, presence: &Presence) {
    writer.text(field::NODE_ID, &presence.node_id);
    writer.text(field::ENVIRONMENT_ID, &presence.environment_id);
    writer.text(field::ENVIRONMENT_NAME, &presence.environment_name);
    writer.text(field::NAMESPACE, &presence.namespace);
    writer.boolean(field::ONLINE, presence.online);
    writer.boolean(field::HAS_TURN, presence.turn.is_some());
    writer.uint(field::TURN, presence.turn.unwrap_or(0));
    writer.uint(field::TIMESTAMP_MS, presence.timestamp_ms);
    for agent in &presence.agents {
        let entry = nested(|nested| {
            nested.text(field::ENTRY_ID, &agent.id);
            nested.text(field::ENTRY_NAME, &agent.name);
        });
        writer.message(field::AGENTS, &entry);
    }
    // Since 1.2, absent for an environment
    writer.uint(field::PRESENCE_KIND, presence.kind.to_wire());
}

fn write_directory(writer: &mut Writer<'_>, event: &DirectoryEvent) {
    writer.uint(field::EVENT, event.event.to_wire());
    writer.text(field::EVENT_AGENT_ID, &event.agent_id);
    writer.text(field::EVENT_AGENT_NAME, &event.agent_name);
    writer.text(field::EVENT_ENVIRONMENT_ID, &event.environment_id);
    writer.text(field::PREVIOUS_ENVIRONMENT_ID, &event.previous_environment_id);
}

/// The proto3 reader over one message, bounds-checked.
struct Reader<'a> {
    input: &'a [u8],
    position: usize,
}

impl<'a> Reader<'a> {
    fn new(input: &'a [u8]) -> Self {
        Self { input, position: 0 }
    }

    fn varint(&mut self) -> Result<u64> {
        let mut value = 0_u64;
        for shift in (0..64).step_by(7) {
            let Some(&byte) = self.input.get(self.position) else {
                return Err(Error::invalid("truncated varint"));
            };
            self.position += 1;
            value |= u64::from(byte & 0x7f) << shift;
            if byte & 0x80 == 0 {
                return Ok(value);
            }
        }
        Err(Error::invalid("varint too long"))
    }

    /// The next tag, field number and wire type; nothing at the end of the message.
    fn next(&mut self) -> Result<Option<(u64, u64)>> {
        if self.position >= self.input.len() {
            return Ok(None);
        }
        let tag = self.varint()?;
        if tag >> 3 == 0 {
            return Err(Error::invalid("field number 0"));
        }
        Ok(Some((tag >> 3, tag & 7)))
    }

    fn advance(&mut self, count: usize) -> Result<&'a [u8]> {
        if count > self.input.len() - self.position {
            return Err(Error::invalid("truncated field"));
        }
        let bytes = &self.input[self.position..self.position + count];
        self.position += count;
        Ok(bytes)
    }

    fn length_delimited(&mut self) -> Result<&'a [u8]> {
        let size = self.varint()?;
        // A size this machine cannot count is past the end of the input
        let Ok(size) = usize::try_from(size) else {
            return Err(Error::invalid("truncated field"));
        };
        self.advance(size)
    }

    fn text(&mut self, wire_type: u64) -> Result<String> {
        if wire_type != WIRE_LEN {
            return Err(Error::invalid("string field with a wrong wire type"));
        }
        let bytes = self.length_delimited()?;
        if bytes.len() > MAX_STRING_BYTES {
            return Err(Error::too_large("string too large"));
        }
        // The C++ keeps the bytes as they are; a string of the wire is ASCII or UTF-8.
        Ok(String::from_utf8_lossy(bytes).into_owned())
    }

    fn bytes(&mut self, wire_type: u64, max: usize) -> Result<Vec<u8>> {
        if wire_type != WIRE_LEN {
            return Err(Error::invalid("bytes field with a wrong wire type"));
        }
        let bytes = self.length_delimited()?;
        if bytes.len() > max {
            return Err(Error::too_large("byte array too large"));
        }
        Ok(bytes.to_vec())
    }

    fn message(&mut self, wire_type: u64) -> Result<&'a [u8]> {
        if wire_type != WIRE_LEN {
            return Err(Error::invalid("message field with a wrong wire type"));
        }
        self.length_delimited()
    }

    fn uint(&mut self, wire_type: u64) -> Result<u64> {
        if wire_type != WIRE_VARINT {
            return Err(Error::invalid("integer field with a wrong wire type"));
        }
        self.varint()
    }

    /// An unknown field, skipped according to its wire type (groups are refused).
    fn skip(&mut self, wire_type: u64) -> Result<()> {
        match wire_type {
            WIRE_VARINT => self.varint().map(|_| ()),
            WIRE_FIXED64 => self.advance(8).map(|_| ()),
            WIRE_LEN => self.length_delimited().map(|_| ()),
            WIRE_FIXED32 => self.advance(4).map(|_| ()),
            _ => Err(Error::invalid("unsupported wire type")),
        }
    }
}

/// An enum number out of the byte range is kept out of range (255), as the C++ does, so that it is refused.
fn enum_byte(value: u64) -> u8 {
    u8::try_from(value).unwrap_or(u8::MAX)
}

/// An enum of the wire, or the refusal the C++ validation gives for an unknown value.
fn wire<T>(value: u64, convert: fn(u64) -> Option<T>, what: &str) -> Result<T> {
    convert(u64::from(enum_byte(value))).ok_or_else(|| Error::invalid(format!("unknown {what}")))
}

/// A field of what an envelope is; false for another field.
fn read_heading(envelope: &mut Envelope, reader: &mut Reader, number: u64, wire_type: u64) -> Result<bool> {
    match number {
        field::VERSION_MAJOR => envelope.version_major = enum_byte(reader.uint(wire_type)?),
        field::VERSION_MINOR => envelope.version_minor = enum_byte(reader.uint(wire_type)?),
        field::KIND => envelope.kind = wire(reader.uint(wire_type)?, EnvelopeKind::from_wire, "envelope kind")?,
        field::EPOCH => envelope.epoch = reader.uint(wire_type)? as u32,
        field::CONVERSATION_ID => envelope.conversation_id = reader.text(wire_type)?,
        field::PRIORITY => envelope.priority = reader.uint(wire_type)? as u32,
        _ => return Ok(false),
    }
    Ok(true)
}

/// A field of the stream that carries an envelope; false for another field.
fn read_stream(envelope: &mut Envelope, reader: &mut Reader, number: u64, wire_type: u64) -> Result<bool> {
    match number {
        field::SENDER_ENVIRONMENT => envelope.sender_environment = reader.text(wire_type)?,
        field::ORIGIN_ENVIRONMENT => envelope.origin_environment = reader.text(wire_type)?,
        field::STREAM_KIND => envelope.stream_kind = wire(reader.uint(wire_type)?, StreamKind::from_wire, "stream kind")?,
        field::STREAM_TARGET => envelope.stream_target = reader.text(wire_type)?,
        field::SEQUENCE => envelope.sequence = reader.uint(wire_type)?,
        _ => return Ok(false),
    }
    Ok(true)
}

/// A field of the agents an envelope goes from and to; false for another field.
fn read_ends(envelope: &mut Envelope, reader: &mut Reader, number: u64, wire_type: u64) -> Result<bool> {
    match number {
        field::SENDER_AGENT => envelope.sender_agent = reader.text(wire_type)?,
        field::SENDER_NAME => envelope.sender_name = reader.text(wire_type)?,
        field::TARGET_KIND => envelope.target_kind = wire(reader.uint(wire_type)?, TargetKind::from_wire, "target kind")?,
        field::TARGET_ID => envelope.target_id = reader.text(wire_type)?,
        field::TARGET_NAME => envelope.target_name = reader.text(wire_type)?,
        field::FIRST_ONLY => envelope.first_only = reader.uint(wire_type)? != 0,
        field::SCOPE => envelope.scope = wire(reader.uint(wire_type)?, Scope::from_wire, "scope")?,
        _ => return Ok(false),
    }
    Ok(true)
}

/// A field of what an envelope carries; false for another field.
fn read_carried(envelope: &mut Envelope, reader: &mut Reader, number: u64, wire_type: u64, max_bytes: usize, depth: u32) -> Result<bool> {
    match number {
        field::CONTENT_ENCODING => envelope.content_encoding = wire(reader.uint(wire_type)?, ContentEncoding::from_wire, "content encoding")?,
        field::CONTENT => envelope.content = reader.bytes(wire_type, max_bytes)?,
        field::TRANSFER => envelope.payload = Payload::Transfer(read_transfer(reader.message(wire_type)?, max_bytes, depth)?),
        field::CONTROL => envelope.payload = Payload::Control(read_control(reader.message(wire_type)?)?),
        field::PRESENCE => envelope.payload = Payload::Presence(read_presence(reader.message(wire_type)?)?),
        field::DIRECTORY => envelope.payload = Payload::Directory(read_directory(reader.message(wire_type)?)?),
        _ => return Ok(false),
    }
    Ok(true)
}

/// One Envelope message (no header). Fields come in any order, the last occurrence wins, unknown fields are skipped;
/// the payload is the last oneof member seen.
fn read_envelope(bytes: &[u8], max_bytes: usize, depth: u32) -> Result<Envelope> {
    // Absent means 0 in proto3: refused by the validation.
    let mut envelope = Envelope { version_major: 0, ..Envelope::default() };
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        let known = read_heading(&mut envelope, &mut reader, number, wire_type)?
            || read_stream(&mut envelope, &mut reader, number, wire_type)?
            || read_ends(&mut envelope, &mut reader, number, wire_type)?
            || read_carried(&mut envelope, &mut reader, number, wire_type, max_bytes, depth)?;
        if !known {
            reader.skip(wire_type)?;
        }
    }
    validate(&envelope, max_bytes)?;
    Ok(envelope)
}

/// A field of the agent under way; false for another field.
fn read_traveller(transfer: &mut AgentTransfer, reader: &mut Reader, number: u64, wire_type: u64, max_bytes: usize) -> Result<bool> {
    match number {
        field::TYPE_NAME => transfer.type_name = reader.text(wire_type)?,
        field::AGENT_ID => transfer.agent_id = reader.text(wire_type)?,
        field::AGENT_NAME => transfer.agent_name = reader.text(wire_type)?,
        field::STATE_ENCODING => transfer.state_encoding = wire(reader.uint(wire_type)?, ContentEncoding::from_wire, "content encoding")?,
        field::STATE => transfer.state = reader.bytes(wire_type, max_bytes)?,
        _ => return Ok(false),
    }
    Ok(true)
}

fn read_transfer(bytes: &[u8], max_bytes: usize, depth: u32) -> Result<AgentTransfer> {
    if depth > 0 {
        return Err(Error::invalid("nested agent transfer"));
    }
    let mut transfer = AgentTransfer::default();
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        if read_traveller(&mut transfer, &mut reader, number, wire_type, max_bytes)? {
            continue;
        }
        match number {
            field::TRANSFER_ID => transfer.transfer_id = reader.text(wire_type)?,
            field::QUEUE => read_queued(&mut transfer.queue, reader.message(wire_type)?, max_bytes, depth)?,
            field::USES_OBSERVABLES => transfer.uses_observables = reader.uint(wire_type)? != 0,
            field::OBSERVABLES => transfer.observables = reader.bytes(wire_type, max_bytes)?,
            _ => reader.skip(wire_type)?,
        }
    }
    Ok(transfer)
}

/// One more envelope of the queue of an agent under way.
fn read_queued(queue: &mut Vec<Envelope>, bytes: &[u8], max_bytes: usize, depth: u32) -> Result<()> {
    if queue.len() >= MAX_LIST_ITEMS {
        return Err(Error::invalid("too many queued envelopes"));
    }
    queue.push(read_envelope(bytes, max_bytes, depth + 1).map_err(|error| Error::invalid(format!("invalid queued envelope: {}", error.message)))?);
    Ok(())
}

fn read_control(bytes: &[u8]) -> Result<AgentControl> {
    let mut control = AgentControl::default();
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        match number {
            field::CONTROL_TRANSFER_ID => control.transfer_id = reader.text(wire_type)?,
            field::CONTROL_AGENT_ID => control.agent_id = reader.text(wire_type)?,
            field::ACCEPTED => control.accepted = reader.uint(wire_type)? != 0,
            field::REASON => control.reason = reader.text(wire_type)?,
            field::HOLD_MS => control.hold_ms = reader.uint(wire_type)? as u32,
            field::DELIVERED => read_position(&mut control.delivered, reader.message(wire_type)?)?,
            _ => reader.skip(wire_type)?,
        }
    }
    Ok(control)
}

/// One more position reached on a stream.
fn read_position(delivered: &mut Vec<StreamPosition>, bytes: &[u8]) -> Result<()> {
    if delivered.len() >= MAX_LIST_ITEMS {
        return Err(Error::invalid("too many delivered positions"));
    }
    let mut position = StreamPosition::default();
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        match number {
            field::POSITION_ENVIRONMENT_ID => position.environment_id = reader.text(wire_type)?,
            field::POSITION_EPOCH => position.epoch = reader.uint(wire_type)? as u32,
            field::POSITION_SEQUENCE => position.sequence = reader.uint(wire_type)?,
            _ => reader.skip(wire_type)?,
        }
    }
    delivered.push(position);
    Ok(())
}

/// A field of who announces itself and where; false for another field.
fn read_member(presence: &mut Presence, reader: &mut Reader, number: u64, wire_type: u64) -> Result<bool> {
    match number {
        field::NODE_ID => presence.node_id = reader.text(wire_type)?,
        field::ENVIRONMENT_ID => presence.environment_id = reader.text(wire_type)?,
        field::ENVIRONMENT_NAME => presence.environment_name = reader.text(wire_type)?,
        field::NAMESPACE => presence.namespace = reader.text(wire_type)?,
        field::PRESENCE_KIND => presence.kind = wire(reader.uint(wire_type)?, PresenceKind::from_wire, "presence kind")?,
        _ => return Ok(false),
    }
    Ok(true)
}

fn read_presence(bytes: &[u8]) -> Result<Presence> {
    let mut presence = Presence::default();
    let mut has_turn = false;
    let mut turn = 0;
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        if read_member(&mut presence, &mut reader, number, wire_type)? {
            continue;
        }
        match number {
            field::ONLINE => presence.online = reader.uint(wire_type)? != 0,
            field::HAS_TURN => has_turn = reader.uint(wire_type)? != 0,
            field::TURN => turn = reader.uint(wire_type)?,
            field::TIMESTAMP_MS => presence.timestamp_ms = reader.uint(wire_type)?,
            field::AGENTS => read_agent(&mut presence.agents, reader.message(wire_type)?)?,
            _ => reader.skip(wire_type)?,
        }
    }
    if has_turn {
        presence.turn = Some(turn);
    }
    Ok(presence)
}

/// One more agent of a member of the space.
fn read_agent(agents: &mut Vec<AgentEntry>, bytes: &[u8]) -> Result<()> {
    if agents.len() >= MAX_LIST_ITEMS {
        return Err(Error::invalid("too many agents in presence"));
    }
    let mut entry = AgentEntry::default();
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        match number {
            field::ENTRY_ID => entry.id = reader.text(wire_type)?,
            field::ENTRY_NAME => entry.name = reader.text(wire_type)?,
            _ => reader.skip(wire_type)?,
        }
    }
    agents.push(entry);
    Ok(())
}

fn read_directory(bytes: &[u8]) -> Result<DirectoryEvent> {
    let mut event = DirectoryEvent::default();
    let mut reader = Reader::new(bytes);
    while let Some((number, wire_type)) = reader.next()? {
        match number {
            field::EVENT => event.event = wire(reader.uint(wire_type)?, DirectoryEventKind::from_wire, "directory event")?,
            field::EVENT_AGENT_ID => event.agent_id = reader.text(wire_type)?,
            field::EVENT_AGENT_NAME => event.agent_name = reader.text(wire_type)?,
            field::EVENT_ENVIRONMENT_ID => event.environment_id = reader.text(wire_type)?,
            field::PREVIOUS_ENVIRONMENT_ID => event.previous_environment_id = reader.text(wire_type)?,
            _ => reader.skip(wire_type)?,
        }
    }
    Ok(event)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::envelope::MAX_ENVELOPE_BYTES;

    #[test]
    fn an_envelope_of_another_codec_is_refused_with_the_name_of_that_codec() {
        let error = decode(&[MAGIC, 1, 1, 0], MAX_ENVELOPE_BYTES).unwrap_err();
        assert_eq!(error.kind, ErrorKind::UnsupportedCodec);
        assert!(error.message.contains("compact"), "{}", error.message);
    }

    #[test]
    fn bytes_without_the_magic_are_not_an_envelope() {
        assert_eq!(decode(&[0, CODEC_ID, CODEC_VERSION, 0], MAX_ENVELOPE_BYTES).unwrap_err().message, "bad envelope magic");
        assert_eq!(decode(&[MAGIC, CODEC_ID], MAX_ENVELOPE_BYTES).unwrap_err().message, "envelope shorter than its header");
    }

    #[test]
    fn a_field_unknown_here_is_skipped_and_the_ones_after_it_are_read() {
        let envelope = Envelope { kind: EnvelopeKind::Query, sender_environment: "env-a".into(), stream_target: "env-b".into(), sequence: 7, ..Envelope::default() };
        let good = encode(&envelope);
        // Field 1000, a text of three bytes, before the fields of the envelope
        let mut bytes = good[..HEADER_SIZE].to_vec();
        bytes.extend_from_slice(&[0xc2, 0x3e, 0x03, b'n', b'e', b'w']);
        bytes.extend_from_slice(&good[HEADER_SIZE..]);
        assert_eq!(decode(&bytes, MAX_ENVELOPE_BYTES).unwrap(), envelope);
    }

    #[test]
    fn a_field_unknown_here_is_skipped_inside_a_payload_and_inside_its_lists() {
        let new = |writer: &mut Writer<'_>| writer.text(1000, "new");
        let entry = nested(|writer| {
            new(writer);
            writer.text(field::ENTRY_ID, "a-1");
            writer.text(field::ENTRY_NAME, "sensor");
        });
        let presence = nested(|writer| {
            new(writer);
            writer.message(field::AGENTS, &entry);
            writer.text(field::NODE_ID, "node");
        });
        let expected = Presence { node_id: "node".into(), agents: vec![AgentEntry { id: "a-1".into(), name: "sensor".into() }], ..Presence::default() };
        assert_eq!(read_presence(&presence).unwrap(), expected);
        let position = nested(|writer| {
            new(writer);
            writer.text(field::POSITION_ENVIRONMENT_ID, "env-a");
            writer.uint(field::POSITION_EPOCH, 2);
            writer.uint(field::POSITION_SEQUENCE, 9);
        });
        let control = nested(|writer| {
            new(writer);
            writer.message(field::DELIVERED, &position);
            writer.text(field::REASON, "full");
        });
        let expected = AgentControl { reason: "full".into(), delivered: vec![StreamPosition { environment_id: "env-a".into(), epoch: 2, sequence: 9 }], ..AgentControl::default() };
        assert_eq!(read_control(&control).unwrap(), expected);
        let transfer = nested(|writer| {
            new(writer);
            writer.text(field::TYPE_NAME, "Sensor");
        });
        assert_eq!(read_transfer(&transfer, MAX_ENVELOPE_BYTES, 0).unwrap(), AgentTransfer { type_name: "Sensor".into(), ..AgentTransfer::default() });
    }

    #[test]
    fn a_list_longer_than_the_maximum_is_refused() {
        let list = |field: u64, item: &[u8], count: usize| nested(|writer| (0..count).for_each(|_| writer.message(field, item)));
        let query = encode(&Envelope { kind: EnvelopeKind::Query, sender_environment: "env-a".into(), stream_target: "env-b".into(), ..Envelope::default() });
        let query = &query[HEADER_SIZE..];
        let over = MAX_LIST_ITEMS + 1;
        assert_eq!(read_presence(&list(field::AGENTS, &[], MAX_LIST_ITEMS)).unwrap().agents.len(), MAX_LIST_ITEMS);
        assert_eq!(read_presence(&list(field::AGENTS, &[], over)).unwrap_err().message, "too many agents in presence");
        assert_eq!(read_control(&list(field::DELIVERED, &[], MAX_LIST_ITEMS)).unwrap().delivered.len(), MAX_LIST_ITEMS);
        assert_eq!(read_control(&list(field::DELIVERED, &[], over)).unwrap_err().message, "too many delivered positions");
        assert_eq!(read_transfer(&list(field::QUEUE, query, MAX_LIST_ITEMS), MAX_ENVELOPE_BYTES, 0).unwrap().queue.len(), MAX_LIST_ITEMS);
        assert_eq!(read_transfer(&list(field::QUEUE, query, over), MAX_ENVELOPE_BYTES, 0).unwrap_err().message, "too many queued envelopes");
    }

    #[test]
    fn an_agent_under_way_queued_for_another_one_is_refused() {
        let offer = Envelope {
            kind: EnvelopeKind::AgentOffer,
            sender_environment: "env-a".into(),
            stream_target: "env-b".into(),
            payload: Payload::Transfer(AgentTransfer { transfer_id: "t-1".into(), type_name: "Sensor".into(), agent_id: "a-1".into(), ..AgentTransfer::default() }),
            ..Envelope::default()
        };
        let transfer = nested(|writer| writer.message(field::QUEUE, &encode(&offer)[HEADER_SIZE..]));
        assert_eq!(read_transfer(&transfer, MAX_ENVELOPE_BYTES, 0).unwrap_err().message, "invalid queued envelope: nested agent transfer");
    }

    #[test]
    fn an_unknown_envelope_kind_is_refused() {
        let mut bytes = vec![MAGIC, CODEC_ID, CODEC_VERSION, 0];
        bytes.extend_from_slice(&[0x08, 0x01, 0x18, 0x0b]);
        assert_eq!(decode(&bytes, MAX_ENVELOPE_BYTES).unwrap_err().message, "unknown envelope kind");
    }
}
