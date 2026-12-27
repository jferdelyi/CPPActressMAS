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

// Environments connected through the loopback transport. Each environment runs one turn per start()
// (constructed with p_no_turns = 1), so the tests interleave the turns of two environments
// deterministically on one thread: start() = turn boundary (inbox applied, agents inserted) + one turn
// + outbox flushed. Agents record into a Recorder and never assert.

#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/transport/codec/EnvelopeCodec.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>
#include <CPPActressMAS/util/Identifier.h>

#include "Recorder.hpp"

namespace {

	using cam::Mode;

	cam::test::Recorder g_recorder;

	const std::uint8_t* raw(const std::string& p_text) {
		return reinterpret_cast<const std::uint8_t*>(p_text.data());
	}

	// Records every message it receives as "<name>:<content>", and its format as "from:<format>".
	struct Receiver final : cam::Agent {
		explicit Receiver(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(name() + ":" + p_message->to_string());
			g_recorder.record("from:" + format(p_message));
		}
	};

	// From its second turn on, sends one message by id until the send is accepted.
	struct Sender final : cam::Agent {
		Sender(const std::string& p_name, cam::AgentId p_target_id, std::string p_text = "hello") :
				Agent(p_name),
				m_target_id(p_target_id),
				m_text(std::move(p_text)) {}
		void default_action() override {
			if (m_sent) {
				return;
			}
			if (const auto l_result = send(m_target_id, raw(m_text), m_text.size()); l_result) {
				m_sent = true;
				g_recorder.record(name() + ":sent");
			} else {
				g_recorder.record(name() + ":" + to_string(l_result.error().m_code));
			}
		}

	private:
		cam::AgentId m_target_id;
		std::string m_text;
		bool m_sent = false;
	};

	// Records the sender of every message as "<name>:from:<sender name>@<environment of the sender>".
	struct OriginReader final : cam::Agent {
		explicit OriginReader(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(name() + ":from:" + p_message->sender_name() + "@" + p_message->sender_environment());
		}
	};

	// Records every message as "<name>:<kind>:<content>".
	struct TypedReceiver final : cam::Agent {
		explicit TypedReceiver(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			const char* l_kind = p_message->kind() == cam::ContentKind::Text    ? "text"
								 : p_message->kind() == cam::ContentKind::Json  ? "json"
								 : p_message->kind() == cam::ContentKind::Bytes ? "bytes"
																				: "none";
			g_recorder.record(name() + ":" + l_kind + ":" + p_message->to_string());
		}
	};

	// From its second turn on, sends one shared text by id until the send is accepted.
	struct SharedTextSender final : cam::Agent {
		SharedTextSender(const std::string& p_name, cam::AgentId p_target_id, const std::string& p_text) :
				Agent(p_name),
				m_target_id(p_target_id),
				m_text(p_text) {}
		void default_action() override {
			if (m_sent) {
				return;
			}
			if (send(m_target_id, m_text)) {
				m_sent = true;
			}
		}

	private:
		cam::AgentId m_target_id;
		cam::Text m_text;
		bool m_sent = false;
	};

	// From its second turn on, sends one text by id until the send is accepted.
	struct TextSender final : cam::Agent {
		TextSender(const std::string& p_name, cam::AgentId p_target_id, std::string p_text) :
				Agent(p_name),
				m_target_id(p_target_id),
				m_text(std::move(p_text)) {}
		void default_action() override {
			if (m_sent) {
				return;
			}
			if (send(m_target_id, m_text)) {
				m_sent = true;
			}
		}

	private:
		cam::AgentId m_target_id;
		std::string m_text;
		bool m_sent = false;
	};

	// Sends "m1", "m2"... by id, one per turn.
	struct MultiSender final : cam::Agent {
		MultiSender(const std::string& p_name, cam::AgentId p_target_id, const int p_total) :
				Agent(p_name),
				m_target_id(p_target_id),
				m_total(p_total) {}
		void default_action() override {
			if (m_count >= m_total) {
				return;
			}
			const std::string l_text = "m" + std::to_string(++m_count);
			if (send(m_target_id, raw(l_text), l_text.size())) {
				g_recorder.record(name() + ":sent:" + l_text);
			}
		}

	private:
		cam::AgentId m_target_id;
		int m_total;
		int m_count = 0;
	};

	// At its first action, sends "b0", "b1"... p_total texts by id in one turn, and records any refused send.
	struct BurstSender final : cam::Agent {
		BurstSender(const std::string& p_name, cam::AgentId p_target_id, const int p_total) :
				Agent(p_name),
				m_target_id(p_target_id),
				m_total(p_total) {}
		void default_action() override {
			if (m_done) {
				return;
			}
			m_done = true;
			for (int i = 0; i < m_total; i++) {
				if (!send(m_target_id, "b" + std::to_string(i))) {
					g_recorder.record(name() + ":refused");
				}
			}
		}

	private:
		cam::AgentId m_target_id;
		int m_total;
		bool m_done = false;
	};

	// Broadcasts once, from its second turn, with the given scope.
	struct Broadcaster final : cam::Agent {
		Broadcaster(const std::string& p_name, const cam::transport::Scope p_scope) : Agent(p_name), m_scope(p_scope) {}
		void default_action() override {
			if (m_done) {
				return;
			}
			m_done = true;
			const auto l_result = broadcast(raw("all"), 3, cam::transport::SendOptions{.m_scope = m_scope});
			g_recorder.record(name() + (l_result ? ":sent" : ":" + std::string(to_string(l_result.error().m_code))));
		}

