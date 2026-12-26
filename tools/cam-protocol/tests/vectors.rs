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

//! The binary vectors of the protobuf codec (tests/unit/vectors/envelope/protobuf/v1/, checked against protoc): each one
//! decodes to the fields its JSON description gives, and encodes back to the same bytes.

use cam_protocol::envelope::{Envelope, MAX_ENVELOPE_BYTES, Payload, PresenceKind};
use cam_protocol::protobuf;
use serde_json::{Map, Value, json};
use std::path::PathBuf;

fn vectors() -> Vec<(String, Vec<u8>, Value)> {
    let folder = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../tests/unit/vectors/envelope/protobuf/v1");
    let mut vectors = Vec::new();
    for entry in std::fs::read_dir(&folder).unwrap_or_else(|error| panic!("{}: {error}", folder.display())) {
        let path = entry.unwrap().path();
        if path.extension().is_some_and(|extension| extension == "bin") {
            let bytes = std::fs::read(&path).unwrap();
            let description = std::fs::read_to_string(path.with_extension("json")).unwrap();
            let name = path.file_stem().unwrap().to_string_lossy().into_owned();
            vectors.push((name, bytes, serde_json::from_str(&description).unwrap()));
        }
    }
    vectors.sort_by(|left, right| left.0.cmp(&right.0));
    vectors
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|byte| format!("{byte:02x}")).collect()
}

/// The envelope in the shape of the JSON descriptions of the vectors.
fn describe(envelope: &Envelope) -> Value {
    let payload = match &envelope.payload {
        Payload::None => json!({"type": "none"}),
        Payload::Transfer(transfer) => json!({
            "type": "transfer", "transfer_id": transfer.transfer_id, "type_name": transfer.type_name, "agent_id": transfer.agent_id,
            "agent_name": transfer.agent_name, "state_encoding": transfer.state_encoding.to_wire(), "state": hex(&transfer.state),
            "queue": transfer.queue.iter().map(describe).collect::<Vec<_>>()
        }),
        Payload::Control(control) => {
            let mut value = json!({
                "type": "control", "transfer_id": control.transfer_id, "agent_id": control.agent_id,
                "accepted": control.accepted, "reason": control.reason
            });
            // Since 1.3, and only when announced: the descriptions of the vectors written before have no such key
            if control.hold_ms != 0 {
                value["hold_ms"] = json!(control.hold_ms);
            }
            // Since 1.4, and only when announced
            if !control.delivered.is_empty() {
                value["delivered"] = control
                    .delivered
                    .iter()
                    .map(|position| {
                        json!({
                            "environment_id": position.environment_id, "epoch": position.epoch,
                            "sequence": position.sequence
                        })
                    })
                    .collect();
            }
            value
        }
        Payload::Presence(presence) => {
            let mut value = json!({
                "type": "presence", "node_id": presence.node_id, "environment_id": presence.environment_id,
                "environment_name": presence.environment_name, "namespace": presence.namespace, "online": presence.online,
                "timestamp_ms": presence.timestamp_ms,
                "agents": presence.agents.iter().map(|agent| json!({"id": agent.id, "name": agent.name})).collect::<Vec<_>>()
            });
            if let Some(turn) = presence.turn {
                value["turn"] = json!(turn);
            }
            // Since 1.2, and only for a client: the descriptions of the vectors written before have no such key
            if presence.kind != PresenceKind::Environment {
                value["kind"] = json!(presence.kind.to_wire());
            }
            value
        }
        Payload::Directory(event) => json!({
            "type": "directory", "event": event.event.to_wire(), "agent_id": event.agent_id, "agent_name": event.agent_name,
            "environment_id": event.environment_id, "previous_environment_id": event.previous_environment_id
        }),
    };
    let mut value: Map<String, Value> = json!({
        "version_major": envelope.version_major, "version_minor": envelope.version_minor, "kind": envelope.kind.to_wire(),
        "sender_environment": envelope.sender_environment, "origin_environment": envelope.origin_environment,
        "epoch": envelope.epoch, "stream_kind": envelope.stream_kind.to_wire(), "stream_target": envelope.stream_target,
        "sequence": envelope.sequence, "conversation_id": envelope.conversation_id, "sender_agent": envelope.sender_agent,
        "target_kind": envelope.target_kind.to_wire(), "target_id": envelope.target_id, "target_name": envelope.target_name,
        "first_only": envelope.first_only, "scope": envelope.scope.to_wire(), "content_encoding": envelope.content_encoding.to_wire(),
        "content": hex(&envelope.content), "priority": envelope.priority, "payload": payload
    })
    .as_object()
    .unwrap()
    .clone();
    if !envelope.sender_name.is_empty() {
        value.insert("sender_name".into(), json!(envelope.sender_name));
    }
    Value::Object(value)
}

