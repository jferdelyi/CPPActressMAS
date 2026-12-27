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

// Envelope codec tests: round trips, binary vectors pinned under tests/unit/vectors/envelope/compact/v1
// (one .bin and one .json per vector; the .json is the readable description, the .bin the bytes a
// receiver must accept), and malformed input. CAM_WRITE_VECTORS=1 regenerates the vectors.

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <tuple>
#include <vector>

#include <CPPActressMAS/transport/codec/CompactCodec.h>
#include <CPPActressMAS/transport/codec/EnvelopeCodec.h>
#include <CPPActressMAS/transport/codec/JsonCodec.h>
#include <CPPActressMAS/transport/codec/ProtobufCodec.h>

#include "environment.hpp"

namespace {


	constexpr std::size_t MAX_BYTES = 1u << 20;
	const std::string ENV_A = "0f3c9d6e-1a2b-4c3d-8e9f-a0b1c2d3e4f5";
	const std::string ENV_B = "9e8d7c6b-5a4f-4e3d-9c2b-1a0f9e8d7c6b";
	const std::string AGENT_1 = "11111111-2222-4333-8444-555555555555";
	const std::string AGENT_2 = "66666666-7777-4888-9999-aaaaaaaaaaaa";
	const std::string NODE = "abcdefab-cdef-4abc-8def-abcdefabcdef";

	std::string hex(const std::vector<std::uint8_t>& p_bytes) {
		static const char* s_digits = "0123456789abcdef";
		std::string l_result;
		l_result.reserve(p_bytes.size() * 2);
		for (const std::uint8_t l_byte: p_bytes) {
			l_result.push_back(s_digits[l_byte >> 4]);
			l_result.push_back(s_digits[l_byte & 0x0f]);
		}
		return l_result;
	}

	std::vector<std::uint8_t> unhex(const std::string& p_text) {
		std::vector<std::uint8_t> l_result;
		for (std::size_t i = 0; i + 1 < p_text.size(); i += 2) {
			l_result.push_back(static_cast<std::uint8_t>(std::stoul(p_text.substr(i, 2), nullptr, 16)));
		}
		return l_result;
	}

	std::vector<std::uint8_t> bytes(const std::string& p_text) {
		return {p_text.begin(), p_text.end()};
	}

	// ---------------------------------------------------------------- JSON description of an envelope

	cam::json to_json(const cam::transport::Envelope& p_envelope);

	cam::json payload_to_json(const cam::transport::Envelope& p_envelope) {
		if (const auto* l_transfer = std::get_if<cam::transport::AgentTransfer>(&p_envelope.m_payload)) {
			cam::json l_queue = cam::json::array();
			for (const auto& l_queued: l_transfer->m_queue) {
				l_queue.push_back(to_json(l_queued));
			}
			return {{"type", "transfer"},
					{"transfer_id", l_transfer->m_transfer_id},
					{"type_name", l_transfer->m_type_name},
					{"agent_id", l_transfer->m_agent_id},
					{"agent_name", l_transfer->m_agent_name},
					{"state_encoding", static_cast<int>(l_transfer->m_state_encoding)},
					{"state", hex(l_transfer->m_state)},
					{"queue", l_queue}};
		}
		if (const auto* l_control = std::get_if<cam::transport::AgentControl>(&p_envelope.m_payload)) {
			cam::json l_result = {{"type", "control"},
								  {"transfer_id", l_control->m_transfer_id},
								  {"agent_id", l_control->m_agent_id},
								  {"accepted", l_control->m_accepted},
								  {"reason", l_control->m_reason}};
			// Since 1.3, and only when announced: the descriptions of the vectors written before have no such key
			if (l_control->m_hold_ms != 0) {
				l_result["hold_ms"] = l_control->m_hold_ms;
			}
			// Since 1.4, and only when announced
			if (!l_control->m_delivered.empty()) {
				cam::json l_delivered = cam::json::array();
				for (const auto& l_position: l_control->m_delivered) {
					l_delivered.push_back({{"environment_id", l_position.m_environment_id},
										   {"epoch", l_position.m_epoch},
										   {"sequence", l_position.m_sequence}});
				}
				l_result["delivered"] = l_delivered;
			}
			return l_result;
		}
		if (const auto* l_presence = std::get_if<cam::transport::Presence>(&p_envelope.m_payload)) {
			cam::json l_agents = cam::json::array();
			for (const auto& [l_id, l_name]: l_presence->m_agents) {
				l_agents.push_back({{"id", l_id}, {"name", l_name}});
			}
			cam::json l_result = {{"type", "presence"},
								  {"node_id", l_presence->m_node_id},
								  {"environment_id", l_presence->m_environment_id},
								  {"environment_name", l_presence->m_environment_name},
								  {"namespace", l_presence->m_namespace},
								  {"online", l_presence->m_online},
								  {"timestamp_ms", l_presence->m_timestamp_ms},
								  {"agents", l_agents}};
			if (l_presence->m_turn) {
				l_result["turn"] = *l_presence->m_turn;
			}
			// Since 1.2, and only for a client: the descriptions of the vectors written before have no such key
			if (l_presence->m_kind != cam::transport::PresenceKind::Environment) {
				l_result["kind"] = static_cast<int>(l_presence->m_kind);
			}
			return l_result;
		}
		if (const auto* l_event = std::get_if<cam::transport::DirectoryEvent>(&p_envelope.m_payload)) {
			return {{"type", "directory"},
					{"event", static_cast<int>(l_event->m_event)},
					{"agent_id", l_event->m_agent_id},
					{"agent_name", l_event->m_agent_name},
					{"environment_id", l_event->m_environment_id},
					{"previous_environment_id", l_event->m_previous_environment_id}};
		}
		return {{"type", "none"}};
	}

	cam::json to_json(const cam::transport::Envelope& p_envelope) {
		cam::json l_json = {{"version_major", p_envelope.m_version_major},
							{"version_minor", p_envelope.m_version_minor},
							{"kind", static_cast<int>(p_envelope.m_kind)},
							{"sender_environment", p_envelope.m_sender_environment},
							{"origin_environment", p_envelope.m_origin_environment},
							{"epoch", p_envelope.m_epoch},
							{"stream_kind", static_cast<int>(p_envelope.m_stream_kind)},
							{"stream_target", p_envelope.m_stream_target},
							{"sequence", p_envelope.m_sequence},
							{"conversation_id", p_envelope.m_conversation_id},
							{"sender_agent", p_envelope.m_sender_agent},
							{"target_kind", static_cast<int>(p_envelope.m_target_kind)},
							{"target_id", p_envelope.m_target_id},
							{"target_name", p_envelope.m_target_name},
							{"first_only", p_envelope.m_first_only},
							{"scope", static_cast<int>(p_envelope.m_scope)},
							{"content_encoding", static_cast<int>(p_envelope.m_content_encoding)},
							{"content", hex(p_envelope.m_content)},
							{"priority", p_envelope.m_priority},
							{"payload", payload_to_json(p_envelope)}};
		// Since 1.1, and only when known: the descriptions of the 1.0 vectors have no such key
		if (!p_envelope.m_sender_name.empty()) {
			l_json["sender_name"] = p_envelope.m_sender_name;
		}
		return l_json;
	}