	private:
		cam::transport::Scope m_scope;
		bool m_done = false;
	};

	// Sends once by name (or fragment) with the given scope and first_only flag.
	struct Namer final : cam::Agent {
		Namer(const std::string& p_name, std::string p_target, const bool p_fragment, const bool p_first_only,
			  const cam::transport::Scope p_scope) :
				Agent(p_name),
				m_target(std::move(p_target)),
				m_fragment(p_fragment),
				m_first_only(p_first_only),
				m_scope(p_scope) {}
		void default_action() override {
			if (m_done) {
				return;
			}
			m_done = true;
			const cam::transport::SendOptions l_options{.m_scope = m_scope};
			const auto l_result = m_fragment ? send_by_fragment_name(m_target, raw("hi"), 2, m_first_only, l_options)
											 : send_by_name(m_target, raw("hi"), 2, m_first_only, l_options);
			g_recorder.record(name() + (l_result ? ":sent" : ":" + std::string(to_string(l_result.error().m_code))));
		}

	private:
		std::string m_target;
		bool m_fragment;
		bool m_first_only;
		cam::transport::Scope m_scope;
		bool m_done = false;
	};

	// Environment recording its transport hooks.
	struct TestEnvironment final : cam::Environment {
		using cam::Environment::remove;  // by pointer too, for the derived environments

		explicit TestEnvironment(std::string p_label) :
				Environment({.m_turns = 1, .m_mode = Mode::Sequential}),
				m_label(std::move(p_label)) {}
		void on_environment_joined(const cam::transport::EnvironmentInfo& p_info) override {
			g_recorder.record(m_label + ":joined:" + p_info.m_name);
		}
		void on_environment_left(const cam::transport::EnvironmentInfo& p_info) override {
			g_recorder.record(m_label + ":left:" + p_info.m_name);
		}
		void on_delivery_failure(const cam::transport::Error& p_error) override {
			g_recorder.record(m_label + ":failure:" + to_string(p_error.m_code));
		}

	private:
		std::string m_label;
	};

	// Declares functions with the names of what the environment does for its member of the space: they are its own,
	// and replace none of them.
	struct HomonymEnvironment final : cam::Environment {
		HomonymEnvironment() : Environment({.m_turns = 1, .m_mode = Mode::Sequential}) {}
		void apply_envelope(cam::transport::Envelope&&, cam::transport::Endpoint&) {
			g_recorder.record("homonym:apply_envelope");
		}
		void list_present_agents(std::vector<std::pair<std::string, std::string>>&) const {
			g_recorder.record("homonym:list_present_agents");
		}
		void before_detach() { g_recorder.record("homonym:before_detach"); }
	};

	// Records at each action whether it may move to a target, to its own environment and to an unknown one.
	struct Prober final : cam::Agent {
		Prober(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void default_action() override {
			g_recorder.record(name() + ":target:" + (can_move(m_target) ? "yes" : "no"));
			g_recorder.record(name() + ":own:" + (can_move(environment()->id()) ? "yes" : "no"));
			g_recorder.record(name() + ":unknown:" + (can_move("cccccccc-0000-4000-8000-000000000003") ? "yes" : "no"));
		}

	private:
		std::string m_target;
	};

	std::shared_ptr<cam::transport::LoopbackTransport>
	open_loopback(cam::transport::LoopbackOptions p_options = {},
				  std::shared_ptr<const cam::transport::EnvelopeCodec> p_codec = nullptr) {
		auto l_transport = std::make_shared<cam::transport::LoopbackTransport>(
			cam::transport::TransportConfig{}, std::move(p_options), std::move(p_codec));
		REQUIRE(l_transport->open());
		return l_transport;
	}

	// These tests count turns: a generous flush budget keeps every envelope in its turn on a slow build (the json codec
	// takes about 25 ms per envelope under gcc ASan with its fake stacks, against a budget of 50 ms by default).
	cam::transport::EndpointConfig named(const std::string& p_name) {
		return cam::transport::EndpointConfig{.m_name = p_name, .m_flush_max_time = std::chrono::seconds(60)};
	}

