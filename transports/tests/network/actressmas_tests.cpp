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

// Network behaviour through the ActressMAS transport: containers of this process on 127.0.0.1, through the relay of the
// tests, which follows the rules of the ContainerServer of the C# (support/ActressMasRelay.hpp). Presence from the list
// of the server, a message by name to one container or to all of them, the reply by identifier and the name of a
// remote sender as "name@container", a name already held, the loss of the server, what the protocol cannot carry, and
// the frames that cannot be read. Every wait is a condition with a deadline.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/resource.h>
#include <unistd.h>
#endif

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <transport/actressmas/ActressMasTransport.h>
#include <transport/all/Transports.h>
#include <CPPActressMAS/util/Identifier.h>

#include "ActressMasRelay.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::Mode;

	// The network transports of this program, before any test
	[[maybe_unused]] const bool g_enabled = (cam::transports::enable_all(), true);

	cam::test::Recorder g_recorder;

	constexpr int TURN_DELAY_MS = 20;
	constexpr int MAX_TURNS = 600;  // 12 s of simulation at most per environment

	// Keeps its environment alive until the test raises the stop flag or MAX_TURNS turns elapsed.
	std::atomic<bool> g_stop_keepers{false};
	struct Keeper final : cam::Agent {
		explicit Keeper(const std::string& p_name) : Agent(p_name) {}
		int m_turns = 0;
		void default_action() override {
			if (g_stop_keepers.load() || ++m_turns >= MAX_TURNS) {
				stop();
			}
		}
	};

	// Records what it receives under the label of its container, and answers its sender by identifier.
	struct Responder final : cam::Agent {
		Responder(const std::string& p_name, std::string p_label) : Agent(p_name), m_label(std::move(p_label)) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(m_label + ":" + name() + ":received:" + p_message->to_string());
			g_recorder.record(m_label + ":format:" + format(p_message));
			(void) send(p_message->sender(), "reply from " + m_label);
		}
		void default_action() override {
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		std::string m_label;
	};

	// Sends "hello" by name on the network once its environment knows p_containers other containers, then records the
	// replies.
	struct Pinger final : cam::Agent {
		Pinger(const std::string& p_name, std::string p_target, const std::size_t p_containers) :
				Agent(p_name),
				m_target(std::move(p_target)),
				m_containers(p_containers) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(name() + ":received:" + p_message->to_string());
			g_recorder.record(name() + ":format:" + format(p_message));
		}
		void default_action() override {
			if (!m_sent && environment()->environments().size() >= m_containers) {
				cam::SendOptions l_options;
				l_options.m_scope = cam::Scope::Network;
				m_sent = true;
				if (!send_by_name(m_target, std::string("hello"), l_options)) {
					g_recorder.record(name() + ":refused");
				}
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		std::string m_target;
		std::size_t m_containers;
		bool m_sent = false;
	};

	// Environment recording its transport hooks (simulation thread).
	struct TestEnvironment final : cam::Environment {
		explicit TestEnvironment(std::string p_label) :
				Environment({.m_turns = 0, .m_mode = Mode::Sequential, .m_delay_after_turn = TURN_DELAY_MS}),
				m_label(std::move(p_label)) {}

	protected:
		void on_transport_event(const cam::TransportEvent p_event) override {
			g_recorder.record(m_label + ":transport:" + to_string(p_event));
		}
		void on_environment_joined(const cam::EnvironmentInfo& p_info) override {
			g_recorder.record(m_label + ":joined:" + p_info.m_name);
		}
		void on_environment_left(const cam::EnvironmentInfo& p_info) override {
			g_recorder.record(m_label + ":left:" + p_info.m_name);
		}
		void on_delivery_failure(const cam::Error& p_error) override {
			g_recorder.record(m_label + ":failure:" + to_string(p_error.m_code));
		}

	private:
		std::string m_label;
	};

	// A container of this process on the relay
	cam::Result<void> connect(cam::Environment& p_environment, const cam::test::ActressMasRelay& p_relay,
							  const std::string& p_container) {
		const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::ActressMas,
										   .m_port = static_cast<std::uint16_t>(p_relay.port()),
										   .m_container = p_container};
		if (auto l_result = p_environment.set_network(l_network); !l_result) {
			return l_result;
		}
		return p_environment.connect();
	}

	// A transport of its own, with no environment, on the relay
	std::shared_ptr<cam::transport::ActressMasTransport> open_transport(const cam::test::ActressMasRelay& p_relay,
																		const std::string& p_container) {
		cam::transport::TransportConfig l_config;
		l_config.m_endpoint = "127.0.0.1:" + std::to_string(p_relay.port());
		auto l_transport = std::make_shared<cam::transport::ActressMasTransport>(
			l_config, cam::transport::ActressMasOptions{p_container});
		if (!l_transport->open()) {
			return nullptr;
		}
		return l_transport;
	}

	// Runs the environments in threads until the condition holds or the deadline passes.
	template<typename Predicate>
	bool run_until(std::vector<cam::Environment*> p_environments, Predicate p_predicate,
				   const std::chrono::milliseconds p_timeout) {
		g_stop_keepers = false;
		std::vector<std::thread> l_threads;
		for (cam::Environment* l_environment: p_environments) {
			l_threads.emplace_back(&cam::Environment::start, l_environment);
		}
		const bool l_result = cam::test::wait_until(p_predicate, p_timeout);
		g_stop_keepers = true;
		for (auto& l_thread: l_threads) {
			l_thread.join();
		}
		return l_result;
	}

	bool recorded_prefix(const std::string& p_prefix) {
		for (const auto& l_entry: g_recorder.entries()) {
			if (l_entry.rfind(p_prefix, 0) == 0) {
				return true;
			}
		}
		return false;
	}

	std::size_t count_prefix(const std::string& p_prefix) {
		std::size_t l_count = 0;
		for (const auto& l_entry: g_recorder.entries()) {
			if (l_entry.rfind(p_prefix, 0) == 0) {
				l_count++;
			}
		}
		return l_count;
	}

	// A frame whose header is valid and whose body is not: its base64 decodes to zeros, which no record starts with
	std::vector<std::uint8_t> unreadable_frame() {
		auto l_frame = cam::transport::ActressMasCodec::encode_frame(
			{"Server", "Solo", std::string(cam::transport::ActressMasCodec::INFORM_CONTAINERS), ""});
		for (std::size_t i = cam::transport::ActressMasCodec::HEADER_SIZE; i < l_frame.size(); i++) {
			l_frame[i] = (i - cam::transport::ActressMasCodec::HEADER_SIZE) % 2 == 0 ? 0x41 : 0x00;
		}
		return l_frame;
	}

}  // namespace