	cam::transport::Envelope from_json(const cam::json& p_json) {
		cam::transport::Envelope l_envelope;
		l_envelope.m_version_major = p_json.at("version_major").get<std::uint8_t>();
		l_envelope.m_version_minor = p_json.at("version_minor").get<std::uint8_t>();
		l_envelope.m_kind = static_cast<cam::transport::EnvelopeKind>(p_json.at("kind").get<int>());
		l_envelope.m_sender_environment = p_json.at("sender_environment").get<std::string>();
		l_envelope.m_origin_environment = p_json.at("origin_environment").get<std::string>();
		l_envelope.m_epoch = p_json.at("epoch").get<std::uint32_t>();
		l_envelope.m_stream_kind = static_cast<cam::transport::StreamKind>(p_json.at("stream_kind").get<int>());
		l_envelope.m_stream_target = p_json.at("stream_target").get<std::string>();
		l_envelope.m_sequence = p_json.at("sequence").get<std::uint64_t>();
		l_envelope.m_conversation_id = p_json.at("conversation_id").get<std::string>();
		l_envelope.m_sender_agent = p_json.at("sender_agent").get<std::string>();
		l_envelope.m_sender_name = p_json.value("sender_name", std::string());
		l_envelope.m_target_kind = static_cast<cam::transport::TargetKind>(p_json.at("target_kind").get<int>());
		l_envelope.m_target_id = p_json.at("target_id").get<std::string>();
		l_envelope.m_target_name = p_json.at("target_name").get<std::string>();
		l_envelope.m_first_only = p_json.at("first_only").get<bool>();
		l_envelope.m_scope = static_cast<cam::transport::Scope>(p_json.at("scope").get<int>());
		l_envelope.m_content_encoding = static_cast<cam::ContentEncoding>(p_json.at("content_encoding").get<int>());
		l_envelope.m_content = unhex(p_json.at("content").get<std::string>());
		l_envelope.m_priority = p_json.at("priority").get<std::uint32_t>();
		const cam::json& l_payload = p_json.at("payload");
		const std::string l_type = l_payload.at("type").get<std::string>();
		if (l_type == "transfer") {
			cam::transport::AgentTransfer l_transfer;
			l_transfer.m_transfer_id = l_payload.at("transfer_id").get<std::string>();
			l_transfer.m_type_name = l_payload.at("type_name").get<std::string>();
			l_transfer.m_agent_id = l_payload.at("agent_id").get<std::string>();
			l_transfer.m_agent_name = l_payload.at("agent_name").get<std::string>();
			l_transfer.m_state_encoding = static_cast<cam::ContentEncoding>(l_payload.at("state_encoding").get<int>());
			l_transfer.m_state = unhex(l_payload.at("state").get<std::string>());
			for (const auto& l_queued: l_payload.at("queue")) {
				l_transfer.m_queue.push_back(from_json(l_queued));
			}
			l_envelope.m_payload = std::move(l_transfer);
		} else if (l_type == "control") {
			cam::transport::AgentControl l_control;
			l_control.m_transfer_id = l_payload.at("transfer_id").get<std::string>();
			l_control.m_agent_id = l_payload.at("agent_id").get<std::string>();
			l_control.m_accepted = l_payload.at("accepted").get<bool>();
			l_control.m_reason = l_payload.at("reason").get<std::string>();
			l_control.m_hold_ms = l_payload.value("hold_ms", std::uint32_t{0});
			if (l_payload.contains("delivered")) {
				for (const auto& l_position: l_payload.at("delivered")) {
					l_control.m_delivered.push_back({l_position.at("environment_id").get<std::string>(),
													 l_position.at("epoch").get<std::uint32_t>(),
													 l_position.at("sequence").get<std::uint64_t>()});
				}
			}
			l_envelope.m_payload = std::move(l_control);
		} else if (l_type == "presence") {
			cam::transport::Presence l_presence;
			l_presence.m_node_id = l_payload.at("node_id").get<std::string>();
			l_presence.m_environment_id = l_payload.at("environment_id").get<std::string>();
			l_presence.m_environment_name = l_payload.at("environment_name").get<std::string>();
			l_presence.m_namespace = l_payload.at("namespace").get<std::string>();
			l_presence.m_online = l_payload.at("online").get<bool>();
			l_presence.m_timestamp_ms = l_payload.at("timestamp_ms").get<std::uint64_t>();
			if (l_payload.contains("turn")) {
				l_presence.m_turn = l_payload.at("turn").get<std::uint64_t>();
			}
			for (const auto& l_agent: l_payload.at("agents")) {
				l_presence.m_agents.emplace_back(l_agent.at("id").get<std::string>(),
												 l_agent.at("name").get<std::string>());
			}
			if (l_payload.contains("kind")) {
				l_presence.m_kind = static_cast<cam::transport::PresenceKind>(l_payload.at("kind").get<int>());
			}
			l_envelope.m_payload = std::move(l_presence);
		} else if (l_type == "directory") {
			cam::transport::DirectoryEvent l_event;
			l_event.m_event = static_cast<cam::transport::DirectoryEventKind>(l_payload.at("event").get<int>());
			l_event.m_agent_id = l_payload.at("agent_id").get<std::string>();
			l_event.m_agent_name = l_payload.at("agent_name").get<std::string>();
			l_event.m_environment_id = l_payload.at("environment_id").get<std::string>();
			l_event.m_previous_environment_id = l_payload.at("previous_environment_id").get<std::string>();
			l_envelope.m_payload = std::move(l_event);
		}
		return l_envelope;
	}

	// ---------------------------------------------------------------- samples

	cam::transport::Envelope message_by_id() {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::Message;
		l_envelope.m_sender_environment = ENV_A;
		l_envelope.m_epoch = 0x01020304;
		l_envelope.m_stream_kind = cam::transport::StreamKind::In;
		l_envelope.m_stream_target = ENV_B;
		l_envelope.m_sequence = 42;
		l_envelope.m_sender_agent = AGENT_1;
		l_envelope.m_target_kind = cam::transport::TargetKind::Id;
		l_envelope.m_target_id = AGENT_2;
		l_envelope.m_content_encoding = cam::ContentEncoding::MessagePack;
		l_envelope.m_content = cam::json::to_msgpack(cam::json{{"hello", "world"}, {"n", 7}});
		return l_envelope;
	}

	cam::transport::Envelope message_by_name_first_only() {
		cam::transport::Envelope l_envelope = message_by_id();
		l_envelope.m_stream_kind = cam::transport::StreamKind::All;
		l_envelope.m_stream_target.clear();
		l_envelope.m_sequence = 1;
		l_envelope.m_target_kind = cam::transport::TargetKind::Name;
		l_envelope.m_target_id.clear();
		l_envelope.m_target_name = "worker 1";
		l_envelope.m_first_only = true;
		l_envelope.m_scope = cam::transport::Scope::Network;
		l_envelope.m_content_encoding = cam::ContentEncoding::Raw;
		l_envelope.m_content = bytes("ping");
		return l_envelope;
	}

	cam::transport::Envelope broadcast_forwarded() {
		cam::transport::Envelope l_envelope = message_by_id();
		l_envelope.m_origin_environment = ENV_B;
		l_envelope.m_stream_kind = cam::transport::StreamKind::All;
		l_envelope.m_stream_target.clear();
		l_envelope.m_sequence = 0xFFFFFFFFFFFFFFFFULL;
		l_envelope.m_conversation_id = "conv-1";
		l_envelope.m_target_kind = cam::transport::TargetKind::Broadcast;
		l_envelope.m_target_id.clear();
		l_envelope.m_scope = cam::transport::Scope::Network;
		l_envelope.m_content_encoding = cam::ContentEncoding::Cbor;
		l_envelope.m_content = cam::json::to_cbor(cam::json::array({1, 2, 3}));
		l_envelope.m_priority = 5;
		return l_envelope;
	}

	cam::transport::Envelope text_message() {
		cam::transport::Envelope l_envelope = message_by_id();
		l_envelope.m_sequence = 43;
		l_envelope.m_content_encoding = cam::ContentEncoding::Text;
		l_envelope.m_content = bytes("hello in clear");
		return l_envelope;
	}

	cam::transport::Envelope empty_message() {
		cam::transport::Envelope l_envelope = message_by_id();
		l_envelope.m_content_encoding = cam::ContentEncoding::Raw;
		l_envelope.m_content.clear();
		return l_envelope;
	}

	cam::transport::Envelope presence_online() {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::Presence;
		l_envelope.m_sender_environment = ENV_A;
		l_envelope.m_epoch = 9;
		l_envelope.m_stream_kind = cam::transport::StreamKind::Presence;
		l_envelope.m_stream_target = ENV_A;
		l_envelope.m_sequence = 1;
		cam::transport::Presence l_presence;
		l_presence.m_node_id = NODE;
		l_presence.m_environment_id = ENV_A;
		l_presence.m_environment_name = "Environment A";
		l_presence.m_namespace = "lab-1";
		l_presence.m_online = true;
		l_presence.m_turn = 12;
		l_presence.m_timestamp_ms = 1759564800000ULL;
		l_presence.m_agents = {{AGENT_1, "alice"}, {AGENT_2, "bob"}};
		l_envelope.m_payload = std::move(l_presence);
		return l_envelope;
	}

	cam::transport::Envelope presence_offline() {
		cam::transport::Envelope l_envelope = presence_online();
		l_envelope.m_sequence = 2;
		auto& l_presence = std::get<cam::transport::Presence>(l_envelope.m_payload);
		l_presence.m_online = false;
		l_presence.m_turn.reset();
		l_presence.m_agents.clear();
		return l_envelope;
	}

	cam::transport::Envelope directory_added() {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::Directory;
		l_envelope.m_sender_environment = ENV_A;
		l_envelope.m_epoch = 9;
		l_envelope.m_stream_kind = cam::transport::StreamKind::Presence;
		l_envelope.m_stream_target = ENV_A;
		l_envelope.m_sequence = 3;
		cam::transport::DirectoryEvent l_event;
		l_event.m_event = cam::transport::DirectoryEventKind::AgentMoved;
		l_event.m_agent_id = AGENT_2;
		l_event.m_agent_name = "bob";
		l_event.m_environment_id = ENV_A;
		l_event.m_previous_environment_id = ENV_B;
		l_envelope.m_payload = std::move(l_event);
		return l_envelope;
	}

	cam::transport::Envelope agent_accept() {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::AgentAccept;
		l_envelope.m_sender_environment = ENV_B;
		l_envelope.m_epoch = 77;
		l_envelope.m_stream_kind = cam::transport::StreamKind::In;
		l_envelope.m_stream_target = ENV_A;
		l_envelope.m_sequence = 8;
		cam::transport::AgentControl l_control;
		l_control.m_transfer_id = "t-0001";
		l_control.m_agent_id = AGENT_1;
		l_control.m_accepted = true;
		l_envelope.m_payload = std::move(l_control);
		return l_envelope;
	}

