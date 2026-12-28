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

// Endpoint tests without any environment: sequences, deduplication, bounded reordering, epochs,
// overflows, decoding at the turn boundary, directory and presence tables, counters.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include <CPPActressMAS/transport/codec/CompactCodec.h>
#include <CPPActressMAS/transport/codec/ProtobufCodec.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>
#include <CPPActressMAS/transport/network/PresenceCache.h>

#include "wait_until.hpp"

namespace {


	const std::string ME = "aaaaaaaa-0000-4000-8000-000000000001";
	const std::string PEER = "bbbbbbbb-0000-4000-8000-000000000002";
	const std::string OTHER = "cccccccc-0000-4000-8000-000000000003";
	const std::string NODE = "dddddddd-0000-4000-8000-000000000004";

	// A message from PEER to ME on the unicast stream, with a given epoch and sequence.
	cam::transport::Envelope message(const std::uint32_t p_epoch, const std::uint64_t p_sequence,
									 const std::string& p_sender = PEER) {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::Message;
		l_envelope.m_sender_environment = p_sender;
		l_envelope.m_epoch = p_epoch;
		l_envelope.m_stream_kind = cam::transport::StreamKind::In;
		l_envelope.m_stream_target = ME;
		l_envelope.m_sequence = p_sequence;
		l_envelope.m_sender_agent = "sender";
		l_envelope.m_target_kind = cam::transport::TargetKind::Id;
		l_envelope.m_target_id = "receiver";
		l_envelope.m_content_encoding = cam::ContentEncoding::Raw;
		l_envelope.m_content = {static_cast<std::uint8_t>(p_sequence)};
		return l_envelope;
	}

	cam::transport::Envelope presence(const std::string& p_environment, const bool p_online,
									  const std::uint64_t p_sequence) {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::Presence;
		l_envelope.m_sender_environment = p_environment;
		l_envelope.m_epoch = 1;
		l_envelope.m_stream_kind = cam::transport::StreamKind::Presence;
		l_envelope.m_stream_target = p_environment;
		l_envelope.m_sequence = p_sequence;
		cam::transport::Presence l_presence;
		l_presence.m_node_id = NODE;
		l_presence.m_environment_id = p_environment;
		l_presence.m_environment_name = "peer";
		l_presence.m_namespace = "default";
		l_presence.m_online = p_online;
		l_presence.m_agents = {{"agent-x", "x"}};
		l_envelope.m_payload = std::move(l_presence);
		return l_envelope;
	}

	// A directory event of PEER on its presence stream: the agent joins it, or leaves it.
	cam::transport::Envelope
	directory(const std::string& p_agent, const std::uint64_t p_sequence,
			  const cam::transport::DirectoryEventKind p_kind = cam::transport::DirectoryEventKind::AgentAdded) {
		cam::transport::Envelope l_envelope;
		l_envelope.m_kind = cam::transport::EnvelopeKind::Directory;
		l_envelope.m_sender_environment = PEER;
		l_envelope.m_epoch = 1;
		l_envelope.m_stream_kind = cam::transport::StreamKind::Presence;
		l_envelope.m_stream_target = PEER;
		l_envelope.m_sequence = p_sequence;
		cam::transport::DirectoryEvent l_event;
		l_event.m_event = p_kind;
		l_event.m_agent_id = "agent-" + p_agent;
		l_event.m_agent_name = p_agent;
		l_event.m_environment_id = PEER;
		l_envelope.m_payload = std::move(l_event);
		return l_envelope;
	}

	using Agents = std::vector<std::pair<std::string, std::string>>;

	cam::transport::Address in_address(const std::string& p_target = ME) {
		return cam::transport::Address{cam::transport::AddressKind::EnvIn, "default", p_target};
	}

	std::vector<std::uint64_t> sequences(const std::vector<cam::transport::Envelope>& p_envelopes) {
		std::vector<std::uint64_t> l_result;
		for (const auto& l_envelope: p_envelopes) {
			l_result.push_back(l_envelope.m_sequence);
		}
		return l_result;
	}

	std::shared_ptr<cam::transport::LoopbackTransport> open_loopback(cam::transport::LoopbackOptions p_options = {}) {
		auto l_transport = std::make_shared<cam::transport::LoopbackTransport>(cam::transport::TransportConfig{},
																			   std::move(p_options));
		REQUIRE(l_transport->open());
		return l_transport;
	}

} // namespace