TEST_SUITE("actressmas") {

	TEST_CASE("a container sees the others from the list of the server, and sees them leave") {
		g_recorder.clear();
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		TestEnvironment l_env_2("C2");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		REQUIRE(connect(l_env_2, l_relay, "Container2"));
		l_env_1.add<Keeper>("keeper-1");
		l_env_2.add<Keeper>("keeper-2");

		const bool l_joined = run_until(
			{&l_env_1, &l_env_2},
			[] { return g_recorder.contains("C1:joined:Container2") && g_recorder.contains("C2:joined:Container1"); },
			10s);
		CHECK(l_joined);
		CHECK(g_recorder.contains("C1:transport:connected"));

		REQUIRE(l_env_2.disconnect());
		l_env_1.add<Keeper>("keeper-1b");
		const bool l_left = run_until({&l_env_1}, [] { return g_recorder.contains("C1:left:Container2"); }, 10s);
		CHECK(l_left);
		REQUIRE(l_env_1.disconnect());
	}

	TEST_CASE("a message by name@container reaches that container only, and the reply by identifier comes back") {
		g_recorder.clear();
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		TestEnvironment l_env_2("C2");
		TestEnvironment l_env_3("C3");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		REQUIRE(connect(l_env_2, l_relay, "Container2"));
		REQUIRE(connect(l_env_3, l_relay, "Container3"));
		l_env_1.add<Pinger>("ping", "pong@Container2", 0);
		l_env_1.add<Keeper>("keeper-1");
		l_env_2.add<Responder>("pong", "C2");
		l_env_2.add<Keeper>("keeper-2");
		l_env_3.add<Responder>("pong", "C3");
		l_env_3.add<Keeper>("keeper-3");

		const bool l_answered =
			run_until({&l_env_1, &l_env_2, &l_env_3}, [] { return recorded_prefix("ping:received:"); }, 10s);
		CHECK(l_answered);
		CHECK(count_prefix("C2:pong:received:") == 1);
		CHECK(count_prefix("C3:pong:received:") == 0);
		CHECK(g_recorder.contains("C2:pong:received:hello"));
		CHECK(g_recorder.contains("ping:received:reply from C2"));
		// A remote sender is "name@container", as in C#, both ways
		CHECK(g_recorder.contains("C2:format:[ping@Container1 -> pong]: hello"));
		CHECK(g_recorder.contains("ping:format:[pong@Container2 -> ping]: reply from C2"));
		CHECK(l_env_1.statistics().m_rejected == 0);
		CHECK(l_env_2.statistics().m_rejected == 0);
		REQUIRE(l_env_1.disconnect());
		REQUIRE(l_env_2.disconnect());
		REQUIRE(l_env_3.disconnect());
	}

	TEST_CASE(
		"a message by name without a container goes to every other container, and only the one with that agent delivers it") {
		g_recorder.clear();
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		TestEnvironment l_env_2("C2");
		TestEnvironment l_env_3("C3");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		REQUIRE(connect(l_env_2, l_relay, "Container2"));
		REQUIRE(connect(l_env_3, l_relay, "Container3"));
		l_env_1.add<Pinger>("ping", "pong", 2);
		l_env_1.add<Keeper>("keeper-1");
		l_env_2.add<Responder>("pong", "C2");
		l_env_2.add<Keeper>("keeper-2");
		l_env_3.add<Responder>("other", "C3");
		l_env_3.add<Keeper>("keeper-3");

		const bool l_answered =
			run_until({&l_env_1, &l_env_2, &l_env_3}, [] { return recorded_prefix("ping:received:"); }, 10s);
		CHECK(l_answered);
		CHECK(count_prefix("C2:pong:received:") == 1);
		CHECK_FALSE(recorded_prefix("C3:other:received:"));
		CHECK_FALSE(recorded_prefix("C3:format:"));
		std::vector<std::string> l_receivers;
		for (const auto& l_message: l_relay.relayed()) {
			if (l_message.m_sender == "Container1") {
				l_receivers.push_back(l_message.m_receiver);
			}
		}
		std::sort(l_receivers.begin(), l_receivers.end());
		CHECK(l_receivers == std::vector<std::string>{"Container2", "Container3"});
		REQUIRE(l_env_1.disconnect());
		REQUIRE(l_env_2.disconnect());
		REQUIRE(l_env_3.disconnect());
	}

	TEST_CASE("an agent asks an agent of another container, which replies to the sender it reads") {
		g_recorder.clear();
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		TestEnvironment l_env_2("C2");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		REQUIRE(connect(l_env_2, l_relay, "Container2"));
		// Asks whoever writes to it
		struct Asker final : cam::Agent {
			using Agent::Agent;
			void action(const cam::MessagePointer& p_message) override {
				g_recorder.record("asker:action:" + p_message->to_string());
				if (p_message->to_string() == "hello") {
					ask(p_message->sender(), "question", 200, [](const Replies& p_replies) {
						g_recorder.record("asker:replies:" + std::to_string(p_replies.size()) +
										  (p_replies.empty() ? "" : ":" + p_replies.front()->to_string()));
					});
				}
			}
		};
		// Replies as an agent of the C# does: by name, to the sender it reads
		struct Answerer final : cam::Agent {
			using Agent::Agent;
			bool m_greeted = false;
			void action(const cam::MessagePointer& p_message) override {
				g_recorder.record("answerer:read:" + p_message->sender_name());
				(void) send_by_name(p_message->sender_name(), "answer", {.m_scope = cam::Scope::Network});
			}
			void default_action() override {
				if (!m_greeted && !environment()->environments().empty()) {
					m_greeted = true;
					(void) send_by_name("asker@Container1", "hello", {.m_scope = cam::Scope::Network});
				}
			}
		};
		l_env_1.add<Asker>("asker");
		l_env_1.add<Keeper>("keeper-1");
		l_env_2.add<Answerer>("answerer");
		l_env_2.add<Keeper>("keeper-2");
		std::thread l_ender([&] {
			(void) cam::test::wait_until([] { return recorded_prefix("asker:replies:"); }, 8s);
			l_env_1.stop();
			l_env_2.stop();
		});
		(void) run_until({&l_env_1, &l_env_2}, [] { return recorded_prefix("asker:replies:"); }, 8s);
		l_ender.join();
		CHECK(g_recorder.contains("asker:replies:1:answer"));
		CHECK_FALSE(g_recorder.contains("asker:action:answer"));
		// The address of the question, not the name of the agent that asks
		CHECK(recorded_prefix("answerer:read:"));
		CHECK_FALSE(g_recorder.contains("answerer:read:asker@Container1"));
		REQUIRE(l_env_1.disconnect());
		REQUIRE(l_env_2.disconnect());
	}

	TEST_CASE("a conversation crosses both ways, and so does a text of 400 000 characters") {
		g_recorder.clear();
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		TestEnvironment l_env_2("C2");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		REQUIRE(connect(l_env_2, l_relay, "Container2"));
		struct Caller final : cam::Agent {
			using Agent::Agent;
			bool m_called = false;
			void action(const cam::MessagePointer& p_message) override {
				g_recorder.record("caller:" + p_message->conversation_id() + ":" +
								  std::to_string(p_message->as_text().size()));
			}
			void default_action() override {
				if (!m_called && !environment()->environments().empty()) {
					m_called = true;
					(void) send_by_name("clerk@Container2", std::string(400000, 'x'),
										{.m_scope = cam::Scope::Network, .m_conversation_id = "order 12"});
				}
			}
		};
		struct Clerk final : cam::Agent {
			using Agent::Agent;
			void action(const cam::MessagePointer& p_message) override {
				g_recorder.record("clerk:" + p_message->conversation_id());
				(void) send(p_message->sender(), p_message->as_text(),
							{.m_conversation_id = p_message->conversation_id()});
			}
		};
		l_env_1.add<Caller>("caller");
		l_env_1.add<Keeper>("keeper-1");
		l_env_2.add<Clerk>("clerk");
		l_env_2.add<Keeper>("keeper-2");
		std::thread l_ender([&] {
			(void) cam::test::wait_until([] { return recorded_prefix("caller:"); }, 8s);
			l_env_1.stop();
			l_env_2.stop();
		});
		(void) run_until({&l_env_1, &l_env_2}, [] { return recorded_prefix("caller:"); }, 8s);
		l_ender.join();
		CHECK(g_recorder.contains("clerk:order 12"));
		CHECK(g_recorder.contains("caller:order 12:400000"));
		CHECK(l_env_1.is_connected());
		CHECK(l_env_2.is_connected());
		REQUIRE(l_env_1.disconnect());
		REQUIRE(l_env_2.disconnect());
	}

	TEST_CASE("a container takes no agent and answers no request: said at once") {
		g_recorder.clear();
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		const auto l_other = open_transport(l_relay, "Container2");
		REQUIRE(l_other);
		// Tries to leave for the other container
		struct Traveler final : cam::Agent {
			using Agent::Agent;
			void default_action() override {
				const auto l_target = find_environment("Container2");
				if (!l_target) {
					return;
				}
				const auto l_move = move(*l_target);
				g_recorder.record(std::string("traveler:") + (can_move(*l_target) ? "may" : "may not") + ":" +
								  (l_move ? "leaves" : to_string(l_move.error().m_code)));
				stop();
			}
		};
		l_env_1.add<Traveler>("traveler");
		l_env_1.add<Keeper>("keeper-1");
		(void) run_until({&l_env_1}, [] { return recorded_prefix("traveler:"); }, 8s);
		CHECK(g_recorder.contains("traveler:may not:not supported"));

		const auto l_id = l_env_1.wait_for_environment("Container2", 1s);
		REQUIRE(l_id);
		auto l_answer = l_env_1.ask_environment(*l_id, {{"cam-admin", 1}, {"op", "agents"}}, 60s);
		REQUIRE(l_answer.wait_for(0s) == std::future_status::ready);
		const auto l_refusal = l_answer.get();
		REQUIRE_FALSE(l_refusal);
		CHECK(l_refusal.error().m_code == cam::ErrorCode::NotSupported);
		REQUIRE(l_env_1.disconnect());
		REQUIRE(l_other->close(1s));
	}

	TEST_CASE("an environment says that its connection is lost") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		CHECK(l_env_1.is_connected());
		l_relay.stop();
		CHECK(cam::test::wait_until([&] { return !l_env_1.is_connected(); }, 5s));
		CHECK_FALSE(l_env_1.set_network({}));  // still joined: it leaves first
		REQUIRE(l_env_1.disconnect());
		CHECK(l_env_1.set_network({}));
	}

	TEST_CASE("a name the server already holds is refused when connecting") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		TestEnvironment l_env_1("C1");
		TestEnvironment l_env_2("C1bis");
		REQUIRE(connect(l_env_1, l_relay, "Container1"));
		const auto l_refused = connect(l_env_2, l_relay, "Container1");
		REQUIRE_FALSE(l_refused);
		CHECK(l_refused.error().m_code == cam::ErrorCode::InvalidConfiguration);
		REQUIRE(l_env_1.disconnect());
	}

	TEST_CASE("a network or a URL without a container name is refused before anything opens") {
		TestEnvironment l_env("C");
		REQUIRE(l_env.set_network({.m_protocol = cam::Protocol::ActressMas}));
		const auto l_result = l_env.connect();
		REQUIRE_FALSE(l_result);
		CHECK(l_result.error().m_code == cam::ErrorCode::InvalidConfiguration);
		const auto l_url = cam::transport::open("actressmas://127.0.0.1:5000");
		REQUIRE_FALSE(l_url);
		CHECK(l_url.error().m_code == cam::ErrorCode::InvalidConfiguration);
	}

	TEST_CASE("the loss of the server disconnects the container, and the publications that follow are refused") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		auto l_transport = open_transport(l_relay, "Solo");
		REQUIRE(l_transport);
		cam::transport::Endpoint l_endpoint(cam::generate_uuid(), cam::EndpointConfig{});
		REQUIRE(l_endpoint.attach(l_transport));
		CHECK(l_transport->is_connected());

		l_relay.stop();
		CHECK(cam::test::wait_until([&] { return !l_transport->is_connected(); }, 5s));
		const auto l_events = l_endpoint.take_events();
		CHECK(std::find(l_events.begin(), l_events.end(), cam::TransportEvent::Disconnected) != l_events.end());
		cam::transport::Envelope l_message = l_endpoint.make_envelope(cam::transport::EnvelopeKind::Message);
		l_message.m_target_kind = cam::transport::TargetKind::Name;
		l_message.m_target_name = "pong@Container2";
		const auto l_result =
			l_transport->publish(l_endpoint, l_endpoint.address(cam::transport::AddressKind::AllIn), l_message);
		REQUIRE_FALSE(l_result);
		CHECK(l_result.error().m_code == cam::ErrorCode::NotConnected);
		REQUIRE(l_endpoint.detach());
	}

	TEST_CASE("what the protocol cannot carry is refused, and the presence of the environment is absorbed") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		auto l_transport = open_transport(l_relay, "Solo");
		REQUIRE(l_transport);
		cam::transport::Endpoint l_endpoint(cam::generate_uuid(), cam::EndpointConfig{});
		REQUIRE(l_endpoint.attach(l_transport));
		const cam::transport::Address l_all = l_endpoint.address(cam::transport::AddressKind::AllIn);

		// A second environment on the same container
		cam::transport::Endpoint l_second(cam::generate_uuid(), cam::EndpointConfig{});
		const auto l_second_attach = l_second.attach(l_transport);
		REQUIRE_FALSE(l_second_attach);
		CHECK(l_second_attach.error().m_code == cam::ErrorCode::NotSupported);

		// The presence of the environment: the server keeps the list
		cam::transport::Envelope l_presence = l_endpoint.make_envelope(cam::transport::EnvelopeKind::Presence);
		CHECK(l_transport->publish(
			l_endpoint, l_endpoint.address(cam::transport::AddressKind::EnvPresence, l_endpoint.environment_id()),
			l_presence));

		// Migration
		cam::transport::Envelope l_offer = l_endpoint.make_envelope(cam::transport::EnvelopeKind::AgentOffer);
		const auto l_moved = l_transport->publish(l_endpoint, l_all, l_offer);
		REQUIRE_FALSE(l_moved);
		CHECK(l_moved.error().m_code == cam::ErrorCode::NotSupported);

		// Broadcast and fragment of a name
		for (const cam::transport::TargetKind l_kind:
			 {cam::transport::TargetKind::Broadcast, cam::transport::TargetKind::Fragment}) {
			cam::transport::Envelope l_message = l_endpoint.make_envelope(cam::transport::EnvelopeKind::Message);
			l_message.m_target_kind = l_kind;
			l_message.m_target_name = "pong";
			const auto l_result = l_transport->publish(l_endpoint, l_all, l_message);
			REQUIRE_FALSE(l_result);
			CHECK(l_result.error().m_code == cam::ErrorCode::NotSupported);
		}

		// A name without container, while no other container is there; an identifier never met
		cam::transport::Envelope l_by_name = l_endpoint.make_envelope(cam::transport::EnvelopeKind::Message);
		l_by_name.m_target_kind = cam::transport::TargetKind::Name;
		l_by_name.m_target_name = "pong";
		const auto l_nobody = l_transport->publish(l_endpoint, l_all, l_by_name);
		REQUIRE_FALSE(l_nobody);
		CHECK(l_nobody.error().m_code == cam::ErrorCode::UnknownDestination);

		// An empty name, once another container is there: "@Other" is not an address
		auto l_other = open_transport(l_relay, "Other");
		REQUIRE(l_other);
		cam::transport::Envelope l_no_name = l_by_name;
		l_no_name.m_target_name.clear();
		cam::Result<void> l_refused;
		CHECK(cam::test::wait_until(
			[&] {
				l_refused = l_transport->publish(l_endpoint, l_all, l_no_name);
				return !l_refused && l_refused.error().m_message.find("@Other") != std::string::npos;
			},
			5s));
		REQUIRE_FALSE(l_refused);
		CHECK(l_refused.error().m_code == cam::ErrorCode::UnknownDestination);
		REQUIRE(l_other->close(1s));
		cam::transport::Envelope l_by_id = l_endpoint.make_envelope(cam::transport::EnvelopeKind::Message);
		l_by_id.m_target_kind = cam::transport::TargetKind::Id;
		l_by_id.m_target_id = "0123456789abcde";
		const auto l_unknown = l_transport->publish(
			l_endpoint, l_endpoint.address(cam::transport::AddressKind::EnvIn, cam::generate_uuid()), l_by_id);
		REQUIRE_FALSE(l_unknown);
		CHECK(l_unknown.error().m_code == cam::ErrorCode::UnknownDestination);
		REQUIRE(l_endpoint.detach());
		REQUIRE(l_transport->close(1s));
	}

	TEST_CASE("an unreadable frame is counted and skipped; a broken header closes the connection") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		auto l_transport = open_transport(l_relay, "Solo");
		REQUIRE(l_transport);

		REQUIRE(l_relay.send_raw("Solo", unreadable_frame()));
		CHECK(cam::test::wait_until([&] { return l_transport->malformed() == 1; }, 5s));
		CHECK(l_transport->is_connected());

		// An agent of the C# cannot run here: it is refused and counted
		const auto l_move = cam::transport::ActressMasCodec::encode_frame(
			{"Other", "Solo", std::string(cam::transport::ActressMasCodec::REQUEST_MOVE_AGENT), "AAAA"});
		REQUIRE(l_relay.send_raw("Solo", l_move));
		CHECK(cam::test::wait_until([&] { return l_transport->refused_moves() == 1; }, 5s));
		CHECK(l_transport->is_connected());

		// Too large to be kept: read, counted, and what follows is understood
		auto l_large = unreadable_frame();
		l_large.resize(std::size_t{5} << 20, 0x41);
		for (std::size_t i = 0; i < 4; i++) {
			l_large[2 + i] = static_cast<std::uint8_t>(l_large.size() >> (24 - 8 * i));
		}
		REQUIRE(l_relay.send_raw("Solo", l_large));
		REQUIRE(l_relay.send_raw("Solo", l_move));
		CHECK(cam::test::wait_until([&] { return l_transport->refused_moves() == 2; }, 5s));
		CHECK(l_transport->malformed() == 2);
		CHECK(l_transport->is_connected());

		auto l_broken = unreadable_frame();
		l_broken[1] = 0xFE;  // not the marker 01 FF
		REQUIRE(l_relay.send_raw("Solo", l_broken));
		CHECK(cam::test::wait_until([&] { return !l_transport->is_connected(); }, 5s));
		CHECK(l_transport->malformed() == 3);
		REQUIRE(l_transport->close(1s));
	}