	// Two environments, a receiver in B, a sender in A: the message crosses the transport.
	void unicast_scenario(const std::shared_ptr<cam::transport::LoopbackTransport>& p_transport) {
		g_recorder.clear();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		REQUIRE(l_b.connect(p_transport, named("B")));
		REQUIRE(l_a.connect(p_transport, named("A")));
		l_a.add<Sender>("s", l_receiver);

		// A learnt B from its retained presence at connect.
		const auto l_known = l_a.environments();
		REQUIRE(l_known.size() == 1);
		CHECK(l_known[0].m_id == l_b.id());
		CHECK(l_known[0].m_name == "B");
		CHECK(l_known[0].m_online);
		CHECK(l_known[0].m_node == p_transport->node_id());

		l_b.start();  // r inserted and announced; A's presence applied: B knows A
		CHECK(g_recorder.contains("B:joined:A"));
		REQUIRE(l_b.environments().size() == 1);
		l_a.start();  // directory learnt; s set up
		l_a.start();  // s sends to r through the transport
		CHECK(g_recorder.contains("s:sent"));
		CHECK_FALSE(g_recorder.contains("r:hello"));
		l_b.start();  // the message is applied at the boundary and handled in the turn
		CHECK(g_recorder.contains("r:hello"));
		CHECK(g_recorder.count_of("r:hello") == 1);
		CHECK(g_recorder.contains("from:[s -> r]: hello"));  // the name of the sender crossed the transport

		CHECK(l_a.statistics().m_sent >= 1);
		CHECK(l_b.statistics().m_delivered >= 1);
		CHECK(l_b.statistics().m_rejected == 0);
		CHECK(l_a.statistics().m_rejected == 0);

		REQUIRE(l_b.disconnect());
		l_a.start();
		CHECK(g_recorder.contains("A:left:B"));
		REQUIRE(l_a.environments().size() == 1);
		CHECK_FALSE(l_a.environments()[0].m_online);
		REQUIRE(l_a.disconnect());
		CHECK_FALSE(l_a.is_connected());
	}

} // namespace

TEST_SUITE("loopback") {

	TEST_CASE("an environment whose last presence has no name leaves with the name it had") {
		// A transport that loses a peer (the end of a Zenoh liveliness) makes an offline presence without a name
		g_recorder.clear();
		const std::string l_peer = "cccccccc-0000-4000-8000-000000000005";
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		REQUIRE(l_a.connect(l_transport, named("A")));
		cam::transport::Endpoint l_x(l_peer, named("X"));
		REQUIRE(l_x.attach(l_transport));
		const auto l_presence = [&](const bool p_online, const std::string& p_name, const std::uint64_t p_sequence) {
			cam::transport::Envelope l_envelope;
			l_envelope.m_kind = cam::transport::EnvelopeKind::Presence;
			l_envelope.m_sender_environment = l_peer;
			l_envelope.m_epoch = 1;
			l_envelope.m_stream_kind = cam::transport::StreamKind::Presence;
			l_envelope.m_stream_target = l_peer;
			l_envelope.m_sequence = p_sequence;
			cam::transport::Presence l_payload;
			l_payload.m_node_id = l_transport->node_id();
			l_payload.m_environment_id = l_peer;
			l_payload.m_environment_name = p_name;
			l_payload.m_namespace = "default";
			l_payload.m_online = p_online;
			l_envelope.m_payload = std::move(l_payload);
			return l_envelope;
		};
		const cam::transport::Address l_address{cam::transport::AddressKind::EnvPresence, "default", l_peer};
		REQUIRE(l_transport->publish(l_x, l_address, l_presence(true, "X", 1)));
		l_a.start();
		CHECK(g_recorder.contains("A:joined:X"));
		REQUIRE(l_transport->publish(l_x, l_address, l_presence(false, "", 2)));
		l_a.start();
		CHECK(g_recorder.count_of("A:left:X") == 1);
		CHECK_FALSE(g_recorder.contains("A:left:"));
		REQUIRE(l_a.environments().size() == 1);
		CHECK(l_a.environments()[0].m_name == "X");
		CHECK_FALSE(l_a.environments()[0].m_online);
		REQUIRE(l_x.detach());
		REQUIRE(l_a.disconnect());
	}

	TEST_CASE("connect and disconnect") {
		auto l_transport = open_loopback();
		cam::Environment l_env({.m_turns = 1, .m_mode = Mode::Sequential});
		CHECK_FALSE(l_env.is_connected());
		CHECK(l_env.environments().empty());
		CHECK(l_env.statistics().m_sent == 0);
		CHECK(cam::transport::is_canonical_uuid(l_env.id()));  // the id exists offline

		const auto l_twice = l_env.disconnect();
		REQUIRE_FALSE(l_twice);
		CHECK(l_twice.error().m_code == cam::transport::ErrorCode::NotConnected);

		REQUIRE(l_env.connect(l_transport, named("solo")));
		CHECK(l_env.is_connected());
		const auto l_again = l_env.connect(l_transport);
		REQUIRE_FALSE(l_again);
		CHECK(l_again.error().m_code == cam::transport::ErrorCode::AlreadyConnected);
		CHECK_FALSE(l_env.connect(std::shared_ptr<cam::transport::Transport>()));  // a null transport is refused
		REQUIRE(l_env.disconnect());
		CHECK_FALSE(l_env.is_connected());

		// The destructor disconnects a connected environment.
		{
			cam::Environment l_scoped({.m_turns = 1, .m_mode = Mode::Sequential});
			REQUIRE(l_scoped.connect(l_transport));
		}
		cam::Environment l_late({.m_turns = 1, .m_mode = Mode::Sequential});
		REQUIRE(l_late.connect(l_transport));
		CHECK(l_late.environments().empty());  // the scoped one withdrew its presence
	}

	TEST_CASE("a closed loopback transport refuses the environments until it opens again") {
		auto l_transport = open_loopback();
		REQUIRE(l_transport->close(std::chrono::milliseconds(100)));
		cam::Environment l_env({.m_turns = 1, .m_mode = Mode::Sequential});
		const auto l_refused = l_env.connect(l_transport, named("closed"));
		REQUIRE_FALSE(l_refused);
		CHECK(l_refused.error().m_code == cam::transport::ErrorCode::NotConnected);
		CHECK_FALSE(l_env.is_connected());
		REQUIRE(l_transport->open());
		CHECK(l_env.connect(l_transport, named("reopened")));
		CHECK(l_env.is_connected());
	}

	TEST_CASE("can_move: only to another environment known online, as CanMove of the C#") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.add<Prober>("p", l_b.id());
		l_a.start();  // setup
		l_a.start();  // offline: never
		REQUIRE(l_b.connect(l_transport, named("B")));
		REQUIRE(l_a.connect(l_transport, named("A")));
		l_a.start();  // B is known online
		REQUIRE(l_b.disconnect());
		l_a.start();  // B has left
		REQUIRE(l_a.disconnect());
		CHECK(g_recorder.count_of("p:target:yes") == 1);
		CHECK(g_recorder.count_of("p:target:no") == 2);
		CHECK(g_recorder.count_of("p:own:no") == 3);
		CHECK(g_recorder.count_of("p:unknown:no") == 3);
		CHECK(g_recorder.count_of("A:left:B") == 1);  // the departure was applied before the last action
	}