TEST_SUITE("endpoint") {

	TEST_CASE("sending: not attached, sequences per destination key, stamping") {
		cam::transport::Endpoint l_sender(PEER, cam::EndpointConfig{.m_name = "peer"});
		CHECK_FALSE(l_sender.is_attached());
		CHECK(l_sender.ns() == "default");

		cam::transport::Envelope l_envelope = l_sender.make_envelope(cam::transport::EnvelopeKind::Message);
		CHECK(l_envelope.m_sender_environment == PEER);
		CHECK(l_envelope.m_epoch == l_sender.epoch());
		CHECK(l_sender.epoch() != 0);

		const auto l_result = l_sender.enqueue(in_address(), std::move(l_envelope));
		REQUIRE_FALSE(l_result);
		CHECK(l_result.error().m_code == cam::ErrorCode::NotAttached);

		auto l_transport = open_loopback();
		cam::transport::Endpoint l_receiver(ME, cam::EndpointConfig{.m_name = "me"});
		REQUIRE(l_receiver.attach(l_transport));
		REQUIRE(l_sender.attach(l_transport));
		CHECK(l_sender.is_attached());

		for (int i = 0; i < 3; i++) {
			cam::transport::Envelope l_message = message(0, 0);
			l_message.m_sender_environment = "overwritten";
			REQUIRE(l_sender.enqueue(in_address(), std::move(l_message)));
		}
		cam::transport::Envelope l_other = message(0, 0);
		REQUIRE(l_sender.enqueue(in_address(OTHER), std::move(l_other)));  // another key: its own sequence
		CHECK(l_sender.flush_outbox().empty());
		CHECK(l_sender.statistics().m_sent == 4);

		const auto l_received = l_receiver.drain();
		REQUIRE(l_received.size() == 3);
		CHECK(sequences(l_received) == std::vector<std::uint64_t>{1, 2, 3});
		for (const auto& l_message: l_received) {
			CHECK(l_message.m_sender_environment == PEER);
			CHECK(l_message.m_epoch == l_sender.epoch());
			CHECK(l_message.m_stream_kind == cam::transport::StreamKind::In);
			CHECK(l_message.m_stream_target == ME);
		}
		CHECK(l_receiver.statistics().m_received == 3);
		CHECK(l_receiver.statistics().m_delivered == 3);
		REQUIRE(l_sender.detach());
		REQUIRE(l_receiver.detach());
		CHECK_FALSE(l_sender.detach());
	}

	TEST_CASE("sending: outbox bounded") {
		auto l_transport = open_loopback();
		cam::transport::Endpoint l_sender(PEER, cam::EndpointConfig{.m_outbox_capacity = 2});
		REQUIRE(l_sender.attach(l_transport));
		REQUIRE(l_sender.enqueue(in_address(), message(0, 0)));
		REQUIRE(l_sender.enqueue(in_address(), message(0, 0)));
		const auto l_third = l_sender.enqueue(in_address(), message(0, 0));
		REQUIRE_FALSE(l_third);
		CHECK(l_third.error().m_code == cam::ErrorCode::OutboxFull);
		CHECK(l_sender.statistics().m_outbox_overflow == 1);
		REQUIRE(l_sender.detach());
	}

	TEST_CASE("sending: a content larger than an envelope is refused, and the next one takes its number") {
		auto l_transport = open_loopback();
		cam::transport::Endpoint l_sender(PEER, cam::EndpointConfig{.m_name = "peer"});
		cam::transport::Endpoint l_receiver(ME, cam::EndpointConfig{.m_name = "me"});
		REQUIRE(l_sender.attach(l_transport));
		REQUIRE(l_receiver.attach(l_transport));
		cam::transport::Envelope l_large = message(0, 0);
		l_large.m_content.resize(l_transport->config().m_max_envelope_bytes);
		const auto l_refused = l_sender.enqueue(in_address(), std::move(l_large));
		REQUIRE_FALSE(l_refused);
		CHECK(l_refused.error().m_code == cam::ErrorCode::TooLarge);
		REQUIRE(l_sender.enqueue(in_address(), message(0, 0)));
		CHECK(l_sender.flush_outbox().empty());
		CHECK(sequences(l_receiver.drain()) == std::vector<std::uint64_t>{1});
		REQUIRE(l_sender.detach());
		REQUIRE(l_receiver.detach());
	}

	TEST_CASE("sending: what a bounded flush leaves goes with the next ones, and a later envelope too") {
		auto l_transport = open_loopback();
		cam::transport::Endpoint l_receiver(ME, cam::EndpointConfig{});
		cam::transport::Endpoint l_sender(PEER, cam::EndpointConfig{.m_flush_max_messages = 2});
		REQUIRE(l_receiver.attach(l_transport));
		REQUIRE(l_sender.attach(l_transport));
		for (int i = 0; i < 3; i++) {
			REQUIRE(l_sender.enqueue(in_address(), message(0, 0)));
		}
		CHECK(l_sender.flush_outbox().empty());
		CHECK(l_receiver.drain().size() == 2);
		CHECK(l_sender.flush_outbox().empty());
		CHECK(l_receiver.drain().size() == 1);
		CHECK(l_sender.flush_outbox().empty());  // nothing left
		CHECK(l_receiver.drain().empty());
		REQUIRE(l_sender.enqueue(in_address(), message(0, 0)));
		CHECK(l_sender.flush_outbox().empty());
		CHECK(l_receiver.drain().size() == 1);
		REQUIRE(l_sender.detach());
		REQUIRE(l_receiver.detach());
	}

	TEST_CASE("sending: an endpoint destroyed while attached leaves its transport") {
		// Before, the transport kept a pointer to the destroyed endpoint and wrote in its freed inbox
		auto l_transport = open_loopback();
		cam::transport::Endpoint l_sender(PEER, cam::EndpointConfig{.m_name = "peer"});
		REQUIRE(l_sender.attach(l_transport));
		auto l_gone = std::make_unique<cam::transport::Endpoint>(ME, cam::EndpointConfig{.m_name = "me"});
		REQUIRE(l_gone->attach(l_transport));
		l_gone.reset();

		// The same environment comes back: it is attached once, and gets each message once
		cam::transport::Endpoint l_back(ME, cam::EndpointConfig{.m_name = "me"});
		REQUIRE(l_back.attach(l_transport));
		REQUIRE(l_sender.enqueue(in_address(), message(0, 0)));
		CHECK(l_sender.flush_outbox().empty());
		const auto l_received = l_back.drain();
		REQUIRE(l_received.size() == 1);
		CHECK(l_received.front().m_sender_environment == PEER);
		REQUIRE(l_back.detach());
		REQUIRE(l_sender.detach());
	}

	TEST_CASE("receiving: in order, reordered within the window, duplicates") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});

		SUBCASE("in order") {
			for (std::uint64_t i = 1; i <= 3; i++) {
				CHECK(l_endpoint.deliver(in_address(), message(1, i)));
			}
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1, 2, 3});
			CHECK(l_endpoint.statistics().m_duplicates == 0);
			CHECK(l_endpoint.statistics().m_lost == 0);
		}
		SUBCASE("reordered") {
			l_endpoint.deliver(in_address(), message(1, 1));
			l_endpoint.deliver(in_address(), message(1, 3));
			l_endpoint.deliver(in_address(), message(1, 2));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1, 2, 3});
			CHECK(l_endpoint.statistics().m_lost == 0);
		}
		SUBCASE("duplicates in the same drain and later") {
			l_endpoint.deliver(in_address(), message(1, 1));
			l_endpoint.deliver(in_address(), message(1, 1));
			l_endpoint.deliver(in_address(), message(1, 2));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1, 2});
			CHECK(l_endpoint.statistics().m_duplicates == 1);
			l_endpoint.deliver(in_address(), message(1, 1));
			CHECK(l_endpoint.drain().empty());
			CHECK(l_endpoint.statistics().m_duplicates == 2);
		}
		SUBCASE("the first sequence seen starts the flow") {
			l_endpoint.deliver(in_address(), message(1, 50));
			l_endpoint.deliver(in_address(), message(1, 51));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{50, 51});
		}
	}

	TEST_CASE("receiving: a gap is released after the configured turns and counted as lost") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{.m_reorder_turns = 2});
		l_endpoint.deliver(in_address(), message(1, 1));
		l_endpoint.deliver(in_address(), message(1, 3));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1});
		CHECK(l_endpoint.drain().empty());
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{3});
		CHECK(l_endpoint.statistics().m_lost == 1);
		// The flow continues from there.
		l_endpoint.deliver(in_address(), message(1, 4));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{4});
		// A late arrival of the lost one is delivered once, out of order, and never twice.
		l_endpoint.deliver(in_address(), message(1, 2));
		l_endpoint.deliver(in_address(), message(1, 2));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{2});
		// Out of order: 3 released ahead of the missing 2, then 2 arriving after 3 and 4.
		CHECK(l_endpoint.statistics().m_out_of_order == 2);
		CHECK(l_endpoint.statistics().m_duplicates == 1);
	}

	TEST_CASE("receiving: a presence closes the gap before it, without a loss") {
		// A newcomer starts the stream of PEER at the presence its broker retained; the fresh one comes after events
		// it never saw, and holds the whole environment: nothing is missing in between
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{.m_reorder_turns = 2});
		const cam::transport::Address l_stream{cam::transport::AddressKind::EnvPresence, "default", PEER};
		l_endpoint.deliver(l_stream, presence(PEER, true, 5));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{5});

		SUBCASE("delivered at once, the stream continuing after it") {
			l_endpoint.deliver(l_stream, presence(PEER, true, 9));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{9});
			l_endpoint.deliver(l_stream, directory("y", 10));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{10});
			CHECK(l_endpoint.statistics().m_lost == 0);
		}
		SUBCASE("the events held before it come first") {
			l_endpoint.deliver(l_stream, directory("y", 7));
			l_endpoint.deliver(l_stream, presence(PEER, true, 9));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{7, 9});
			CHECK(l_endpoint.statistics().m_lost == 0);
		}
		SUBCASE("a gap between events alone is still a loss") {
			l_endpoint.deliver(l_stream, directory("y", 7));
			CHECK(l_endpoint.drain().empty());
			CHECK(l_endpoint.drain().empty());
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{7});
			CHECK(l_endpoint.statistics().m_lost == 1);
		}
	}

	TEST_CASE("receiving: a presence older than the one delivered is dropped") {
		// A presence retained, read after the fresh one reached the newcomer: the older state never replaces the newer
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		const cam::transport::Address l_stream{cam::transport::AddressKind::EnvPresence, "default", PEER};
		l_endpoint.deliver(l_stream, presence(PEER, true, 9));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{9});
		l_endpoint.deliver(l_stream, presence(PEER, true, 5));
		CHECK(l_endpoint.drain().empty());
		CHECK(l_endpoint.statistics().m_duplicates == 1);
		CHECK(l_endpoint.statistics().m_out_of_order == 0);
	}

	TEST_CASE("receiving: a presence replaces the directory event of its number, which it holds already") {
		// An agent joins PEER while a newcomer attaches: the event reaches the newcomer first, then the presence its
		// transport kept, which took the agent and the number of the event
		const auto l_kinds = [](const std::vector<cam::transport::Envelope>& p_envelopes) {
			std::vector<cam::transport::EnvelopeKind> l_result;
			for (const auto& l_envelope: p_envelopes) {
				l_result.push_back(l_envelope.m_kind);
			}
			return l_result;
		};
		using Kinds = std::vector<cam::transport::EnvelopeKind>;
		using cam::transport::EnvelopeKind;
		const auto l_stream = cam::transport::Address{cam::transport::AddressKind::EnvPresence, "default", PEER};
		cam::transport::Endpoint l_endpoint(ME, {});
		SUBCASE("both read at once: the presence alone") {
			l_endpoint.deliver(l_stream, directory("a", 2));
			l_endpoint.deliver(l_stream, presence(PEER, true, 2));
			CHECK(l_kinds(l_endpoint.drain()) == Kinds{EnvelopeKind::Presence});
			CHECK(l_endpoint.statistics().m_duplicates == 1);
		}
		SUBCASE("the event read before: the presence once, then the stream goes on") {
			l_endpoint.deliver(l_stream, directory("a", 2));
			CHECK(l_kinds(l_endpoint.drain()) == Kinds{EnvelopeKind::Directory});
			l_endpoint.deliver(l_stream, presence(PEER, true, 2));
			CHECK(l_kinds(l_endpoint.drain()) == Kinds{EnvelopeKind::Presence});
			l_endpoint.deliver(l_stream, presence(PEER, true, 2));
			l_endpoint.deliver(l_stream, directory("a", 2));
			CHECK(l_endpoint.drain().empty());
			CHECK(l_endpoint.statistics().m_duplicates == 2);
			l_endpoint.deliver(l_stream, directory("b", 3));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{3});
		}
		SUBCASE("a later event read before: the presence is outdated") {
			l_endpoint.deliver(l_stream, directory("a", 2));
			l_endpoint.deliver(l_stream, directory("b", 3));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{2, 3});
			l_endpoint.deliver(l_stream, presence(PEER, true, 2));
			CHECK(l_endpoint.drain().empty());
			CHECK(l_endpoint.statistics().m_duplicates == 1);
		}
		SUBCASE("the event waits behind a gap: the presence closes it") {
			l_endpoint.deliver(l_stream, presence(PEER, true, 1));
			CHECK(l_endpoint.drain().size() == 1);
			l_endpoint.deliver(l_stream, directory("b", 3));
			CHECK(l_endpoint.drain().empty());
			l_endpoint.deliver(l_stream, presence(PEER, true, 3));
			CHECK(l_kinds(l_endpoint.drain()) == Kinds{EnvelopeKind::Presence});
			CHECK(l_endpoint.statistics().m_lost == 0);
		}
	}

	TEST_CASE("receiving: the reorder buffer is bounded") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{.m_reorder_capacity = 2});
		l_endpoint.deliver(in_address(), message(1, 1));
		l_endpoint.deliver(in_address(), message(1, 3));
		l_endpoint.deliver(in_address(), message(1, 4));
		l_endpoint.deliver(in_address(), message(1, 5));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1, 3, 4, 5});
		CHECK(l_endpoint.statistics().m_lost == 1);
	}

	TEST_CASE("receiving: a flow under way keeps its bound, and a copy of a message that waits is dropped") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{.m_reorder_capacity = 2});
		l_endpoint.deliver(in_address(), message(1, 1));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1});
		l_endpoint.deliver(in_address(), message(1, 3));
		l_endpoint.deliver(in_address(), message(1, 3));
		CHECK(l_endpoint.drain().empty());
		CHECK(l_endpoint.statistics().m_duplicates == 1);
		l_endpoint.deliver(in_address(), message(1, 4));
		l_endpoint.deliver(in_address(), message(1, 5));
		CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{3, 4, 5});
		CHECK(l_endpoint.statistics().m_lost == 1);
	}

	TEST_CASE("receiving: epochs are separate flows, echoes are dropped") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		l_endpoint.deliver(in_address(), message(1, 5));
		l_endpoint.deliver(in_address(), message(2, 1));
		l_endpoint.deliver(in_address(), message(1, 6, ME));  // from myself
		auto l_sequences = sequences(l_endpoint.drain());
		std::sort(l_sequences.begin(), l_sequences.end());  // no order between flows
		CHECK(l_sequences == std::vector<std::uint64_t>{1, 5});
		CHECK(l_endpoint.statistics().m_echo == 1);
	}

	TEST_CASE("receiving: inbox bounded, invalid envelopes rejected") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{.m_inbox_capacity = 2});
		CHECK(l_endpoint.deliver(in_address(), message(1, 1)));
		CHECK(l_endpoint.deliver(in_address(), message(1, 2)));
		CHECK_FALSE(l_endpoint.deliver(in_address(), message(1, 3)));
		CHECK(l_endpoint.drain().size() == 2);
		CHECK(l_endpoint.statistics().m_inbox_overflow == 1);

		cam::transport::Envelope l_bad = message(1, 3);
		l_bad.m_sender_environment.clear();
		CHECK(l_endpoint.deliver(in_address(), std::move(l_bad)));
		CHECK(l_endpoint.drain().empty());
		CHECK(l_endpoint.statistics().m_rejected == 1);
	}

	TEST_CASE("receiving: bytes are decoded with the transport codec at the turn boundary") {
		const cam::transport::ProtobufCodec l_codec;  // the default codec of a transport
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		auto l_encoded = l_codec.encode(message(1, 1));
		REQUIRE(l_encoded);

		SUBCASE("without a transport, bytes cannot be decoded") {
			std::vector<std::uint8_t> l_copy = l_encoded.value();
			CHECK(l_endpoint.deliver(in_address(), std::move(l_copy)));
			CHECK(l_endpoint.drain().empty());
			CHECK(l_endpoint.statistics().m_rejected == 1);
		}
		SUBCASE("with a transport") {
			auto l_transport = open_loopback();
			REQUIRE(l_endpoint.attach(l_transport));
			std::vector<std::uint8_t> l_copy = l_encoded.value();
			CHECK(l_endpoint.deliver(in_address(), std::move(l_copy)));
			CHECK(l_endpoint.deliver(in_address(), std::vector<std::uint8_t>{1, 2, 3}));
			CHECK(sequences(l_endpoint.drain()) == std::vector<std::uint64_t>{1});
			CHECK(l_endpoint.statistics().m_rejected == 1);
			REQUIRE(l_endpoint.detach());
		}
	}

	TEST_CASE("receiving: control and presence come before messages") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		l_endpoint.deliver(in_address(), message(1, 1));
		l_endpoint.deliver(cam::transport::Address{cam::transport::AddressKind::EnvPresence, "default", PEER},
						   presence(PEER, true, 1));
		const auto l_ready = l_endpoint.drain();
		REQUIRE(l_ready.size() == 2);
		CHECK(l_ready[0].m_kind == cam::transport::EnvelopeKind::Presence);
		CHECK(l_ready[1].m_kind == cam::transport::EnvelopeKind::Message);
	}

	TEST_CASE("receiving: an event and an envelope that wait together are both read, whichever is read first") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		CHECK(l_endpoint.take_events().empty());
		CHECK(l_endpoint.drain().empty());

		l_endpoint.push_event(cam::TransportEvent::Reconnected);
		REQUIRE(l_endpoint.deliver(in_address(), message(1, 1)));
		CHECK(l_endpoint.take_events().size() == 1);
		CHECK(l_endpoint.drain().size() == 1);

		REQUIRE(l_endpoint.deliver(in_address(), message(1, 2)));
		l_endpoint.push_event(cam::TransportEvent::Reconnected);
		CHECK(l_endpoint.drain().size() == 1);
		CHECK(l_endpoint.take_events().size() == 1);

		CHECK(l_endpoint.take_events().empty());
		CHECK(l_endpoint.drain().empty());
	}

	TEST_CASE("directory and presence tables") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		CHECK(l_endpoint.is_alone());
		CHECK_FALSE(l_endpoint.locate_agent("a"));
		l_endpoint.set_agent_location("a", PEER);
		l_endpoint.set_agent_location("b", OTHER);
		CHECK(l_endpoint.locate_agent("a") == PEER);
		l_endpoint.remove_agent("a");
		CHECK_FALSE(l_endpoint.locate_agent("a"));

		const auto l_online = std::get<cam::transport::Presence>(presence(PEER, true, 1).m_payload);
		l_endpoint.update_environment(l_online);
		CHECK(l_endpoint.knows_environment(PEER));
		CHECK(l_endpoint.locate_agent("agent-x") == PEER);
		const auto l_environments = l_endpoint.environments();
		REQUIRE(l_environments.size() == 1);
		CHECK_FALSE(l_endpoint.is_alone());
		CHECK(l_environments[0].m_id == PEER);
		CHECK(l_environments[0].m_name == "peer");
		CHECK(l_environments[0].m_node == NODE);
		CHECK(l_environments[0].m_online);

		const auto l_offline = std::get<cam::transport::Presence>(presence(PEER, false, 2).m_payload);
		l_endpoint.update_environment(l_offline);
		CHECK_FALSE(l_endpoint.knows_environment(PEER));
		CHECK_FALSE(l_endpoint.locate_agent("agent-x"));
		CHECK(l_endpoint.locate_agent("b") == OTHER);
		CHECK_FALSE(l_endpoint.environments()[0].m_online);
		CHECK_FALSE(l_endpoint.is_alone());  // still known, offline

		// An offline presence made by a transport (end of a liveliness) has no name: the known one stays
		l_endpoint.update_environment(l_online);
		auto l_nameless = std::get<cam::transport::Presence>(presence(PEER, false, 3).m_payload);
		l_nameless.m_environment_name.clear();
		l_endpoint.update_environment(l_nameless);
		CHECK_FALSE(l_endpoint.knows_environment(PEER));
		REQUIRE(l_endpoint.environments().size() == 1);
		CHECK(l_endpoint.environments()[0].m_name == "peer");

		CHECK_FALSE(l_endpoint.previous_host("a"));
		l_endpoint.set_previous_host("a", OTHER);
		CHECK(l_endpoint.previous_host("a") == OTHER);
	}

	TEST_CASE("a presence replaces the agents of its environment, and leaves those of the others") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		auto l_three = std::get<cam::transport::Presence>(presence(PEER, true, 1).m_payload);
		l_three.m_agents = {{"a", "a"}, {"b", "b"}, {"m", "m"}};
		l_endpoint.update_environment(l_three);
		REQUIRE(l_endpoint.locate_agent("b") == PEER);
		// The agent m moved to another environment, which said so on its own stream
		l_endpoint.set_agent_location("m", OTHER);
		// The next presence of the peer: b was removed meanwhile, m is gone
		auto l_one = std::get<cam::transport::Presence>(presence(PEER, true, 2).m_payload);
		l_one.m_agents = {{"a", "a"}};
		l_endpoint.update_environment(l_one);
		CHECK(l_endpoint.locate_agent("a") == PEER);
		CHECK_FALSE(l_endpoint.locate_agent("b"));
		CHECK(l_endpoint.locate_agent("m") == OTHER);
	}

	TEST_CASE("the presence tables keep the kind a member announced online, a client as well as an environment") {
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		CHECK(cam::EnvironmentInfo{}.m_kind == cam::PresenceKind::Environment);
		auto l_client = std::get<cam::transport::Presence>(presence(PEER, true, 1).m_payload);
		l_client.m_kind = cam::PresenceKind::Client;
		l_endpoint.update_environment(l_client);
		// Routed to as any member: what it announced (the adapters of a client) is located there
		CHECK(l_endpoint.knows_environment(PEER));
		CHECK(l_endpoint.locate_agent("agent-x") == PEER);
		REQUIRE(l_endpoint.environments().size() == 1);
		CHECK(l_endpoint.environments()[0].m_kind == cam::PresenceKind::Client);

		// An offline presence made by a transport (end of a liveliness) has no kind: the one announced online stays
		auto l_ended = std::get<cam::transport::Presence>(presence(PEER, false, 2).m_payload);
		l_ended.m_environment_name.clear();
		l_endpoint.update_environment(l_ended);
		CHECK_FALSE(l_endpoint.knows_environment(PEER));
		REQUIRE(l_endpoint.environments().size() == 1);
		CHECK(l_endpoint.environments()[0].m_kind == cam::PresenceKind::Client);

		// Back online as an environment: the kind follows
		l_endpoint.update_environment(std::get<cam::transport::Presence>(presence(PEER, true, 3).m_payload));
		CHECK(l_endpoint.environments()[0].m_kind == cam::PresenceKind::Environment);

		// A member first seen offline takes the kind it says
		auto l_first = std::get<cam::transport::Presence>(presence(OTHER, false, 1).m_payload);
		l_first.m_kind = cam::PresenceKind::Client;
		l_endpoint.update_environment(l_first);
		bool l_found = false;
		for (const auto& l_info: l_endpoint.environments()) {
			if (l_info.m_id == OTHER) {
				l_found = true;
				CHECK(l_info.m_kind == cam::PresenceKind::Client);
			}
		}
		CHECK(l_found);
	}

	TEST_CASE("loopback: namespace, capabilities, retained presence, injections") {
		SUBCASE("invalid namespace refused at open") {
			cam::transport::LoopbackTransport l_transport(cam::transport::TransportConfig{.m_namespace = "Bad Name"});
			const auto l_result = l_transport.open();
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::ErrorCode::InvalidConfiguration);
		}
		SUBCASE("attach needs an open transport; publish outside the namespace is refused") {
			auto l_transport = std::make_shared<cam::transport::LoopbackTransport>(
				cam::transport::TransportConfig{.m_namespace = "lab-1"});
			cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
			CHECK_FALSE(l_endpoint.attach(l_transport));
			REQUIRE(l_transport->open());
			REQUIRE(l_endpoint.attach(l_transport));
			CHECK(l_endpoint.ns() == "lab-1");
			CHECK(l_endpoint.address(cam::transport::AddressKind::AllIn).to_key() == "cam/v1/lab-1/all/in");
			const auto l_result = l_transport->publish(l_endpoint, in_address(PEER), message(1, 1));
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::ErrorCode::InvalidTarget);
			CHECK(l_transport->capabilities().m_pubsub);
			CHECK(l_transport->capabilities().m_retained_presence);
			CHECK(l_transport->codec()->name() == std::string("protobuf"));
			CHECK(cam::transport::is_canonical_uuid(l_transport->node_id()));
			REQUIRE(l_endpoint.detach());
		}
		SUBCASE("retained presence reaches a newcomer, offline presence clears it") {
			auto l_transport = open_loopback();
			cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{});
			REQUIRE(l_peer.attach(l_transport));
			REQUIRE(l_peer.enqueue(cam::transport::Address{cam::transport::AddressKind::EnvPresence, "default", PEER},
								   presence(PEER, true, 0)));
			CHECK(l_peer.flush_outbox().empty());

			cam::transport::Endpoint l_me(ME, cam::EndpointConfig{});
			REQUIRE(l_me.attach(l_transport));
			auto l_ready = l_me.drain();
			REQUIRE(l_ready.size() == 1);
			CHECK(l_ready[0].m_kind == cam::transport::EnvelopeKind::Presence);
			CHECK(std::get<cam::transport::Presence>(l_ready[0].m_payload).m_online);

			REQUIRE(l_peer.enqueue(cam::transport::Address{cam::transport::AddressKind::EnvPresence, "default", PEER},
								   presence(PEER, false, 0)));
			CHECK(l_peer.flush_outbox().empty());
			l_ready = l_me.drain();
			REQUIRE(l_ready.size() == 1);
			CHECK_FALSE(std::get<cam::transport::Presence>(l_ready[0].m_payload).m_online);

			cam::transport::Endpoint l_other(OTHER, cam::EndpointConfig{});
			REQUIRE(l_other.attach(l_transport));
			CHECK(l_other.drain().empty());
			REQUIRE(l_peer.detach());
			REQUIRE(l_me.detach());
			REQUIRE(l_other.detach());
		}
		SUBCASE("drop, duplicate, reorder and hold injections") {
			std::size_t l_published = 0;
			cam::transport::LoopbackOptions l_options;
			l_options.m_duplicate_every_n = 1;
			l_options.m_hold_if = [](const cam::transport::Envelope& p_envelope) { return p_envelope.m_sequence == 2; };
			auto l_transport = open_loopback(l_options);
			cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{});
			cam::transport::Endpoint l_me(ME, cam::EndpointConfig{});
			REQUIRE(l_peer.attach(l_transport));
			REQUIRE(l_me.attach(l_transport));
			for (int i = 0; i < 3; i++) {
				REQUIRE(l_peer.enqueue(in_address(), message(0, 0)));
			}
			CHECK(l_peer.flush_outbox().empty());
			l_published = l_transport->published();
			CHECK(l_published == 3);
			CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{1});  // 3 waits for 2, duplicates dropped
			CHECK(l_me.statistics().m_duplicates == 2);
			CHECK(l_transport->release_held() == 1);
			CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{2, 3});
			CHECK(l_me.statistics().m_lost == 0);
			REQUIRE(l_peer.detach());
			REQUIRE(l_me.detach());
		}
		SUBCASE("reverse order within a window is repaired") {
			cam::transport::LoopbackOptions l_options;
			l_options.m_reorder_window = 3;
			auto l_transport = open_loopback(l_options);
			cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{});
			cam::transport::Endpoint l_me(ME, cam::EndpointConfig{});
			REQUIRE(l_peer.attach(l_transport));
			REQUIRE(l_me.attach(l_transport));
			for (int i = 0; i < 3; i++) {
				REQUIRE(l_peer.enqueue(in_address(), message(0, 0)));
			}
			CHECK(l_peer.flush_outbox().empty());
			CHECK_FALSE(l_transport->capabilities().m_ordered_per_sender);
			CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{1, 2, 3});
			REQUIRE(l_peer.detach());
			REQUIRE(l_me.detach());
		}
		SUBCASE("one publication out of so many is dropped") {
			cam::transport::LoopbackOptions l_options;
			l_options.m_drop_every_n = 2;
			auto l_transport = open_loopback(l_options);
			cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{});
			cam::transport::Endpoint l_me(ME, cam::EndpointConfig{.m_reorder_turns = 0});
			REQUIRE(l_peer.attach(l_transport));
			REQUIRE(l_me.attach(l_transport));
			for (int i = 0; i < 5; i++) {
				REQUIRE(l_peer.enqueue(in_address(), message(0, 0)));
			}
			CHECK(l_peer.flush_outbox().empty());
			CHECK(l_transport->dropped() == 2);
			CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{1, 3});
			CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{5});  // one gap given up at each turn
			CHECK(l_me.statistics().m_lost == 2);
			REQUIRE(l_peer.detach());
			REQUIRE(l_me.detach());
		}
		SUBCASE("drops are counted by the transport and seen as losses by the receiver") {
			cam::transport::LoopbackOptions l_options;
			l_options.m_drop_if = [](const cam::transport::Envelope& p_envelope) { return p_envelope.m_sequence == 1; };
			auto l_transport = open_loopback(l_options);
			cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{.m_reorder_turns = 1});
			cam::transport::Endpoint l_me(ME, cam::EndpointConfig{.m_reorder_turns = 1});
			REQUIRE(l_peer.attach(l_transport));
			REQUIRE(l_me.attach(l_transport));
			REQUIRE(l_peer.enqueue(in_address(), message(0, 0)));
			REQUIRE(l_peer.enqueue(in_address(), message(0, 0)));
			CHECK(l_peer.flush_outbox().empty());
			CHECK(l_transport->dropped() == 1);
			CHECK_FALSE(l_transport->capabilities().m_at_least_once);
			// The receiver never saw 1: its flow starts at 2, nothing is lost from its point of view.
			CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{2});
			CHECK(l_me.statistics().m_lost == 0);
			REQUIRE(l_peer.detach());
			REQUIRE(l_me.detach());
		}
	}

	TEST_CASE(
		"a newcomer is given the presence with the directory events since, and continues the stream from the last") {
		// PEER announces itself with agent x, then adds y: the presence kept for a newcomer has y and the number of its
		// event, so the next event follows without a gap, neither lost nor held
		auto l_transport = open_loopback();
		const cam::transport::Address l_stream{cam::transport::AddressKind::EnvPresence, "default", PEER};
		cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{});
		REQUIRE(l_peer.attach(l_transport));
		REQUIRE(l_peer.enqueue(l_stream, presence(PEER, true, 0)));
		REQUIRE(l_peer.enqueue(l_stream, directory("y", 0)));
		CHECK(l_peer.flush_outbox().empty());

		cam::transport::Endpoint l_me(ME, cam::EndpointConfig{.m_reorder_turns = 1});
		REQUIRE(l_me.attach(l_transport));
		auto l_ready = l_me.drain();
		REQUIRE(l_ready.size() == 1);
		CHECK(l_ready[0].m_sequence == 2);
		CHECK(std::get<cam::transport::Presence>(l_ready[0].m_payload).m_agents ==
			  Agents{{"agent-x", "x"}, {"agent-y", "y"}});

		REQUIRE(l_peer.enqueue(l_stream, directory("x", 0, cam::transport::DirectoryEventKind::AgentRemoved)));
		CHECK(l_peer.flush_outbox().empty());
		CHECK(sequences(l_me.drain()) == std::vector<std::uint64_t>{3});
		CHECK(l_me.drain().empty());
		CHECK(l_me.statistics().m_lost == 0);
		CHECK(l_me.statistics().m_out_of_order == 0);

		// A later newcomer: x gone
		cam::transport::Endpoint l_other(OTHER, cam::EndpointConfig{});
		REQUIRE(l_other.attach(l_transport));
		l_ready = l_other.drain();
		REQUIRE(l_ready.size() == 1);
		CHECK(l_ready[0].m_sequence == 3);
		CHECK(std::get<cam::transport::Presence>(l_ready[0].m_payload).m_agents == Agents{{"agent-y", "y"}});
		REQUIRE(l_peer.detach());
		REQUIRE(l_me.detach());
		REQUIRE(l_other.detach());
	}

	TEST_CASE("the presence kept by a network transport takes the agents and the number of the directory events") {
		cam::transport::PresenceCache l_cache;
		const cam::transport::Address l_stream{cam::transport::AddressKind::EnvPresence, "default", PEER};
		l_cache.remember(l_stream, presence(PEER, true, 1));
		l_cache.remember(l_stream, directory("y", 2));
		auto l_kept = l_cache.find(PEER);
		REQUIRE(l_kept);
		CHECK(l_kept->m_sequence == 2);
		CHECK(std::get<cam::transport::Presence>(l_kept->m_payload).m_agents ==
			  Agents{{"agent-x", "x"}, {"agent-y", "y"}});
		// An event older than the one kept, delivered late, never takes the number back
		l_cache.remember(l_stream, directory("z", 3));
		l_cache.remember(l_stream, directory("y", 1, cam::transport::DirectoryEventKind::AgentRemoved));
		l_kept = l_cache.find(PEER);
		REQUIRE(l_kept);
		CHECK(l_kept->m_sequence == 3);
	}

	TEST_CASE("the presences kept are given to who joins, but its own, and a forgotten one is given no more") {
		cam::transport::PresenceCache l_cache;
		for (const std::string& l_id: {PEER, ME}) {
			l_cache.remember({cam::transport::AddressKind::EnvPresence, "default", l_id}, presence(l_id, true, 1));
		}
		cam::transport::Endpoint l_me(ME, cam::EndpointConfig{});
		l_cache.replay(l_me);
		const auto l_given = l_me.drain();
		REQUIRE(l_given.size() == 1);
		CHECK(l_given[0].m_sender_environment == PEER);
		l_cache.forget(PEER);
		CHECK_FALSE(l_cache.find(PEER));
		CHECK(l_cache.find(ME));
		cam::transport::Endpoint l_late(ME, cam::EndpointConfig{});
		l_cache.replay(l_late);
		CHECK(l_late.drain().empty());
	}

	TEST_CASE("the environments of a transport: each one once, and what they need not send to the network") {
		cam::transport::EndpointRegistry l_registry;
		cam::transport::Endpoint l_me(ME, cam::EndpointConfig{});
		cam::transport::Endpoint l_peer(PEER, cam::EndpointConfig{});
		CHECK(l_registry.add(l_me));
		CHECK_FALSE(l_registry.add(l_me));
		CHECK(l_registry.add(l_peer));
		CHECK(l_registry.is_local(ME));
		CHECK_FALSE(l_registry.is_local(OTHER));
		std::vector<std::string> l_others;
		l_registry.for_each(&l_me, [&l_others](const cam::transport::Endpoint& p_endpoint) {
			l_others.push_back(p_endpoint.environment_id());
		});
		CHECK(l_others == std::vector<std::string>{PEER});
		std::string l_found;
		CHECK(l_registry.with(
			ME, [&l_found](const cam::transport::Endpoint& p_endpoint) { l_found = p_endpoint.environment_id(); }));
		CHECK(l_found == ME);
		CHECK_FALSE(l_registry.with(OTHER, [](const cam::transport::Endpoint&) {}));

		const auto l_here =
			l_registry.deliver_locally(&l_peer, {cam::transport::AddressKind::EnvIn, "default", ME}, message(1, 1));
		CHECK(l_here.m_target_is_local);
		CHECK_FALSE(l_here.m_needs_network);
		const auto l_elsewhere =
			l_registry.deliver_locally(&l_peer, {cam::transport::AddressKind::EnvIn, "default", OTHER}, message(1, 1));
		CHECK_FALSE(l_elsewhere.m_delivered_locally);
		CHECK(l_elsewhere.m_needs_network);
		CHECK(l_registry.deliver_locally(&l_peer, {cam::transport::AddressKind::AllIn, "default", {}}, message(1, 1))
				  .m_needs_network);
		CHECK(l_registry.remove(l_peer));
		CHECK_FALSE(l_registry.remove(l_peer));
		CHECK_FALSE(l_registry.is_local(PEER));
	}

	TEST_CASE("the kind of an address and the kind of its stream name each other") {
		using cam::transport::AddressKind;
		using cam::transport::StreamKind;
		for (const StreamKind l_kind:
			 {StreamKind::In, StreamKind::Agent, StreamKind::Query, StreamKind::Presence, StreamKind::All}) {
			CHECK(cam::transport::to_stream_kind(cam::transport::to_address_kind(l_kind)) == l_kind);
		}
		CHECK(cam::transport::to_stream_kind(AddressKind::NodePresence) == StreamKind::Presence);
	}

	TEST_CASE("a forwarded message comes from the environment of its first sender") {
		auto l_envelope = message(1, 1);
		CHECK(l_envelope.effective_sender_environment() == PEER);
		l_envelope.m_origin_environment = OTHER;
		CHECK(l_envelope.effective_sender_environment() == OTHER);
	}

	TEST_CASE("the presences kept follow the agents that come, leave, come back and move, in their order") {
		cam::transport::PresenceTable l_table;
		l_table.keep(PEER, presence(PEER, true, 1));
		l_table.keep(OTHER, presence(OTHER, true, 1));
		// The same events, folded one by one in the presences of a map
		std::map<std::string, cam::transport::Envelope> l_map{{PEER, presence(PEER, true, 1)},
															  {OTHER, presence(OTHER, true, 1)}};
		const auto l_fold = [&](const cam::transport::Envelope& p_event) {
			l_table.fold(p_event);
			cam::transport::fold_directory(l_map, p_event);
			for (const std::string& l_id: {PEER, OTHER}) {
				const auto l_kept = l_table.find(l_id);
				REQUIRE(l_kept);
				CHECK(l_kept->m_sequence == l_map[l_id].m_sequence);
				CHECK(std::get<cam::transport::Presence>(l_kept->m_payload).m_agents ==
					  std::get<cam::transport::Presence>(l_map[l_id].m_payload).m_agents);
			}
		};
		l_fold(directory("y", 2));
		l_fold(directory("z", 3));
		l_fold(directory("x", 4, cam::transport::DirectoryEventKind::AgentRemoved));
		l_fold(directory("y", 5));  // announced again: last
		l_fold(directory("absent", 6, cam::transport::DirectoryEventKind::AgentRemoved));
		cam::transport::Envelope l_move = directory("z", 7, cam::transport::DirectoryEventKind::AgentMoved);
		std::get<cam::transport::DirectoryEvent>(l_move.m_payload).m_environment_id = OTHER;
		std::get<cam::transport::DirectoryEvent>(l_move.m_payload).m_previous_environment_id = PEER;
		l_fold(l_move);
		CHECK(std::get<cam::transport::Presence>(l_table.find(PEER)->m_payload).m_agents == Agents{{"agent-y", "y"}});

		CHECK(l_table.all().size() == 2);
		l_table.keep(PEER, presence(PEER, false, 8));  // offline
		CHECK_FALSE(l_table.find(PEER));
		l_table.forget_node(NODE);
		CHECK(l_table.all().empty());
	}

	TEST_CASE("a birth or a death costs the same whatever the number of agents of the presence") {
		// Each event used to read the whole list: a hundred times more agents, a hundred times longer
		const auto l_time = [](const int p_agents) {
			auto l_presence = presence(PEER, true, 1);
			auto& l_agents = std::get<cam::transport::Presence>(l_presence.m_payload).m_agents;
			for (int i = 0; i < p_agents; i++) {
				l_agents.emplace_back("agent-" + std::to_string(i), "a");
			}
			cam::transport::PresenceTable l_table;
			l_table.keep(PEER, l_presence);
			auto l_best = std::chrono::steady_clock::duration::max();
			for (int l_try = 0; l_try < 3; l_try++) {
				const auto l_start = std::chrono::steady_clock::now();
				for (int i = 0; i < 500; i++) {
					l_table.fold(directory("born", 2));
					l_table.fold(directory("born", 3, cam::transport::DirectoryEventKind::AgentRemoved));
				}
				l_best = std::min(l_best, std::chrono::steady_clock::now() - l_start);
			}
			return l_best;
		};
		CHECK(l_time(50000) < 20 * l_time(500));
	}

	TEST_CASE(
		"the directory and the known environments are read by other threads while the turn boundary writes them") {
		// A service sends by id from its own thread while the environment applies presences and directory events: under
		// ThreadSanitizer, a directory without its lock is a data race
		cam::transport::Endpoint l_endpoint(ME, cam::EndpointConfig{});
		std::atomic<bool> l_stop{false};
		std::atomic<int> l_reads{0};
		std::atomic<int> l_ready{0};
		std::vector<std::thread> l_readers;
		for (int r = 0; r < 2; r++) {
			l_readers.emplace_back([&l_endpoint, &l_stop, &l_reads, &l_ready] {
				bool l_first = true;
				while (!l_stop.load()) {
					(void) l_endpoint.locate_agent("agent-1");
					(void) l_endpoint.knows_environment(PEER);
					(void) l_endpoint.environments();
					(void) l_endpoint.previous_host("agent-1");
					l_reads.fetch_add(1);
					if (l_first) {
						l_first = false;
						l_ready.fetch_add(1);
					}
				}
			});
		}
		// Each reader reads once before the first write, however slow the machine: both read all along the writes
		const bool l_readers_ready =
			cam::test::wait_until([&l_ready] { return l_ready.load() == 2; }, std::chrono::seconds(5));
		for (int i = 0; i < 2000; i++) {
			cam::transport::Presence l_presence;
			l_presence.m_node_id = "node-peer";
			l_presence.m_environment_id = PEER;
			l_presence.m_environment_name = "peer";
			l_presence.m_online = i % 3 != 2;
			l_presence.m_agents = {{"agent-" + std::to_string(i % 50), "agent"}};
			l_endpoint.update_environment(l_presence);
			l_endpoint.set_agent_location("agent-1", PEER);
			l_endpoint.set_previous_host("agent-1", PEER);
			l_endpoint.remove_agent("agent-" + std::to_string(i % 50));
			if (i % 100 == 50) {  // a node dies now and then, never at the last round
				(void) l_endpoint.purge_node("node-peer");
			}
		}
		l_stop = true;
		for (auto& l_reader: l_readers) {
			l_reader.join();
		}
		CHECK(l_readers_ready);
		CHECK(l_reads.load() > 0);
		CHECK(l_endpoint.locate_agent("agent-1") == PEER);
	}

	TEST_CASE("the error of a success throws, with or without a value") {
		const cam::Result<void> l_void;
		CHECK_THROWS_AS((void) l_void.error(), std::bad_optional_access);
		const cam::Result<int> l_value(1);
		CHECK_THROWS_AS((void) l_value.error(), std::bad_variant_access);
	}
}