	// Version 1.5: an agent moves without what it shows
	cam::transport::Envelope agent_offer_with_queue() {
		cam::transport::Envelope l_envelope;
		l_envelope.m_version_minor = 5;
		l_envelope.m_kind = cam::transport::EnvelopeKind::AgentOffer;
		l_envelope.m_sender_environment = ENV_A;
		l_envelope.m_epoch = 9;
		l_envelope.m_stream_kind = cam::transport::StreamKind::Agent;
		l_envelope.m_stream_target = ENV_B;
		l_envelope.m_sequence = 1;
		cam::transport::AgentTransfer l_transfer;
		l_transfer.m_transfer_id = "t-0002";
		l_transfer.m_type_name = "MobileAgent";
		l_transfer.m_agent_id = AGENT_1;
		l_transfer.m_agent_name = "alice";
		l_transfer.m_state_encoding = cam::ContentEncoding::MessagePack;
		l_transfer.m_state = cam::json::to_msgpack(cam::json{{"counter", 3}});
		l_transfer.m_queue.push_back(message_by_id());
		l_transfer.m_queue.push_back(empty_message());
		l_envelope.m_payload = std::move(l_transfer);
		return l_envelope;
	}

	// Version 1.1: the name of the sender travels with the message
	cam::transport::Envelope message_with_sender_name() {
		cam::transport::Envelope l_envelope = message_by_id();
		l_envelope.m_version_minor = 1;
		l_envelope.m_sequence = 44;
		l_envelope.m_sender_name = "alice";
		return l_envelope;
	}

	// The queue of a moving agent keeps, since version 1.1, the names of the senders
	cam::transport::Envelope agent_offer_with_named_queue() {
		cam::transport::Envelope l_envelope = agent_offer_with_queue();
		auto& l_transfer = std::get<cam::transport::AgentTransfer>(l_envelope.m_payload);
		l_transfer.m_transfer_id = "t-0003";
		for (auto& l_queued: l_transfer.m_queue) {
			l_queued.m_version_minor = 1;
			l_queued.m_sender_name = "bob";
		}
		return l_envelope;
	}

	// Version 1.2: the presence of a client, with the adapters it announces
	cam::transport::Envelope presence_client() {
		cam::transport::Envelope l_envelope = presence_online();
		l_envelope.m_version_minor = 2;
		l_envelope.m_sender_environment = ENV_B;
		l_envelope.m_stream_target = ENV_B;
		auto& l_presence = std::get<cam::transport::Presence>(l_envelope.m_payload);
		l_presence.m_environment_id = ENV_B;
		l_presence.m_environment_name = "probe";
		l_presence.m_kind = cam::transport::PresenceKind::Client;
		l_presence.m_turn.reset();
		l_presence.m_agents = {{AGENT_2, "bus"}};
		return l_envelope;
	}

	// Version 1.3: an acceptance that announces how long the destination keeps the agent waiting for its confirmation
	cam::transport::Envelope agent_accept_with_hold() {
		cam::transport::Envelope l_envelope = agent_accept();
		l_envelope.m_version_minor = 3;
		std::get<cam::transport::AgentControl>(l_envelope.m_payload).m_hold_ms = 15000;
		return l_envelope;
	}

	// Version 1.3: the proof that the destination started the agent its origin confirmed
	cam::transport::Envelope agent_committed() {
		cam::transport::Envelope l_envelope = agent_accept();
		l_envelope.m_version_minor = 3;
		l_envelope.m_kind = cam::transport::EnvelopeKind::AgentCommitted;
		l_envelope.m_sequence = 9;
		return l_envelope;
	}

	// Version 1.4: the confirmation of an origin, with how far it had delivered the messages of network scope of two
	// senders, itself included, when the agent left its agents
	cam::transport::Envelope agent_commit_with_positions() {
		cam::transport::Envelope l_envelope = agent_accept();
		l_envelope.m_version_minor = 4;
		l_envelope.m_kind = cam::transport::EnvelopeKind::AgentCommit;
		l_envelope.m_sender_environment = ENV_A;
		l_envelope.m_stream_kind = cam::transport::StreamKind::Agent;
		l_envelope.m_stream_target = ENV_B;
		l_envelope.m_sequence = 10;
		std::get<cam::transport::AgentControl>(l_envelope.m_payload).m_delivered = {{ENV_A, 77, 41}, {ENV_B, 12, 3}};
		return l_envelope;
	}

	struct Sample {
		const char* m_name;
		cam::transport::Envelope (*m_make)();
	};

	const Sample SAMPLES[] = {
		{"message_by_id", message_by_id},
		{"message_by_name_first_only", message_by_name_first_only},
		{"broadcast_forwarded", broadcast_forwarded},
		{"text_message", text_message},
		{"empty_message", empty_message},
		{"presence_online", presence_online},
		{"presence_offline", presence_offline},
		{"directory_added", directory_added},
		{"agent_accept", agent_accept},
		{"agent_offer_with_queue", agent_offer_with_queue},
		{"message_with_sender_name", message_with_sender_name},
		{"agent_offer_with_named_queue", agent_offer_with_named_queue},
		{"presence_client", presence_client},
		{"agent_accept_with_hold", agent_accept_with_hold},
		{"agent_committed", agent_committed},
		{"agent_commit_with_positions", agent_commit_with_positions},
	};

	std::vector<std::uint8_t> read_file(const std::string& p_path) {
		std::ifstream l_in(p_path, std::ios::binary);
		return {std::istreambuf_iterator<char>(l_in), std::istreambuf_iterator<char>()};
	}

	void write_file(const std::string& p_path, const std::vector<std::uint8_t>& p_bytes) {
		std::ofstream l_out(p_path, std::ios::binary | std::ios::trunc);
		l_out.write(reinterpret_cast<const char*>(p_bytes.data()), static_cast<std::streamsize>(p_bytes.size()));
	}

	std::vector<std::uint8_t> encode(const cam::transport::EnvelopeCodec& p_codec,
									 const cam::transport::Envelope& p_envelope) {
		auto l_result = p_codec.encode(p_envelope);
		REQUIRE(l_result);
		return l_result.value();
	}

} // namespace