#[test]
fn the_sixteen_protobuf_vectors_are_read() {
    let names: Vec<String> = vectors().into_iter().map(|(name, _, _)| name).collect();
    assert_eq!(names.len(), 16, "{names:?}");
    assert!(names.contains(&"presence_online".to_string()));
    assert!(names.contains(&"presence_client".to_string()));
}

#[test]
fn a_confirmation_carries_the_positions_of_its_origin_and_the_controls_written_before_have_none() {
    for (name, bytes, _) in vectors() {
        let envelope = protobuf::decode(&bytes, MAX_ENVELOPE_BYTES).unwrap();
        if let Payload::Control(control) = envelope.payload {
            if name == "agent_commit_with_positions" {
                assert_eq!(envelope.version_minor, 4);
                let positions: Vec<(u32, u64)> = control.delivered.iter().map(|position| (position.epoch, position.sequence)).collect();
                assert_eq!(positions, vec![(77, 41), (12, 3)]);
            } else {
                assert!(control.delivered.is_empty(), "{name}");
            }
        }
    }
    // A position whose sender is not an environment id is refused, as the C++ validation does
    let (_, bytes, _) = vectors().into_iter().find(|(name, _, _)| name == "agent_commit_with_positions").unwrap();
    let mut envelope = protobuf::decode(&bytes, MAX_ENVELOPE_BYTES).unwrap();
    let Payload::Control(control) = &mut envelope.payload else { panic!("no control") };
    control.delivered[0].environment_id = "not an id".to_string();
    assert!(protobuf::decode(&protobuf::encode(&envelope), MAX_ENVELOPE_BYTES).is_err());
}

#[test]
fn the_presence_of_a_client_carries_its_kind_and_the_presences_written_before_are_those_of_environments() {
    for (name, bytes, _) in vectors() {
        let envelope = protobuf::decode(&bytes, MAX_ENVELOPE_BYTES).unwrap();
        if let Payload::Presence(presence) = envelope.payload {
            let expected = if name == "presence_client" { PresenceKind::Client } else { PresenceKind::Environment };
            assert_eq!(presence.kind, expected, "{name}");
        }
    }
    // A kind no version knows is refused, as the C++ validation does
    let (_, bytes, _) = vectors().into_iter().find(|(name, _, _)| name == "presence_client").unwrap();
    let field = bytes.windows(2).rposition(|pair| pair == [0x50, 0x01]).expect("field 10 of the presence");
    let mut unknown = bytes.clone();
    unknown[field + 1] = 0x02;
    assert!(protobuf::decode(&unknown, MAX_ENVELOPE_BYTES).is_err());
}

#[test]
fn an_offer_written_before_1_5_still_reads_without_what_the_agent_showed() {
    let folder = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../tests/unit/vectors/envelope/protobuf/v1");
    for (name, minor) in [("agent_offer_with_queue", 0), ("agent_offer_with_named_queue", 1)] {
        let bytes = std::fs::read(folder.join("before_1_5").join(name).with_extension("bin")).unwrap();
        let (_, _, mut expected) = vectors().into_iter().find(|(vector, _, _)| vector == name).unwrap();
        expected["version_minor"] = json!(minor);
        assert_eq!(describe(&protobuf::decode(&bytes, MAX_ENVELOPE_BYTES).unwrap()), expected, "{name}");
    }
}

#[test]
fn every_protobuf_vector_decodes_to_its_description() {
    for (name, bytes, description) in vectors() {
        let envelope = protobuf::decode(&bytes, MAX_ENVELOPE_BYTES).unwrap_or_else(|error| panic!("{name}: {error}"));
        assert_eq!(describe(&envelope), description, "{name}");
    }
}

#[test]
fn every_protobuf_vector_encodes_back_to_the_same_bytes() {
    for (name, bytes, _) in vectors() {
        let envelope = protobuf::decode(&bytes, MAX_ENVELOPE_BYTES).unwrap();
        assert_eq!(hex(&protobuf::encode(&envelope)), hex(&bytes), "{name}");
    }
}

#[test]
fn a_vector_cut_anywhere_is_refused_without_a_panic() {
    for (name, bytes, _) in vectors() {
        for end in 0..bytes.len() {
            // A cut may still be a valid shorter envelope (a field boundary); it must never panic.
            drop(protobuf::decode(&bytes[..end], MAX_ENVELOPE_BYTES));
        }
        assert!(protobuf::decode(&bytes[..bytes.len() - 1], MAX_ENVELOPE_BYTES).is_err() || name == "empty_message", "{name}");
    }
}

#[test]
fn an_envelope_beyond_the_maximum_is_refused() {
    let (_, bytes, _) = vectors().into_iter().find(|(name, _, _)| name == "text_message").unwrap();
    let error = protobuf::decode(&bytes, bytes.len() - 1).unwrap_err();
    assert_eq!(error.kind, cam_protocol::ErrorKind::TooLarge);
}