#if !defined(_WIN32)
	TEST_CASE("a process with more than a thousand open files connects") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		rlimit l_before{};
		REQUIRE(getrlimit(RLIMIT_NOFILE, &l_before) == 0);
		constexpr int FILES = 1100;  // past the 1024 descriptors a fd_set holds
		rlimit l_raised = l_before;
		l_raised.rlim_cur = std::max<rlim_t>(l_before.rlim_cur, FILES + 200);
		if (setrlimit(RLIMIT_NOFILE, &l_raised) != 0) {
			MESSAGE("skipped: the system allows no more open files");
			return;
		}
		std::vector<int> l_files;
		while (l_files.empty() || l_files.back() < FILES) {
			const int l_file = dup(STDERR_FILENO);
			REQUIRE(l_file >= 0);
			l_files.push_back(l_file);
		}
		auto l_transport = open_transport(l_relay, "Solo");
		for (const int l_file: l_files) {
			::close(l_file);
		}
		REQUIRE(l_transport);
		CHECK(l_transport->is_connected());
		REQUIRE(l_transport->close(1s));
		CHECK(setrlimit(RLIMIT_NOFILE, &l_before) == 0);
	}
#endif

	TEST_CASE("close keeps to its deadline") {
		cam::test::ActressMasRelay l_relay;
		REQUIRE(l_relay.start());
		auto l_transport = open_transport(l_relay, "Solo");
		REQUIRE(l_transport);
		const auto l_start = std::chrono::steady_clock::now();
		REQUIRE(l_transport->close(200ms));
		CHECK(std::chrono::steady_clock::now() - l_start < 2s);
		CHECK_FALSE(l_transport->is_connected());
	}
}

int main(int argc, char** argv) {
	doctest::Context l_context(argc, argv);
	return l_context.run();
}