TEST_SUITE("envelope_codec") {

	TEST_CASE("header: magic, codec id, major version") {
		std::vector<std::uint8_t> l_bytes;
		cam::transport::EnvelopeCodec::write_header(l_bytes, cam::transport::CompactCodec::ID,
													cam::transport::CompactCodec::VERSION_MAJOR);
		REQUIRE(l_bytes.size() == cam::transport::ENVELOPE_HEADER_SIZE);
		CHECK(l_bytes[0] == cam::transport::ENVELOPE_MAGIC);
		CHECK(l_bytes[1] == 1);
		CHECK(l_bytes[2] == 1);
		CHECK(l_bytes[3] == 0);
		const auto l_header = cam::transport::EnvelopeCodec::read_header(l_bytes);
		REQUIRE(l_header);
		CHECK(l_header.value().m_codec_id == 1);
		CHECK(l_header.value().m_version_major == 1);
		CHECK_FALSE(cam::transport::EnvelopeCodec::read_header(std::vector<std::uint8_t>{0xCA, 1}));
		CHECK_FALSE(cam::transport::EnvelopeCodec::read_header(std::vector<std::uint8_t>{0x00, 1, 1, 0}));
	}

	TEST_CASE("codecs: names, identifiers, default") {
		const auto l_names = cam::transport::codec_names();
		REQUIRE(l_names.size() == 3);
		CHECK(l_names[0] == "protobuf");
		CHECK(cam::transport::make_codec("protobuf")->id() == cam::transport::ProtobufCodec::ID);
		CHECK(cam::transport::make_codec("compact")->id() == cam::transport::CompactCodec::ID);
		CHECK(cam::transport::make_codec("json")->id() == cam::transport::JsonCodec::ID);
		CHECK(cam::transport::make_codec("cbor") == nullptr);
		CHECK(cam::transport::TransportConfig{}.m_codec == "protobuf");
		for (const auto& l_name: l_names) {
			const auto l_codec = cam::transport::make_codec(l_name);
			REQUIRE(l_codec);
			CHECK(l_codec->name() == l_name);
			CHECK(l_codec->version_major() == 1);
		}
	}

	TEST_CASE("content encodings keep the values of the wire") {
		// The codecs write the value of the encoding (ContentEncoding of envelope.proto): a renamed or reordered
		// encoding must keep it
		CHECK(static_cast<int>(cam::ContentEncoding::Raw) == 0);
		CHECK(static_cast<int>(cam::ContentEncoding::BjData) == 1);
		CHECK(static_cast<int>(cam::ContentEncoding::Bson) == 2);
		CHECK(static_cast<int>(cam::ContentEncoding::Cbor) == 3);
		CHECK(static_cast<int>(cam::ContentEncoding::MessagePack) == 4);
		CHECK(static_cast<int>(cam::ContentEncoding::Ubjson) == 5);
		CHECK(static_cast<int>(cam::ContentEncoding::Text) == 6);
		CHECK(static_cast<int>(cam::ContentEncoding::Json) == 7);
	}

	TEST_CASE("every sample round-trips through every codec") {
		for (const auto& l_name: cam::transport::codec_names()) {
			const auto l_codec = cam::transport::make_codec(l_name);
			for (const Sample& l_sample: SAMPLES) {
				CAPTURE(l_name);
				CAPTURE(l_sample.m_name);
				const cam::transport::Envelope l_original = l_sample.m_make();
				REQUIRE(validate_envelope(l_original, MAX_BYTES));
				const auto l_bytes = encode(*l_codec, l_original);
				REQUIRE(l_bytes.size() > cam::transport::ENVELOPE_HEADER_SIZE);
				CHECK(l_bytes[0] == cam::transport::ENVELOPE_MAGIC);
				CHECK(l_bytes[1] == l_codec->id());
				const auto l_decoded = l_codec->decode(l_bytes, MAX_BYTES);
				REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
				CHECK(to_json(l_decoded.value()) == to_json(l_original));
			}
		}
	}

	TEST_CASE("binary vectors v1 of every codec") {
		const bool l_write = cam::test::environment_variable("CAM_WRITE_VECTORS").has_value();
		for (const auto& l_name: cam::transport::codec_names()) {
			const auto l_codec_pointer = cam::transport::make_codec(l_name);
			const cam::transport::EnvelopeCodec& l_codec = *l_codec_pointer;
			const std::string l_directory = std::string(CAM_VECTORS_DIR) + "/envelope/" + l_name + "/v1/";
			for (const Sample& l_sample: SAMPLES) {
				CAPTURE(l_name);
				CAPTURE(l_sample.m_name);
				const std::string l_bin_path = l_directory + l_sample.m_name + ".bin";
				const std::string l_json_path = l_directory + l_sample.m_name + ".json";
				const cam::transport::Envelope l_original = l_sample.m_make();
				if (l_write) {
					write_file(l_bin_path, encode(l_codec, l_original));
					const std::string l_text = to_json(l_original).dump(2) + "\n";
					write_file(l_json_path, bytes(l_text));
				}
				const auto l_bin = read_file(l_bin_path);
				const auto l_json_bytes = read_file(l_json_path);
				REQUIRE_MESSAGE(!l_bin.empty(), "missing vector " << l_bin_path);
				REQUIRE_MESSAGE(!l_json_bytes.empty(), "missing vector " << l_json_path);
				const cam::json l_description = cam::json::parse(l_json_bytes.begin(), l_json_bytes.end());

				// The description is the source of truth: it encodes to the pinned bytes...
				const cam::transport::Envelope l_described = from_json(l_description);
				CHECK(hex(encode(l_codec, l_described)) == hex(l_bin));
				// ...and the pinned bytes decode to the description.
				const auto l_decoded = l_codec.decode(l_bin, MAX_BYTES);
				REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
				CHECK(to_json(l_decoded.value()) == l_description);
				// The in-code sample still matches its vector (a change of either is deliberate).
				CHECK(to_json(l_original) == l_description);
			}
		}
	}

	TEST_CASE("the name of the sender travels from version 1.1 on") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			const auto l_codec = cam::transport::make_codec(l_name);
			const auto l_decoded = l_codec->decode(encode(*l_codec, message_with_sender_name()), MAX_BYTES);
			REQUIRE(l_decoded.has_value());
			CHECK(l_decoded.value().m_sender_name == "alice");
			// A 1.0 envelope has no name: the compact codec does not even write one
			cam::transport::Envelope l_old = message_with_sender_name();
			l_old.m_version_minor = 0;
			const auto l_old_decoded = l_codec->decode(encode(*l_codec, l_old), MAX_BYTES);
			REQUIRE(l_old_decoded.has_value());
			if (l_name == "compact") {
				CHECK(l_old_decoded.value().m_sender_name.empty());
			}
			// A name longer than any string a codec accepts is refused
			cam::transport::Envelope l_long = message_with_sender_name();
			l_long.m_sender_name.assign(cam::transport::ENVELOPE_MAX_STRING_BYTES + 1, 'x');
			CHECK_FALSE(l_codec->decode(encode(*l_codec, l_long), MAX_BYTES).has_value());
		}
	}

	TEST_CASE(
		"the kind of a presence travels from version 1.2 on, and a presence written before reads as an environment") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			const auto l_codec = cam::transport::make_codec(l_name);
			const auto l_decoded = l_codec->decode(encode(*l_codec, presence_client()), MAX_BYTES);
			REQUIRE(l_decoded.has_value());
			CHECK(std::get<cam::transport::Presence>(l_decoded.value().m_payload).m_kind ==
				  cam::transport::PresenceKind::Client);
			// The presences pinned before 1.2 are read as those of environments
			for (const std::string l_vector: {"presence_online", "presence_offline"}) {
				CAPTURE(l_vector);
				const auto l_bin =
					read_file(std::string(CAM_VECTORS_DIR) + "/envelope/" + l_name + "/v1/" + l_vector + ".bin");
				REQUIRE_FALSE(l_bin.empty());
				const auto l_pinned = l_codec->decode(l_bin, MAX_BYTES);
				REQUIRE(l_pinned.has_value());
				CHECK(std::get<cam::transport::Presence>(l_pinned.value().m_payload).m_kind ==
					  cam::transport::PresenceKind::Environment);
			}
			// A 1.1 presence has no kind: the compact codec does not even write one
			cam::transport::Envelope l_old = presence_client();
			l_old.m_version_minor = 1;
			const auto l_old_decoded = l_codec->decode(encode(*l_codec, l_old), MAX_BYTES);
			REQUIRE(l_old_decoded.has_value());
			if (l_name == "compact") {
				CHECK(std::get<cam::transport::Presence>(l_old_decoded.value().m_payload).m_kind ==
					  cam::transport::PresenceKind::Environment);
			}
		}
	}

	TEST_CASE(
		"the kind of a client costs one byte in compact, a field in protobuf and a key in JSON; an environment writes none") {
		cam::transport::Envelope l_environment = presence_client();
		std::get<cam::transport::Presence>(l_environment.m_payload).m_kind = cam::transport::PresenceKind::Environment;
		SUBCASE("compact: one byte at the end of the presence, a value it does not know refused") {
			const cam::transport::CompactCodec l_codec;
			const auto l_client = encode(l_codec, presence_client());
			CHECK(l_client.size() == encode(l_codec, l_environment).size() + 1);
			REQUIRE_FALSE(l_client.empty());
			CHECK(l_client.back() == 1);
			auto l_unknown = l_client;
			l_unknown.back() = 2;
			CHECK_FALSE(l_codec.decode(l_unknown, MAX_BYTES));
		}
		SUBCASE("protobuf: field 10 of the presence, varint") {
			const cam::transport::ProtobufCodec l_codec;
			const auto l_client = encode(l_codec, presence_client());
			CHECK(l_client.size() == encode(l_codec, l_environment).size() + 2);
			const std::vector<std::uint8_t> l_field{0x50, 0x01};
			CHECK(std::search(l_client.begin(), l_client.end(), l_field.begin(), l_field.end()) != l_client.end());
		}
		SUBCASE("json: \"kind\": \"client\", a name it does not know refused") {
			const cam::transport::JsonCodec l_codec;
			const auto l_client = encode(l_codec, presence_client());
			const std::string l_text(l_client.begin() + cam::transport::ENVELOPE_HEADER_SIZE, l_client.end());
			CHECK(l_text.find("\"kind\":\"client\"") != std::string::npos);
			const auto l_plain = encode(l_codec, l_environment);
			const std::string l_plain_text(l_plain.begin() + cam::transport::ENVELOPE_HEADER_SIZE, l_plain.end());
			CHECK(l_plain_text.find("\"kind\":\"environment\"") == std::string::npos);
			std::string l_bad = l_text;
			l_bad.replace(l_bad.find("\"kind\":\"client\""), 15, "\"kind\":\"robot\"");
			std::vector<std::uint8_t> l_frame(l_client.begin(),
											  l_client.begin() + cam::transport::ENVELOPE_HEADER_SIZE);
			l_frame.insert(l_frame.end(), l_bad.begin(), l_bad.end());
			CHECK_FALSE(l_codec.decode(l_frame, MAX_BYTES));
		}
	}

	TEST_CASE("the hold of an acceptance travels from version 1.3 on, and a control written before reads without one") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			const auto l_codec = cam::transport::make_codec(l_name);
			const auto l_decoded = l_codec->decode(encode(*l_codec, agent_accept_with_hold()), MAX_BYTES);
			REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
			CHECK(std::get<cam::transport::AgentControl>(l_decoded.value().m_payload).m_hold_ms == 15000);
			// The acceptance pinned before 1.3 announces no hold
			const auto l_bin = read_file(std::string(CAM_VECTORS_DIR) + "/envelope/" + l_name + "/v1/agent_accept.bin");
			REQUIRE_FALSE(l_bin.empty());
			const auto l_pinned = l_codec->decode(l_bin, MAX_BYTES);
			REQUIRE(l_pinned.has_value());
			CHECK(std::get<cam::transport::AgentControl>(l_pinned.value().m_payload).m_hold_ms == 0);
			// A 1.2 control has no hold: the compact codec does not even write one
			cam::transport::Envelope l_old = agent_accept_with_hold();
			l_old.m_version_minor = 2;
			const auto l_old_decoded = l_codec->decode(encode(*l_codec, l_old), MAX_BYTES);
			REQUIRE(l_old_decoded.has_value());
			if (l_name == "compact") {
				CHECK(std::get<cam::transport::AgentControl>(l_old_decoded.value().m_payload).m_hold_ms == 0);
			}
			// The proof of arrival is a control, read back as written
			const auto l_committed = l_codec->decode(encode(*l_codec, agent_committed()), MAX_BYTES);
			REQUIRE_MESSAGE(l_committed.has_value(), (l_committed ? std::string() : l_committed.error().m_message));
			CHECK(l_committed.value().m_kind == cam::transport::EnvelopeKind::AgentCommitted);
			CHECK(std::holds_alternative<cam::transport::AgentControl>(l_committed.value().m_payload));
		}
	}

	TEST_CASE("the positions of a confirmation travel from version 1.4 on, a control written before has none") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			const auto l_codec = cam::transport::make_codec(l_name);
			const auto l_decoded = l_codec->decode(encode(*l_codec, agent_commit_with_positions()), MAX_BYTES);
			REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
			const auto& l_control = std::get<cam::transport::AgentControl>(l_decoded.value().m_payload);
			REQUIRE(l_control.m_delivered.size() == 2);
			CHECK(l_control.m_delivered[0].m_environment_id == ENV_A);
			CHECK(l_control.m_delivered[0].m_epoch == 77);
			CHECK(l_control.m_delivered[0].m_sequence == 41);
			CHECK(l_control.m_delivered[1].m_environment_id == ENV_B);
			CHECK(l_control.m_hold_ms == 0);
			// The controls pinned before 1.4 have none
			for (const std::string l_vector: {"agent_accept", "agent_accept_with_hold", "agent_committed"}) {
				CAPTURE(l_vector);
				const std::string l_directory = std::string(CAM_VECTORS_DIR) + "/envelope/" + l_name + "/v1/";
				const auto l_bin = read_file(l_directory + l_vector + ".bin");
				REQUIRE_FALSE(l_bin.empty());
				const auto l_pinned = l_codec->decode(l_bin, MAX_BYTES);
				REQUIRE(l_pinned.has_value());
				CHECK(std::get<cam::transport::AgentControl>(l_pinned.value().m_payload).m_delivered.empty());
			}
			// A 1.3 control has no positions: the compact codec does not even write them, and a reader of 1.3 reads it
			cam::transport::Envelope l_old = agent_commit_with_positions();
			l_old.m_version_minor = 3;
			const auto l_old_decoded = l_codec->decode(encode(*l_codec, l_old), MAX_BYTES);
			REQUIRE(l_old_decoded.has_value());
			if (l_name == "compact") {
				CHECK(std::get<cam::transport::AgentControl>(l_old_decoded.value().m_payload).m_delivered.empty());
			}
			// A position whose sender is not an environment id is refused
			cam::transport::Envelope l_invalid = agent_commit_with_positions();
			std::get<cam::transport::AgentControl>(l_invalid.m_payload).m_delivered[0].m_environment_id = "not an id";
			CHECK_FALSE(l_codec->decode(encode(*l_codec, l_invalid), MAX_BYTES).has_value());
		}
	}

	TEST_CASE("an offer written before version 1.5 still reads, without what the agent showed") {
		for (const auto& l_name: cam::transport::codec_names()) {
			const auto l_codec = cam::transport::make_codec(l_name);
			const std::string l_directory = std::string(CAM_VECTORS_DIR) + "/envelope/" + l_name + "/v1/before_1_5/";
			for (const auto& [l_vector, l_minor, l_make]:
				 {std::tuple{"agent_offer_with_queue", 0, &agent_offer_with_queue},
				  std::tuple{"agent_offer_with_named_queue", 1, &agent_offer_with_named_queue}}) {
				CAPTURE(l_name);
				CAPTURE(l_vector);
				const auto l_bin = read_file(l_directory + l_vector + ".bin");
				REQUIRE_FALSE(l_bin.empty());
				const auto l_decoded = l_codec->decode(l_bin, MAX_BYTES);
				REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
				cam::transport::Envelope l_expected = l_make();
				l_expected.m_version_minor = static_cast<std::uint8_t>(l_minor);
				CHECK(to_json(l_decoded.value()) == to_json(l_expected));
				// Written in its version, it reads in every version
				const auto l_again = l_codec->decode(encode(*l_codec, l_expected), MAX_BYTES);
				REQUIRE(l_again.has_value());
				CHECK(to_json(l_again.value()) == to_json(l_expected));
			}
		}
	}

	TEST_CASE("the hold costs four bytes in compact, a field in protobuf, a key in JSON; a control without one, none") {
		cam::transport::Envelope l_without = agent_accept_with_hold();
		std::get<cam::transport::AgentControl>(l_without.m_payload).m_hold_ms = 0;
		SUBCASE("compact: four bytes at the end of the control") {
			const cam::transport::CompactCodec l_codec;
			CHECK(encode(l_codec, agent_accept_with_hold()).size() == encode(l_codec, l_without).size() + 4);
		}
		SUBCASE("protobuf: field 5 of the control, varint") {
			const cam::transport::ProtobufCodec l_codec;
			// 15000 is two bytes of varint, after the tag (5 << 3) | 0 = 0x28
			const auto l_with = encode(l_codec, agent_accept_with_hold());
			CHECK(l_with.size() == encode(l_codec, l_without).size() + 3);
			const std::vector<std::uint8_t> l_field{0x28, 0x98, 0x75};
			CHECK(std::search(l_with.begin(), l_with.end(), l_field.begin(), l_field.end()) != l_with.end());
		}
		SUBCASE("json: \"hold_ms\": 15000, no key without it") {
			const cam::transport::JsonCodec l_codec;
			const auto l_with = encode(l_codec, agent_accept_with_hold());
			const std::string l_text(l_with.begin() + cam::transport::ENVELOPE_HEADER_SIZE, l_with.end());
			CHECK(l_text.find("\"hold_ms\":15000") != std::string::npos);
			const auto l_plain = encode(l_codec, l_without);
			const std::string l_plain_text(l_plain.begin() + cam::transport::ENVELOPE_HEADER_SIZE, l_plain.end());
			CHECK(l_plain_text.find("hold_ms") == std::string::npos);
		}
	}

	TEST_CASE("size of a bare message stays close to the micro-benchmark") {
		const cam::transport::Envelope l_envelope = empty_message();
		// compact: 4 header + fixed scalars + four UUID strings, around 220 bytes; protobuf omits the
		// defaults and prefixes with varints: smaller still; json spells the names out.
		CHECK(encode(cam::transport::CompactCodec(), l_envelope).size() < 260);
		CHECK(encode(cam::transport::ProtobufCodec(), l_envelope).size() < 200);
		CHECK(encode(cam::transport::JsonCodec(), l_envelope).size() < 700);
	}

	TEST_CASE("protobuf: proto3 wire format details") {
		const cam::transport::ProtobufCodec l_codec;
		const cam::transport::Envelope l_original = message_by_id();
		const auto l_good = encode(l_codec, l_original);

		SUBCASE("an unknown field is skipped") {
			auto l_bytes = l_good;
			// field 99, varint: tag = (99 << 3) | 0 = 792 → varint 0x98 0x06, value 1
			l_bytes.push_back(0x98);
			l_bytes.push_back(0x06);
			l_bytes.push_back(0x01);
			// field 100, length-delimited: tag (100 << 3) | 2 = 802 → varint 0xA2 0x06, length 3, three bytes
			l_bytes.push_back(0xA2);
			l_bytes.push_back(0x06);
			l_bytes.push_back(3);
			l_bytes.push_back('a');
			l_bytes.push_back('b');
			l_bytes.push_back('c');
			const auto l_decoded = l_codec.decode(l_bytes, MAX_BYTES);
			REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
			CHECK(to_json(l_decoded.value()) == to_json(l_original));
		}
		SUBCASE("a wrong wire type is refused") {
			auto l_bytes = l_good;
			l_bytes.push_back((4 << 3) | 0);  // sender_environment as a varint
			l_bytes.push_back(1);
			CHECK_FALSE(l_codec.decode(l_bytes, MAX_BYTES));
		}
		SUBCASE("a group is refused") {
			auto l_bytes = l_good;
			l_bytes.push_back((30 << 3) | 3);  // an unknown field as a start-group
			CHECK_FALSE(l_codec.decode(l_bytes, MAX_BYTES));
		}
		SUBCASE("an enum out of range is refused by the validation") {
			auto l_bytes = l_good;
			l_bytes.push_back((3 << 3) | 0);  // kind, last occurrence wins
			l_bytes.push_back(200);
			l_bytes.push_back(1);
			const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::InvalidEnvelope);
		}
		SUBCASE("a missing version is refused") {
			// Everything but field 1: rebuild from the sample with version 0, which proto3 omits.
			cam::transport::Envelope l_unversioned = l_original;
			l_unversioned.m_version_major = 0;
			const auto l_bytes = l_codec.encode(l_unversioned);
			REQUIRE(l_bytes);
			const auto l_result = l_codec.decode(l_bytes.value(), MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::UnsupportedVersion);
		}
		SUBCASE("defaults are omitted") {
			// A Raw empty content writes neither the encoding (0) nor the content (empty): the bare message
			// is just the header, the version, the kind and the four identifiers with their tags.
			const auto l_empty = encode(l_codec, empty_message());
			CHECK(l_empty.size() < l_good.size());
			CHECK(l_empty.size() <= cam::transport::ENVELOPE_HEADER_SIZE + 2 + 2 + 4 * (2 + 36) + 2 +
										6);  // version, kind, four identifiers, epoch, sequence: nothing else
		}
	}

	TEST_CASE("json: readable envelope") {
		const cam::transport::JsonCodec l_codec;
		const auto l_bytes = encode(l_codec, text_message());
		const std::string l_text(l_bytes.begin() + cam::transport::ENVELOPE_HEADER_SIZE, l_bytes.end());
		CHECK(l_text.find("\"content_text\":\"hello in clear\"") != std::string::npos);
		CHECK(l_text.find("\"kind\":\"message\"") != std::string::npos);
		CHECK(l_text.find("\"content_encoding\":\"text\"") != std::string::npos);

		SUBCASE("invalid JSON is refused") {
			auto l_cut = l_bytes;
			l_cut.resize(l_cut.size() - 1);
			CHECK_FALSE(l_codec.decode(l_cut, MAX_BYTES));
		}
		SUBCASE("an unknown enum name is refused") {
			std::string l_bad = l_text;
			l_bad.replace(l_bad.find("\"kind\":\"message\""), 16, "\"kind\":\"rumour\"");
			std::vector<std::uint8_t> l_frame(l_bytes.begin(), l_bytes.begin() + cam::transport::ENVELOPE_HEADER_SIZE);
			l_frame.insert(l_frame.end(), l_bad.begin(), l_bad.end());
			CHECK_FALSE(l_codec.decode(l_frame, MAX_BYTES));
		}
		SUBCASE("unknown members are ignored and absent members take their default") {
			const std::string l_minimal = "{\"version_major\":1,\"kind\":\"message\",\"sender_environment\":\"" +
										  ENV_A + "\",\"stream_target\":\"" + ENV_B + "\",\"sender_agent\":\"" +
										  AGENT_1 + "\",\"target_id\":\"" + AGENT_2 + "\",\"future_member\":{\"x\":1}}";
			std::vector<std::uint8_t> l_frame(l_bytes.begin(), l_bytes.begin() + cam::transport::ENVELOPE_HEADER_SIZE);
			l_frame.insert(l_frame.end(), l_minimal.begin(), l_minimal.end());
			const auto l_decoded = l_codec.decode(l_frame, MAX_BYTES);
			REQUIRE_MESSAGE(l_decoded.has_value(), (l_decoded ? std::string() : l_decoded.error().m_message));
			CHECK(l_decoded.value().m_sequence == 0);
			CHECK(l_decoded.value().m_content.empty());
		}
		SUBCASE("bad base64 is refused") {
			const std::string l_bad = "{\"version_major\":1,\"kind\":\"message\",\"sender_environment\":\"" + ENV_A +
									  "\",\"stream_target\":\"" + ENV_B + "\",\"sender_agent\":\"" + AGENT_1 +
									  "\",\"target_id\":\"" + AGENT_2 + "\",\"content\":\"not*base64\"}";
			std::vector<std::uint8_t> l_frame(l_bytes.begin(), l_bytes.begin() + cam::transport::ENVELOPE_HEADER_SIZE);
			l_frame.insert(l_frame.end(), l_bad.begin(), l_bad.end());
			CHECK_FALSE(l_codec.decode(l_frame, MAX_BYTES));
		}
	}

	TEST_CASE("every codec refuses a bad header, a foreign codec id, a wrong version and garbage") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			const auto l_codec = cam::transport::make_codec(l_name);
			const auto l_good = encode(*l_codec, message_by_id());
			auto l_magic = l_good;
			l_magic[0] = 0xCB;
			CHECK_FALSE(l_codec->decode(l_magic, MAX_BYTES));
			auto l_other = l_good;
			l_other[1] = static_cast<std::uint8_t>(l_codec->id() + 1);
			const auto l_other_result = l_codec->decode(l_other, MAX_BYTES);
			REQUIRE_FALSE(l_other_result);
			CHECK(l_other_result.error().m_code == cam::transport::ErrorCode::UnsupportedCodec);
			auto l_version = l_good;
			l_version[2] = 2;
			const auto l_version_result = l_codec->decode(l_version, MAX_BYTES);
			REQUIRE_FALSE(l_version_result);
			CHECK(l_version_result.error().m_code == cam::transport::ErrorCode::UnsupportedVersion);
			const auto l_large = l_codec->decode(l_good, l_good.size() - 1);
			REQUIRE_FALSE(l_large);
			CHECK(l_large.error().m_code == cam::transport::ErrorCode::TooLarge);
			// A cut inside the first string field never decodes; compact, with its fixed layout, refuses any
			// cut, while a proto3 or JSON prefix ending on a field boundary may still be a valid envelope.
			const std::vector<std::uint8_t> l_inside(l_good.begin(),
													 l_good.begin() + cam::transport::ENVELOPE_HEADER_SIZE + 8);
			CHECK_FALSE(l_codec->decode(l_inside, MAX_BYTES));
			for (std::size_t l_size = 0; l_size < l_good.size(); l_size += 7) {
				const std::vector<std::uint8_t> l_cut(l_good.begin(),
													  l_good.begin() + static_cast<std::ptrdiff_t>(l_size));
				const auto l_result = l_codec->decode(l_cut, MAX_BYTES);
				if (l_name == "compact") {
					CHECK_FALSE(l_result);
				} else if (l_result) {
					CHECK(validate_envelope(l_result.value(), MAX_BYTES));
				}
			}
			std::uint32_t l_seed = 12345;
			for (int i = 0; i < 1000; i++) {
				std::vector<std::uint8_t> l_bytes(static_cast<std::size_t>(i % 300));
				for (auto& l_byte: l_bytes) {
					l_seed = l_seed * 1103515245u + 12345u;
					l_byte = static_cast<std::uint8_t>(l_seed >> 16);
				}
				if (l_bytes.size() >= 3) {
					l_bytes[0] = cam::transport::ENVELOPE_MAGIC;
					l_bytes[1] = l_codec->id();
					l_bytes[2] = l_codec->version_major();
				}
				(void) l_codec->decode(l_bytes, MAX_BYTES);
			}
		}
	}

	TEST_CASE("compact: malformed input is refused with a validation error") {
		const cam::transport::CompactCodec l_codec;
		const auto l_good = encode(l_codec, message_by_id());

		SUBCASE("truncated anywhere") {
			for (std::size_t l_size = 0; l_size < l_good.size(); l_size += 7) {
				const std::vector<std::uint8_t> l_cut(l_good.begin(),
													  l_good.begin() + static_cast<std::ptrdiff_t>(l_size));
				const auto l_result = l_codec.decode(l_cut, MAX_BYTES);
				CHECK_FALSE(l_result);
			}
		}
		SUBCASE("trailing bytes") {
			auto l_bytes = l_good;
			l_bytes.push_back(0);
			const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::InvalidEnvelope);
		}
		SUBCASE("bad magic") {
			auto l_bytes = l_good;
			l_bytes[0] = 0xCB;
			CHECK_FALSE(l_codec.decode(l_bytes, MAX_BYTES));
		}
		SUBCASE("other codec id") {
			auto l_bytes = l_good;
			l_bytes[1] = 2;
			const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::UnsupportedCodec);
		}
		SUBCASE("other major version") {
			auto l_bytes = l_good;
			l_bytes[2] = 2;
			const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::UnsupportedVersion);
		}
		SUBCASE("unknown enum values") {
			auto l_bytes = l_good;
			l_bytes[5] = 200;  // kind
			CHECK_FALSE(l_codec.decode(l_bytes, MAX_BYTES));
		}
		SUBCASE("larger than the configured maximum") {
			const auto l_result = l_codec.decode(l_good, l_good.size() - 1);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::TooLarge);
		}
		SUBCASE("absurd string length") {
			auto l_bytes = l_good;
			// first string: sender environment, length at offset 6
			l_bytes[6] = 0xFF;
			l_bytes[7] = 0xFF;
			l_bytes[8] = 0xFF;
			l_bytes[9] = 0x7F;
			const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::TooLarge);
		}
		SUBCASE("unknown payload tag") {
			// Each byte in turn takes a value that no tag has: the one of the payload tag is refused by name, wherever it is
			bool l_refused_tag = false;
			for (std::size_t i = 3; i < l_good.size(); i++) {
				auto l_bytes = l_good;
				l_bytes[i] = 0xEE;
				const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
				if (!l_result && l_result.error().m_message.find("unknown payload tag") != std::string::npos) {
					l_refused_tag = true;
				}
			}
			CHECK(l_refused_tag);
		}
		SUBCASE("random garbage never crashes") {
			std::uint32_t l_seed = 12345;
			for (int i = 0; i < 2000; i++) {
				std::vector<std::uint8_t> l_bytes(static_cast<std::size_t>(i % 300));
				for (auto& l_byte: l_bytes) {
					l_seed = l_seed * 1103515245u + 12345u;
					l_byte = static_cast<std::uint8_t>(l_seed >> 16);
				}
				if (l_bytes.size() >= 3) {
					l_bytes[0] = cam::transport::ENVELOPE_MAGIC;
					l_bytes[1] = cam::transport::CompactCodec::ID;
					l_bytes[2] = cam::transport::CompactCodec::VERSION_MAJOR;
				}
				(void) l_codec.decode(l_bytes, MAX_BYTES);
			}
		}
	}

	TEST_CASE("validation: identifiers and consistency") {
		cam::transport::Envelope l_envelope = message_by_id();
		CHECK(validate_envelope(l_envelope, MAX_BYTES));

		SUBCASE("empty sender environment") {
			l_envelope.m_sender_environment.clear();
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("sender with a slash") {
			l_envelope.m_sender_environment = "a/b";
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("stream target on the all stream") {
			l_envelope.m_stream_kind = cam::transport::StreamKind::All;
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("missing stream target on a unicast stream") {
			l_envelope.m_stream_target.clear();
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("message by name without a name") {
			l_envelope.m_target_kind = cam::transport::TargetKind::Name;
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("message carrying a typed payload") {
			l_envelope.m_payload = cam::transport::AgentControl{"t", AGENT_1, true, ""};
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("content over the maximum") {
			CHECK_FALSE(validate_envelope(l_envelope, l_envelope.m_content.size() - 1));
		}
		SUBCASE("control without payload") {
			l_envelope.m_kind = cam::transport::EnvelopeKind::AgentCommit;
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("presence of a kind no version knows") {
			cam::transport::Envelope l_presence = presence_client();
			std::get<cam::transport::Presence>(l_presence.m_payload).m_kind =
				static_cast<cam::transport::PresenceKind>(2);
			CHECK_FALSE(validate_envelope(l_presence, MAX_BYTES));
		}
		SUBCASE("presence with an invalid namespace") {
			cam::transport::Envelope l_presence = presence_online();
			std::get<cam::transport::Presence>(l_presence.m_payload).m_namespace = "Lab 1";
			CHECK_FALSE(validate_envelope(l_presence, MAX_BYTES));
		}
		SUBCASE("another major version") {
			l_envelope.m_version_major = 2;
			const auto l_result = validate_envelope(l_envelope, MAX_BYTES);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::transport::ErrorCode::UnsupportedVersion);
		}
		SUBCASE("kinds, scope and encoding out of their enumerations") {
			// Values a decoder may read from the wire, beyond the last one of each enumeration
			cam::transport::Envelope l_kind = l_envelope;
			l_kind.m_kind = static_cast<cam::transport::EnvelopeKind>(200);
			CHECK_FALSE(validate_envelope(l_kind, MAX_BYTES));
			cam::transport::Envelope l_stream = l_envelope;
			l_stream.m_stream_kind = static_cast<cam::transport::StreamKind>(200);
			CHECK_FALSE(validate_envelope(l_stream, MAX_BYTES));
			cam::transport::Envelope l_target = l_envelope;
			l_target.m_target_kind = static_cast<cam::transport::TargetKind>(200);
			CHECK_FALSE(validate_envelope(l_target, MAX_BYTES));
			cam::transport::Envelope l_scope = l_envelope;
			l_scope.m_scope = static_cast<cam::transport::Scope>(200);
			CHECK_FALSE(validate_envelope(l_scope, MAX_BYTES));
			cam::transport::Envelope l_encoding = l_envelope;
			l_encoding.m_content_encoding = static_cast<cam::ContentEncoding>(200);
			CHECK_FALSE(validate_envelope(l_encoding, MAX_BYTES));
		}
		SUBCASE("a proof of arrival without its control, or with an invalid one") {
			cam::transport::Envelope l_committed = agent_committed();
			CHECK(validate_envelope(l_committed, MAX_BYTES));
			std::get<cam::transport::AgentControl>(l_committed.m_payload).m_transfer_id.clear();
			CHECK_FALSE(validate_envelope(l_committed, MAX_BYTES));
			l_committed.m_payload = std::monostate{};
			CHECK_FALSE(validate_envelope(l_committed, MAX_BYTES));
		}
		SUBCASE("origin environment with a slash") {
			l_envelope.m_origin_environment = "a/b";
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("message without its sender agent") {
			l_envelope.m_sender_agent.clear();
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("message by id without a target") {
			l_envelope.m_target_id.clear();
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
		SUBCASE("message to an environment without its identifier") {
			l_envelope.m_target_kind = cam::transport::TargetKind::Environment;
			l_envelope.m_target_id = "a/b";
			CHECK_FALSE(validate_envelope(l_envelope, MAX_BYTES));
		}
	}

	TEST_CASE("validation: each payload is refused with its reason") {
		const auto l_refusal = [](const cam::transport::Envelope& p_envelope, const std::size_t p_max_bytes) {
			const auto l_result = validate_envelope(p_envelope, p_max_bytes);
			return l_result ? std::string("accepted") : l_result.error().m_message;
		};
		SUBCASE("an offer") {
			cam::transport::Envelope l_offer = agent_offer_with_queue();
			CHECK(l_refusal(l_offer, MAX_BYTES) == "accepted");
			CHECK(l_refusal(l_offer, 1) == "agent state larger than the configured maximum");
			std::get<cam::transport::AgentTransfer>(l_offer.m_payload).m_type_name.clear();
			CHECK(l_refusal(l_offer, MAX_BYTES) == "invalid agent transfer");
			l_offer.m_payload = std::monostate{};
			CHECK(l_refusal(l_offer, MAX_BYTES) == "agent offer without transfer payload");
		}
		SUBCASE("a control with more positions than a list holds") {
			cam::transport::Envelope l_commit = agent_commit_with_positions();
			auto& l_delivered = std::get<cam::transport::AgentControl>(l_commit.m_payload).m_delivered;
			const auto l_position = l_delivered.front();
			l_delivered.assign(cam::transport::ENVELOPE_MAX_LIST_ITEMS + 1, l_position);
			CHECK(l_refusal(l_commit, MAX_BYTES) == "too many delivered positions");
		}
		SUBCASE("a presence") {
			cam::transport::Envelope l_presence = presence_client();
			std::get<cam::transport::Presence>(l_presence.m_payload).m_agents = {{"a/b", "bus"}};
			CHECK(l_refusal(l_presence, MAX_BYTES) == "invalid agent id in presence");
			l_presence.m_payload = std::monostate{};
			CHECK(l_refusal(l_presence, MAX_BYTES) == "presence without presence payload");
		}
		SUBCASE("a directory event") {
			cam::transport::Envelope l_event = directory_added();
			std::get<cam::transport::DirectoryEvent>(l_event.m_payload).m_agent_id = "a/b";
			CHECK(l_refusal(l_event, MAX_BYTES) == "invalid directory event");
			l_event.m_payload = std::monostate{};
			CHECK(l_refusal(l_event, MAX_BYTES) == "directory event without payload");
		}
	}

	TEST_CASE("every codec refuses a queued offer and an invalid queued envelope") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			const auto l_codec = cam::transport::make_codec(l_name);
			const auto l_refusal = [&l_codec](const cam::transport::Envelope& p_queued) {
				cam::transport::Envelope l_offer = agent_offer_with_queue();
				std::get<cam::transport::AgentTransfer>(l_offer.m_payload).m_queue = {p_queued};
				const auto l_result = l_codec->decode(encode(*l_codec, l_offer), MAX_BYTES);
				return l_result ? std::string("accepted") : l_result.error().m_message;
			};
			CHECK(l_refusal(message_by_id()) == "accepted");
			CHECK(l_refusal(agent_offer_with_queue()) == "invalid queued envelope: nested agent transfer");
			cam::transport::Envelope l_invalid = message_by_id();
			l_invalid.m_sender_agent = "a/b";
			CHECK(l_refusal(l_invalid) == "invalid queued envelope: invalid sender agent");
		}
	}

	TEST_CASE("compact: a list longer than the protocol allows is refused by its count, before its items are read") {
		const cam::transport::CompactCodec l_codec;
		for (const auto& [l_envelope, l_reason]:
			 {std::pair{agent_offer_with_queue(), "too many queued envelopes"},
			  std::pair{agent_commit_with_positions(), "too many delivered positions"},
			  std::pair{presence_online(), "too many agents in presence"}}) {
			CAPTURE(l_reason);
			const auto l_good = encode(l_codec, l_envelope);
			// Each four bytes in turn hold a huge number: those of the count are refused by name, wherever they are
			bool l_refused_count = false;
			for (std::size_t i = cam::transport::ENVELOPE_HEADER_SIZE; i + 4 <= l_good.size(); i++) {
				auto l_bytes = l_good;
				std::fill_n(l_bytes.begin() + static_cast<std::ptrdiff_t>(i), 4, std::uint8_t{0x7F});
				const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
				l_refused_count = l_refused_count || (!l_result && l_result.error().m_message == l_reason);
			}
			CHECK(l_refused_count);
		}
	}

	TEST_CASE("json: a payload that has not the form of the protocol is refused with its reason") {
		const cam::transport::JsonCodec l_codec;
		const auto l_refusal = [&l_codec](const cam::transport::Envelope& p_envelope, const std::string& p_path,
										  const cam::json& p_value) {
			auto l_bytes = encode(l_codec, p_envelope);
			const auto l_body = l_bytes.begin() + cam::transport::ENVELOPE_HEADER_SIZE;
			cam::json l_json = cam::json::parse(l_body, l_bytes.end());
			l_json[cam::json::json_pointer(p_path)] = p_value;
			const std::string l_text = l_json.dump();
			l_bytes.erase(l_body, l_bytes.end());
			l_bytes.insert(l_bytes.end(), l_text.begin(), l_text.end());
			const auto l_result = l_codec.decode(l_bytes, MAX_BYTES);
			return l_result ? std::string("accepted") : l_result.error().m_message;
		};
		const cam::json l_long = std::vector<int>(cam::transport::ENVELOPE_MAX_LIST_ITEMS + 1, 0);
		const auto l_offer = agent_offer_with_queue();
		const auto l_commit = agent_commit_with_positions();
		const auto l_presence = presence_online();
		CHECK(l_refusal(l_offer, "", 5) == "envelope is not a JSON object");
		CHECK(l_refusal(text_message(), "/content_text", 5) == "content_text is not a string");
		CHECK(l_refusal(l_offer, "/transfer/queue", 5) == "queue is not an array");
		CHECK(l_refusal(l_offer, "/transfer/queue", l_long) == "too many queued envelopes");
		CHECK(l_refusal(l_offer, "/transfer/queue/0", 5) == "invalid queued envelope: envelope is not a JSON object");
		CHECK(l_refusal(l_commit, "/control/delivered", 5) == "delivered is not an array");
		CHECK(l_refusal(l_commit, "/control/delivered", l_long) == "too many delivered positions");
		CHECK(l_refusal(l_commit, "/control/delivered/0", 5) == "delivered position is not an object");
		CHECK(l_refusal(l_presence, "/presence/agents", 5) == "agents is not an array");
		CHECK(l_refusal(l_presence, "/presence/agents", l_long) == "too many agents in presence");
		CHECK(l_refusal(l_presence, "/presence/agents/0", 5) == "agent entry is not an object");
	}

	TEST_CASE("each error code has its words") {
		using cam::transport::ErrorCode;
		const std::vector<std::pair<ErrorCode, std::string>> l_words{
			{ErrorCode::None, "none"},
			{ErrorCode::NotConnected, "not connected"},
			{ErrorCode::AlreadyConnected, "already connected"},
			{ErrorCode::NotAttached, "not attached"},
			{ErrorCode::UnknownDestination, "unknown destination"},
			{ErrorCode::TooLarge, "too large"},
			{ErrorCode::OutboxFull, "outbox full"},
			{ErrorCode::InboxFull, "inbox full"},
			{ErrorCode::InvalidTarget, "invalid target"},
			{ErrorCode::InvalidEnvelope, "invalid envelope"},
			{ErrorCode::UnsupportedCodec, "unsupported codec"},
			{ErrorCode::UnsupportedVersion, "unsupported version"},
			{ErrorCode::Timeout, "timeout"},
			{ErrorCode::TransportFailure, "transport failure"},
			{ErrorCode::UnknownAgentType, "unknown agent type"},
			{ErrorCode::InvalidConfiguration, "invalid configuration"},
			{ErrorCode::NotSupported, "not supported"},
			{ErrorCode::InTransit, "agent in transit"},
			{ErrorCode::Cancelled, "cancelled"},
			{ErrorCode::AlreadyExists, "already exists"},
		};
		for (std::size_t i = 0; i < l_words.size(); i++) {
			CHECK(static_cast<std::size_t>(l_words[i].first) == i);  // none left out
			CHECK(to_string(l_words[i].first) == l_words[i].second);
		}
		CHECK(to_string(static_cast<ErrorCode>(l_words.size())) == std::string("unknown"));
	}

	TEST_CASE("identifiers and keys") {
		CHECK(cam::transport::is_valid_namespace("default"));
		CHECK(cam::transport::is_valid_namespace("lab-1"));
		CHECK_FALSE(cam::transport::is_valid_namespace(""));
		CHECK_FALSE(cam::transport::is_valid_namespace("Lab"));
		CHECK_FALSE(cam::transport::is_valid_namespace("a/b"));
		CHECK_FALSE(cam::transport::is_valid_namespace(std::string(33, 'a')));
		CHECK(cam::transport::is_valid_identifier(ENV_A));
		CHECK(cam::transport::is_valid_identifier("ext"));
		CHECK_FALSE(cam::transport::is_valid_identifier(""));
		CHECK_FALSE(cam::transport::is_valid_identifier("a b"));
		CHECK_FALSE(cam::transport::is_valid_identifier("a+b"));
		CHECK_FALSE(cam::transport::is_valid_identifier("a#b"));
		CHECK_FALSE(cam::transport::is_valid_identifier("a*b"));
		CHECK(cam::transport::is_canonical_uuid(ENV_A));
		CHECK_FALSE(cam::transport::is_canonical_uuid("0f3c9d6e1a2b4c3d8e9fa0b1c2d3e4f5"));

		const cam::transport::Address l_in{cam::transport::AddressKind::EnvIn, "lab-1", ENV_B};
		CHECK(l_in.to_key() == "cam/v1/lab-1/env/" + ENV_B + "/in");
		CHECK(cam::transport::Address{cam::transport::AddressKind::EnvAgent, "default", ENV_B}.to_key() ==
			  "cam/v1/default/env/" + ENV_B + "/agent");
		CHECK(cam::transport::Address{cam::transport::AddressKind::EnvQuery, "default", ENV_B}.to_key() ==
			  "cam/v1/default/env/" + ENV_B + "/query");
		CHECK(cam::transport::Address{cam::transport::AddressKind::EnvPresence, "default", ENV_B}.to_key() ==
			  "cam/v1/default/env/" + ENV_B + "/presence");
		CHECK(cam::transport::Address{cam::transport::AddressKind::AllIn, "default", ""}.to_key() ==
			  "cam/v1/default/all/in");
		CHECK(cam::transport::Address{cam::transport::AddressKind::NodePresence, "default", NODE}.to_key() ==
			  "cam/v1/default/node/" + NODE + "/presence");
		for (const cam::transport::AddressKind l_kind:
			 {cam::transport::AddressKind::EnvIn, cam::transport::AddressKind::EnvAgent,
			  cam::transport::AddressKind::EnvQuery, cam::transport::AddressKind::EnvPresence,
			  cam::transport::AddressKind::AllIn, cam::transport::AddressKind::NodePresence}) {
			const cam::transport::Address l_address{
				l_kind, "lab-1", l_kind == cam::transport::AddressKind::AllIn ? std::string() : ENV_A};
			const auto l_parsed = cam::transport::Address::parse(l_address.to_key());
			REQUIRE(l_parsed);
			CHECK(*l_parsed == l_address);
		}
		CHECK_FALSE(cam::transport::Address::parse("cam/v2/default/all/in"));
		CHECK_FALSE(cam::transport::Address::parse("cam/v1/default/env/x"));
		CHECK_FALSE(cam::transport::Address::parse("cam/v1/default/env/x/other"));
		CHECK_FALSE(cam::transport::Address::parse("cam/v1/Default/all/in"));
		CHECK_FALSE(cam::transport::Address::parse(""));
	}
}