	TEST_CASE("unicast by id across two environments, in memory") {
		unicast_scenario(open_loopback());
	}

	TEST_CASE("unicast by id across two environments, serializing with every codec") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			g_recorder.clear();
			unicast_scenario(open_loopback(cam::transport::LoopbackOptions{.m_serialize = true},
										   cam::transport::make_codec(l_name)));
		}
	}

	TEST_CASE("a long sender name crosses the transport with the environment of the sender") {
		// A name longer than any short string, and the environment of the remote sender: both must come through
		const std::string l_long_name(40, 's');
		const auto l_scenario = [&l_long_name](const std::shared_ptr<cam::transport::LoopbackTransport>& p_transport) {
			g_recorder.clear();
			TestEnvironment l_a("A");
			TestEnvironment l_b("B");
			const cam::AgentId l_reader = l_b.add<OriginReader>("r");
			REQUIRE(l_b.connect(p_transport, named("B")));
			REQUIRE(l_a.connect(p_transport, named("A")));
			l_a.add<Sender>(l_long_name, l_reader);
			l_b.start();  // r inserted and announced
			l_a.start();  // directory learnt; the sender set up
			l_a.start();  // the sender sends to r through the transport
			l_b.start();  // the message is applied at the boundary and read in the turn
			CHECK(g_recorder.count_of("r:from:" + l_long_name + "@" + l_a.id()) == 1);
			REQUIRE(l_b.disconnect());
			REQUIRE(l_a.disconnect());
		};
		l_scenario(open_loopback());
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			l_scenario(open_loopback(cam::transport::LoopbackOptions{.m_serialize = true},
									 cam::transport::make_codec(l_name)));
		}
	}

	TEST_CASE(
		"the messages of one sender cross the transport in the order they were sent, in memory and through every codec") {
		std::vector<std::string> l_codecs{""};
		for (const auto& l_name: cam::transport::codec_names()) {
			l_codecs.emplace_back(l_name);
		}
		for (const auto& l_codec: l_codecs) {
			CAPTURE(l_codec);
			g_recorder.clear();
			auto l_transport = l_codec.empty() ? open_loopback()
											   : open_loopback(cam::transport::LoopbackOptions{.m_serialize = true},
															   cam::transport::make_codec(l_codec));
			TestEnvironment l_a("A");
			TestEnvironment l_b("B");
			const cam::AgentId l_receiver = l_b.add<Receiver>("r");
			REQUIRE(l_b.connect(l_transport, named("B")));
			REQUIRE(l_a.connect(l_transport, named("A")));
			l_a.add<BurstSender>("s", l_receiver, 100);
			l_b.start();  // r inserted and announced
			l_a.start();  // s set up
			l_a.start();  // s sends its 100 texts in one turn
			l_b.start();  // they are applied at the boundary and read in the turn
			CHECK_FALSE(g_recorder.contains("s:refused"));
			std::vector<std::string> l_received;
			for (const auto& l_entry: g_recorder.entries()) {
				if (l_entry.rfind("r:", 0) == 0) {
					l_received.push_back(l_entry.substr(2));
				}
			}
			REQUIRE(l_received.size() == 100);
			for (int i = 0; i < 100; i++) {
				CHECK(l_received[i] == "b" + std::to_string(i));
			}
			REQUIRE(l_a.disconnect());
			REQUIRE(l_b.disconnect());
		}
	}

	TEST_CASE("a text content arrives as text through every codec") {
		for (const auto& l_name: cam::transport::codec_names()) {
			CAPTURE(l_name);
			g_recorder.clear();
			auto l_transport =
				open_loopback(cam::transport::LoopbackOptions{.m_serialize = true}, cam::transport::make_codec(l_name));
			TestEnvironment l_a("A");
			TestEnvironment l_b("B");
			const cam::AgentId l_receiver = l_b.add<TypedReceiver>("r");
			REQUIRE(l_b.connect(l_transport, named("B")));
			REQUIRE(l_a.connect(l_transport, named("A")));
			l_a.add<TextSender>("s", l_receiver, "hello in clear");
			l_a.add<SharedTextSender>("t", l_receiver, "shared in clear");
			l_b.start();
			l_a.start();
			l_a.start();
			l_b.start();
			CHECK(g_recorder.contains("r:text:hello in clear"));
			CHECK(g_recorder.contains("r:text:shared in clear"));
			REQUIRE(l_a.disconnect());
			REQUIRE(l_b.disconnect());
		}
	}

	TEST_CASE("unknown destination") {
		g_recorder.clear();
		TestEnvironment l_a("A");
		const auto l_offline = l_a.send("ext", "nobody", raw("x"), 1);
		REQUIRE_FALSE(l_offline);
		CHECK(l_offline.error().m_code == cam::transport::ErrorCode::UnknownDestination);

		auto l_transport = open_loopback();
		REQUIRE(l_a.connect(l_transport, named("A")));
		const auto l_online = l_a.send("ext", "nobody", raw("x"), 1);
		REQUIRE_FALSE(l_online);
		CHECK(l_online.error().m_code == cam::transport::ErrorCode::UnknownDestination);
		CHECK(l_a.statistics().m_unknown_destination == 1);

		// A local agent is always reached directly, connected or not.
		const cam::AgentId l_local = l_a.add<Receiver>("local");
		l_a.start();
		REQUIRE(l_a.send("ext", l_local, raw("x"), 1));
		l_a.start();
		CHECK(g_recorder.contains("local:x"));
		CHECK(l_a.statistics().m_sent == 2);  // presence and the directory event, no message
	}

	TEST_CASE("network scope offline is refused, local delivery still happens") {
		g_recorder.clear();
		cam::Environment l_env({.m_turns = 1, .m_mode = Mode::Sequential});
		l_env.add<Receiver>("r");
		const auto l_result =
			l_env.broadcast("ext", raw("x"), 1, cam::transport::SendOptions{.m_scope = cam::transport::Scope::Network});
		REQUIRE_FALSE(l_result);
		CHECK(l_result.error().m_code == cam::transport::ErrorCode::NotConnected);
		l_env.start();
		const auto l_by_name =
			l_env.send_by_name("ext", "r", raw("y"), 1, false, true,
							   cam::transport::SendOptions{.m_scope = cam::transport::Scope::Network});
		REQUIRE_FALSE(l_by_name);
		CHECK(l_by_name.error().m_code == cam::transport::ErrorCode::NotConnected);
		l_env.start();
		CHECK(g_recorder.contains("r:y"));
	}

	TEST_CASE("broadcast: network scope reaches every agent of the other environment, local scope does not") {
		auto l_transport = open_loopback();
		for (const cam::transport::Scope l_scope: {cam::transport::Scope::Network, cam::transport::Scope::Local}) {
			g_recorder.clear();
			CAPTURE(static_cast<int>(l_scope));
			TestEnvironment l_a("A");
			TestEnvironment l_b("B");
			l_b.add<Receiver>("rb1");
			l_b.add<Receiver>("rb2");
			l_a.add<Receiver>("ra");
			l_a.add<Broadcaster>("bc", l_scope);
			REQUIRE(l_b.connect(l_transport, named("B")));
			REQUIRE(l_a.connect(l_transport, named("A")));
			l_b.start();
			l_a.start();  // setup
			l_a.start();  // broadcast
			CHECK(g_recorder.contains("bc:sent"));
			l_a.start();  // ra handles it
			l_b.start();  // rb1, rb2 handle it (network scope only)
			CHECK(g_recorder.count_of("ra:all") == 1);
			CHECK(g_recorder.count_of("bc:all") == 0);
			CHECK(g_recorder.count_of("rb1:all") == (l_scope == cam::transport::Scope::Network ? 1 : 0));
			CHECK(g_recorder.count_of("rb2:all") == (l_scope == cam::transport::Scope::Network ? 1 : 0));
			REQUIRE(l_a.disconnect());
			REQUIRE(l_b.disconnect());
		}
	}

	TEST_CASE("send by name and by fragment: first_only applies per environment") {
		auto l_transport = open_loopback();
		g_recorder.clear();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.add<Receiver>("worker");
		l_a.add<Receiver>("worker");
		l_b.add<Receiver>("worker");
		l_b.add<Receiver>("worker");
		l_b.add<Receiver>("other");
		l_a.add<Namer>("n1", "worker", false, true, cam::transport::Scope::Network);
		l_a.add<Namer>("n2", "work", true, false, cam::transport::Scope::Network);
		l_a.add<Namer>("n3", "other", false, false, cam::transport::Scope::Local);
		REQUIRE(l_b.connect(l_transport, named("B")));
		REQUIRE(l_a.connect(l_transport, named("A")));
		l_b.start();
		l_a.start();  // setup
		l_a.start();  // sends
		CHECK(g_recorder.contains("n1:sent"));
		CHECK(g_recorder.contains("n2:sent"));
		CHECK(g_recorder.contains("n3:sent"));
		l_a.start();  // local deliveries handled
		l_b.start();  // remote deliveries handled
		// n1: first "worker" of A and first "worker" of B; n2: every "worker" of A and of B.
		CHECK(g_recorder.count_of("worker:hi") == 1 + 1 + 2 + 2);
		CHECK(g_recorder.count_of("other:hi") == 0);  // local scope never leaves A
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("directory follows additions and removals") {
		auto l_transport = open_loopback();
		g_recorder.clear();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		REQUIRE(l_b.connect(l_transport, named("B")));
		REQUIRE(l_a.connect(l_transport, named("A")));
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		l_b.start();  // r inserted: AgentAdded published
		l_a.start();  // A knows r
		REQUIRE(l_a.send("ext", l_receiver, raw("1"), 1));
		l_a.start();  // flushed
		l_b.remove(l_receiver);  // explicit removal: AgentRemoved published at the next flush
		l_b.start();  // the message finds no agent: counted, no crash
		CHECK(l_b.statistics().m_unknown_destination == 1);
		l_a.start();  // A forgets r
		const auto l_gone = l_a.send("ext", l_receiver, raw("2"), 1);
		REQUIRE_FALSE(l_gone);
		CHECK(l_gone.error().m_code == cam::transport::ErrorCode::UnknownDestination);

		// An agent that stops itself is removed at the boundary and announced as well.
		struct Quitter final : cam::Agent {
			explicit Quitter(const std::string& p_name) : Agent(p_name) {}
			void setup() override { stop(); }
		};
		const cam::AgentId l_quitter = l_b.add<Quitter>("q");
		l_b.start();  // inserted (AgentAdded), set up and stopped
		l_a.start();  // A knows q
		REQUIRE(l_a.send("ext", l_quitter, raw("3"), 1));
		l_b.start();  // q removed (AgentRemoved)
		l_a.start();
		CHECK_FALSE(l_a.send("ext", l_quitter, raw("4"), 1));
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("an environment answers the first presence of a newcomer with its own, once") {
		g_recorder.clear();
		auto l_presences = std::make_shared<std::atomic<int>>(0);
		cam::transport::LoopbackOptions l_options;
		l_options.m_rewrite = [l_presences](cam::transport::Envelope& p_envelope) {
			const auto* l_presence = std::get_if<cam::transport::Presence>(&p_envelope.m_payload);
			if (l_presence && l_presence->m_environment_name == "A") {
				++*l_presences;
			}
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		REQUIRE(l_a.connect(l_transport, named("A")));
		l_a.start();

		cam::transport::Endpoint l_peer(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "peer"});
		REQUIRE(l_peer.attach(l_transport));
		const auto l_announce = [&] {
			cam::transport::Presence l_presence;
			l_presence.m_node_id = l_transport->node_id();
			l_presence.m_environment_id = l_peer.environment_id();
			l_presence.m_environment_name = "peer";
			l_presence.m_namespace = l_peer.ns();
			l_presence.m_online = true;
			cam::transport::Envelope l_envelope = l_peer.make_envelope(cam::transport::EnvelopeKind::Presence);
			l_envelope.m_payload = std::move(l_presence);
			REQUIRE(l_peer.enqueue(l_peer.address(cam::transport::AddressKind::EnvPresence, l_peer.environment_id()),
								   std::move(l_envelope)));
			CHECK(l_peer.flush_outbox().empty());
		};
		const int l_before = l_presences->load();
		l_announce();
		l_a.start();
		CHECK(l_presences->load() == l_before + 1);
		l_announce();  // known now
		l_a.start();
		CHECK(l_presences->load() == l_before + 1);
		REQUIRE(l_peer.detach());
		REQUIRE(l_a.disconnect());
	}

	TEST_CASE("the removal of an agent announced by an environment that does not host it is ignored") {
		auto l_transport = open_loopback();
		g_recorder.clear();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		REQUIRE(l_b.connect(l_transport, named("B")));
		REQUIRE(l_a.connect(l_transport, named("A")));
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		l_b.start();
		l_a.start();  // A knows that r is in B

		// An environment that r left, whose event comes after the arrival of r in B
		cam::transport::Endpoint l_peer(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "peer"});
		REQUIRE(l_peer.attach(l_transport));
		cam::transport::DirectoryEvent l_removed;
		l_removed.m_event = cam::transport::DirectoryEventKind::AgentRemoved;
		l_removed.m_agent_id = l_receiver.str();
		l_removed.m_agent_name = "r";
		l_removed.m_environment_id = l_peer.environment_id();
		cam::transport::Envelope l_envelope = l_peer.make_envelope(cam::transport::EnvelopeKind::Directory);
		l_envelope.m_payload = std::move(l_removed);
		const auto l_received = l_a.statistics().m_delivered;
		REQUIRE(l_peer.enqueue(l_peer.address(cam::transport::AddressKind::EnvPresence, l_peer.environment_id()),
							   std::move(l_envelope)));
		CHECK(l_peer.flush_outbox().empty());
		l_a.start();
		CHECK(l_a.statistics().m_delivered > l_received);
		REQUIRE(l_a.send("ext", l_receiver, raw("1"), 1));
		l_a.start();
		l_b.start();
		CHECK(g_recorder.count_of("r:1") == 1);
		REQUIRE(l_peer.detach());
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a message whose sender identifier is longer than an AgentId is refused and counted") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		REQUIRE(l_b.connect(l_transport, named("B")));
		l_b.start();  // r inserted

		// A peer sends to r, first with a 36-character sender identifier, then with a short one
		cam::transport::Endpoint l_peer(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "peer"});
		REQUIRE(l_peer.attach(l_transport));
		const auto l_send = [&](const std::string& p_sender, const std::string& p_text) {
			cam::transport::Envelope l_envelope = l_peer.make_envelope(cam::transport::EnvelopeKind::Message);
			l_envelope.m_sender_agent = p_sender;
			l_envelope.m_target_kind = cam::transport::TargetKind::Id;
			l_envelope.m_target_id = l_receiver.str();
			l_envelope.m_content_encoding = cam::ContentEncoding::Text;
			l_envelope.m_content.assign(p_text.begin(), p_text.end());
			REQUIRE(l_peer.enqueue(cam::transport::Address{cam::transport::AddressKind::EnvIn, l_peer.ns(), l_b.id()},
								   std::move(l_envelope)));
			CHECK(l_peer.flush_outbox().empty());
		};
		const auto l_rejected = l_b.statistics().m_rejected;
		l_send(cam::generate_uuid(), "too long");
		l_b.start();
		CHECK(l_b.statistics().m_rejected == l_rejected + 1);
		CHECK_FALSE(g_recorder.contains("r:too long"));
		l_send("ext", "short");
		l_b.start();
		CHECK(g_recorder.count_of("r:short") == 1);
		CHECK(l_b.statistics().m_rejected == l_rejected + 1);
		REQUIRE(l_peer.detach());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a content that does not match its encoding is refused, counted and reported") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		REQUIRE(l_b.connect(l_transport, named("B")));
		l_b.start();  // r inserted

		cam::transport::Endpoint l_peer(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "peer"});
		REQUIRE(l_peer.attach(l_transport));
		cam::transport::Envelope l_envelope = l_peer.make_envelope(cam::transport::EnvelopeKind::Message);
		l_envelope.m_sender_agent = "ext";
		l_envelope.m_target_kind = cam::transport::TargetKind::Id;
		l_envelope.m_target_id = l_receiver.str();
		l_envelope.m_content_encoding = cam::ContentEncoding::Json;
		l_envelope.m_content = {'{'};
		REQUIRE(l_peer.enqueue(l_peer.address(cam::transport::AddressKind::EnvIn, l_b.id()), std::move(l_envelope)));
		CHECK(l_peer.flush_outbox().empty());
		const auto l_rejected = l_b.statistics().m_rejected;
		l_b.start();
		CHECK(l_b.statistics().m_rejected == l_rejected + 1);
		CHECK(g_recorder.contains("B:failure:invalid envelope"));
		REQUIRE(l_peer.detach());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a request of the administration channel meant for another environment is refused and counted") {
		g_recorder.clear();
		auto l_answers = std::make_shared<std::atomic<int>>(0);
		TestEnvironment l_b("B");
		const std::string l_id = l_b.id();
		cam::transport::LoopbackOptions l_options;
		l_options.m_rewrite = [l_answers, l_id](cam::transport::Envelope& p_envelope) {
			if (p_envelope.m_kind == cam::transport::EnvelopeKind::Message && p_envelope.m_sender_environment == l_id) {
				++*l_answers;
			}
		};
		auto l_transport = open_loopback(l_options);
		REQUIRE(l_b.connect(l_transport, named("B")));
		l_b.start();

		cam::transport::Endpoint l_peer(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "peer"});
		REQUIRE(l_peer.attach(l_transport));
		const auto l_ask = [&](const std::string& p_environment) {
			const std::string l_request = R"({"cam-admin":1,"op":"agents"})";
			cam::transport::Envelope l_envelope = l_peer.make_envelope(cam::transport::EnvelopeKind::Message);
			l_envelope.m_sender_agent = "ext";
			l_envelope.m_target_kind = cam::transport::TargetKind::Environment;
			l_envelope.m_target_id = p_environment;
			l_envelope.m_content_encoding = cam::ContentEncoding::Json;
			l_envelope.m_content.assign(l_request.begin(), l_request.end());
			REQUIRE(l_peer.enqueue(l_peer.address(cam::transport::AddressKind::EnvIn, l_id), std::move(l_envelope)));
			CHECK(l_peer.flush_outbox().empty());
		};
		const auto l_rejected = l_b.statistics().m_rejected;
		l_ask(cam::generate_uuid());
		l_b.start();
		CHECK(l_b.statistics().m_rejected == l_rejected + 1);
		CHECK(l_answers->load() == 0);
		l_ask(l_id);
		l_b.start();
		CHECK(l_b.statistics().m_rejected == l_rejected + 1);
		CHECK(l_answers->load() == 1);
		REQUIRE(l_peer.detach());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("duplicates injected by the transport are delivered once") {
		g_recorder.clear();
		auto l_transport = open_loopback(cam::transport::LoopbackOptions{.m_duplicate_every_n = 1});
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		REQUIRE(l_b.connect(l_transport, named("B")));
		REQUIRE(l_a.connect(l_transport, named("A")));
		l_a.add<Sender>("s", l_receiver);
		l_b.start();
		l_a.start();
		l_a.start();
		l_b.start();
		CHECK(g_recorder.count_of("r:hello") == 1);
		CHECK(l_b.statistics().m_duplicates >= 1);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a message dropped by the transport is counted as lost by the receiver") {
		// The flow starts at the first sequence seen: a loss is only visible after a first message.
		g_recorder.clear();
		cam::transport::LoopbackOptions l_options;
		l_options.m_drop_if = [](const cam::transport::Envelope& p_envelope) {
			return p_envelope.m_kind == cam::transport::EnvelopeKind::Message &&
				   p_envelope.m_content == std::vector<std::uint8_t>{'m', '2'};
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		cam::transport::EndpointConfig l_config = named("B");
		l_config.m_reorder_turns = 2;
		REQUIRE(l_b.connect(l_transport, l_config));
		REQUIRE(l_a.connect(l_transport, named("A")));
		l_a.add<MultiSender>("s", l_receiver, 3);
		l_b.start();
		l_a.start();  // setup
		l_a.start();  // m1
		l_a.start();  // m2 (dropped by the transport)
		l_a.start();  // m3
		CHECK(g_recorder.contains("s:sent:m1"));
		CHECK(g_recorder.contains("s:sent:m2"));
		CHECK(g_recorder.contains("s:sent:m3"));
		CHECK(l_transport->dropped() == 1);
		l_b.start();  // m1 handled, m3 waits for m2
		CHECK(g_recorder.contains("r:m1"));
		CHECK_FALSE(g_recorder.contains("r:m3"));
		l_b.start();  // still waiting
		CHECK_FALSE(g_recorder.contains("r:m3"));
		l_b.start();  // gap released at the boundary, m3 handled in the turn
		CHECK(g_recorder.contains("r:m3"));
		CHECK_FALSE(g_recorder.contains("r:m2"));
		CHECK(l_b.statistics().m_lost == 1);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("agents added before connect are announced by the presence") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		l_b.start();  // r inserted offline
		REQUIRE(l_b.connect(l_transport, named("B")));  // presence lists r
		REQUIRE(l_a.connect(l_transport, named("A")));  // retained presence: A knows r at once
		REQUIRE(l_a.send("ext", l_receiver, raw("x"), 1));
		l_a.start();
		l_b.start();
		CHECK(g_recorder.contains("r:x"));
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("agents added and not started yet are announced by the presence") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		REQUIRE(l_b.connect(l_transport, named("B")));  // never started: its presence lists r all the same
		REQUIRE(l_a.connect(l_transport, named("A")));  // retained presence: A knows r at once
		REQUIRE(l_a.send("ext", l_receiver, raw("x"), 1));
		l_a.start();
		l_b.start();  // the message arrives before r is inserted: it waits in its mailbox for the next turn
		l_b.start();
		CHECK(g_recorder.count_of("r:x") == 1);
		CHECK(l_b.statistics().m_unknown_destination == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("an agent removed before it starts leaves the other environments") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		const cam::AgentId l_by_id = l_b.add<Receiver>("by id");
		const cam::AgentPointer l_agent = std::make_shared<Receiver>("by pointer");
		const cam::AgentId l_by_pointer = l_b.add(l_agent);
		// B finds A there: it announces itself once, and has no newcomer to answer with a fresh presence
		REQUIRE(l_a.connect(l_transport, named("A")));
		REQUIRE(l_b.connect(l_transport, named("B")));
		l_a.start();
		REQUIRE(l_a.send("ext", l_by_id, raw("y"), 1));
		REQUIRE(l_a.send("ext", l_by_pointer, raw("z"), 1));
		l_b.remove(l_by_id);
		l_b.remove(l_agent);
		l_b.start();  // the removals are published
		l_a.start();
		for (const cam::AgentId& l_gone: {l_by_id, l_by_pointer}) {
			const auto l_refused = l_a.send("ext", l_gone, raw("w"), 1);
			REQUIRE_FALSE(l_refused);
			CHECK(l_refused.error().m_code == cam::transport::ErrorCode::UnknownDestination);
		}
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a derived environment that declares the names of the internal functions replaces none of them") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		HomonymEnvironment l_b;
		const cam::AgentId l_receiver = l_b.add<Receiver>("r");
		l_b.start();  // r inserted offline
		REQUIRE(l_b.connect(l_transport, named("B")));  // its presence lists r
		REQUIRE(l_a.connect(l_transport, named("A")));  // retained presence: A knows r at once
		REQUIRE(l_a.send("ext", l_receiver, raw("x"), 1));
		l_a.start();
		l_b.start();  // the message is applied at the boundary and handled in the turn
		CHECK(g_recorder.contains("r:x"));
		REQUIRE(l_b.disconnect());
		REQUIRE(l_a.disconnect());
		CHECK_FALSE(g_recorder.contains("homonym:apply_envelope"));
		CHECK_FALSE(g_recorder.contains("homonym:list_present_agents"));
		CHECK_FALSE(g_recorder.contains("homonym:before_detach"));
	}

	TEST_CASE("three environments on one transport") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		TestEnvironment l_c("C");
		l_b.add<Receiver>("rb");
		l_c.add<Receiver>("rc");
		l_a.add<Broadcaster>("bc", cam::transport::Scope::Network);
		REQUIRE(l_a.connect(l_transport, named("A")));
		REQUIRE(l_b.connect(l_transport, named("B")));
		REQUIRE(l_c.connect(l_transport, named("C")));
		CHECK(l_c.environments().size() == 2);
		l_a.start();
		l_b.start();
		l_c.start();
		CHECK(l_a.environments().size() == 2);
		CHECK(l_b.environments().size() == 2);
		l_a.start();  // broadcast
		l_b.start();
		l_c.start();
		CHECK(g_recorder.count_of("rb:all") == 1);
		CHECK(g_recorder.count_of("rc:all") == 1);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
		REQUIRE(l_c.disconnect());
	}
}
