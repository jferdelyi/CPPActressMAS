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

// Network behaviour through the Zenoh transport: two peers of this process on the same meeting point of 127.0.0.1
// (the first listens on it, the other connects to it), no multicast scouting, no router. Delivery to a remote
// agent, discovery and presence by liveliness, a late joiner that learns the agents at once, migration
// there and back, isolation of two namespaces, clean departure. Skips with exit code 77 when this build
// has no Zenoh transport (CTest SKIP_RETURN_CODE). Every wait is a condition with a deadline.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <transport/all/Transports.h>
#include <CPPActressMAS/util/Identifier.h>

#include "MemoryAdapter.hpp"
#include "Peer.hpp"
#include "PeerProcess.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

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

	// Records the messages it receives; stops with the keepers.
	struct Receiver final : cam::Agent {
		explicit Receiver(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(get_name() + ":" + p_message->to_string());
			g_recorder.record("format:" + format(p_message));
		}
		void default_action() override {
			if (g_stop_keepers.load()) {
				stop();
			}
		}
	};

	// Sends one message by id to a remote agent, retrying every turn until the directory knows it, and
	// records the number of attempts.
	struct RemoteSender final : cam::Agent {
		RemoteSender(const std::string& p_name, cam::AgentId p_target_id) : Agent(p_name), m_target_id(p_target_id) {}
		void default_action() override {
			if (!m_sent) {
				++m_attempts;
				if (send(m_target_id, json("hello from afar"))) {
					m_sent = true;
					g_recorder.record(get_name() + ":sent:" + std::to_string(m_attempts));
				}
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		cam::AgentId m_target_id;
		bool m_sent = false;
		int m_attempts = 0;
	};

	// Sends "o0", "o1"... p_total texts by id, in order: as many per turn as the transport takes, and from the first
	// refused one again at the next turn (the directory may not know the receiver yet); stops with the keepers.
	struct OrderedSender final : cam::Agent {
		OrderedSender(const std::string& p_name, cam::AgentId p_target_id, const int p_total) :
				Agent(p_name),
				m_target_id(p_target_id),
				m_total(p_total) {}
		void default_action() override {
			while (m_next < m_total && send(m_target_id, "o" + std::to_string(m_next))) {
				m_next++;
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		cam::AgentId m_target_id;
		int m_total;
		int m_next = 0;
	};

	// The texts a receiver recorded, in their order of arrival
	std::vector<std::string> received_by(const std::string& p_receiver) {
		std::vector<std::string> l_texts;
		for (const auto& l_entry: g_recorder.entries()) {
			if (l_entry.rfind(p_receiver + ":", 0) == 0) {
				l_texts.push_back(l_entry.substr(p_receiver.size() + 1));
			}
		}
		return l_texts;
	}

	// Records "<name>:ready" at its second turn: the agents added with it are inserted and announced.
	struct Beacon final : cam::Agent {
		explicit Beacon(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			if (++m_turns == 2) {
				g_recorder.record(get_name() + ":ready");
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		int m_turns = 0;
	};

	// Broadcasts "wave" on the network at its second turn.
	struct Waver final : cam::Agent {
		explicit Waver(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			if (!m_done) {
				m_done = true;
				cam::transport::SendOptions l_options;
				l_options.m_scope = cam::transport::Scope::Network;
				(void) broadcast(json("wave"), l_options);
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		bool m_done = false;
	};

	// Broadcasts "w0", "w1"... on the network, one per turn, and records each one; stops with the keepers.
	struct Streamer final : cam::Agent {
		explicit Streamer(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			cam::transport::SendOptions l_options;
			l_options.m_scope = cam::transport::Scope::Network;
			const std::string l_text = "w" + std::to_string(m_next++);
			(void) broadcast(l_text, l_options);
			g_recorder.record(get_name() + ":" + l_text);
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		int m_next = 0;
	};

	// Broadcasts fifty texts on the network at every turn, without recording them; stops with the keepers.
	struct Flooder final : cam::Agent {
		explicit Flooder(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			cam::transport::SendOptions l_options;
			l_options.m_scope = cam::transport::Scope::Network;
			for (int i = 0; i < 50; i++) {
				(void) broadcast("flood", l_options);
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}
	};

	// Records every online environment it sees, once.
	struct Watcher final : cam::Agent {
		explicit Watcher(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			for (const auto& l_environment: get_environment()->environments()) {
				if (l_environment.m_online &&
					std::find(m_seen.begin(), m_seen.end(), l_environment.m_id) == m_seen.end()) {
					m_seen.push_back(l_environment.m_id);
					g_recorder.record(get_name() + ":seen:" + l_environment.m_name);
				}
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		std::vector<std::string> m_seen;
	};

	// Travels to the other environment and back, carrying a counter, then reports.
	struct Traveler final : cam::Agent {
		explicit Traveler(const std::string& p_name) : Agent(p_name) {}
		Traveler(const std::string& p_name, std::string p_home_id, std::string p_away_id) :
				Agent(p_name),
				m_home_id(std::move(p_home_id)),
				m_away_id(std::move(p_away_id)) {}
		void setup() override { g_recorder.record(get_name() + ":setup@" + get_environment()->get_id()); }
		void default_action() override {
			// The counter follows the agent: one per successful move, one at the end (attempts do not count).
			if (m_hops == 0) {
				if (move(m_away_id)) {
					m_hops = 1;
					++m_counter;
				}
			} else if (m_hops == 1) {
				if (move(m_home_id)) {
					m_hops = 2;
					++m_counter;
				}
			} else {
				++m_counter;
				g_recorder.record(get_name() + ":done@" + get_environment()->get_id() +
								  " counter=" + std::to_string(m_counter));
				stop();
			}
		}
		[[nodiscard]] json save_state() const override {
			return {{"home", m_home_id}, {"away", m_away_id}, {"hops", m_hops}, {"counter", m_counter}};
		}
		void load_state(const json& p_state) override {
			m_home_id = p_state.at("home").get<std::string>();
			m_away_id = p_state.at("away").get<std::string>();
			m_hops = p_state.at("hops").get<int>();
			m_counter = p_state.at("counter").get<int>();
		}

	private:
		std::string m_home_id;
		std::string m_away_id;
		int m_hops = 0;
		int m_counter = 0;
	};

	// Environment recording its transport hooks (simulation thread).
	struct TestEnvironment final : cam::Environment {
		explicit TestEnvironment(std::string p_label) :
				Environment({.m_turns = 0,
							 .m_mode = Mode::Sequential,
							 .m_delay_after_turn = TURN_DELAY_MS,
							 .m_endpoint = {.m_name = p_label}}),
				m_label(std::move(p_label)) {}

	protected:
		void on_transport_event(const cam::transport::TransportEvent p_event) override {
			g_recorder.record(m_label + ":transport:" + to_string(p_event));
		}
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

	// One peer per environment on a port of 127.0.0.1: the first listens on it, the others connect to it.
	cam::NetworkConfig zenoh(const std::uint16_t p_port, const std::string& p_namespace = "default",
							 const cam::Codec p_codec = cam::Codec::Protobuf) {
		return {.m_protocol = cam::Protocol::Zenoh, .m_port = p_port, .m_namespace = p_namespace, .m_codec = p_codec};
	}

	// Through a factory of the environment: a Zenoh session of its own, without the loopback of the process beside it,
	// so that two environments of this process talk through Zenoh.
	cam::transport::Result<void> connect(cam::Environment& p_environment, cam::NetworkConfig p_network) {
		p_environment.set_transport_factory([](const std::string& p_url, cam::transport::TransportConfig p_config) {
			return cam::transport::open_unshared(p_url, std::move(p_config));
		});
		if (auto l_result = p_environment.set_network(std::move(p_network)); !l_result) {
			return l_result;
		}
		return p_environment.connect();
	}

	// Without a factory: Zenoh, and the loopback of the process beside it.
	cam::transport::Result<void> connect_beside(cam::Environment& p_environment, cam::NetworkConfig p_network) {
		if (auto l_result = p_environment.set_network(std::move(p_network)); !l_result) {
			return l_result;
		}
		return p_environment.connect();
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

	// This program, started again as a peer: --peer serve <port> <namespace>
	std::string g_self;

	// serve: the peer meets the test only through Zenoh; serve-machine: through the loopback of the machine too
	std::string peer_command(const std::uint16_t p_port, const std::string& p_namespace,
							 const std::string& p_scenario = "serve") {
		return "\"" + g_self + "\" --peer " + p_scenario + " " + std::to_string(p_port) + " " + p_namespace;
	}

	// The peer mode of this program
	int run_peer(const std::string& p_scenario, const std::string& p_port, const std::string& p_namespace) {
		if (p_scenario != "serve" && p_scenario != "serve-machine") {
			std::cout << "unknown peer scenario: " << p_scenario << std::endl;
			return 2;
		}
		if (p_scenario == "serve") {
			cam::test::peer::
				leave_machine_bus();  // this test is about the network: the two processes meet only through it
		}
		return cam::test::peer::serve<Traveler>(zenoh(static_cast<std::uint16_t>(std::stoi(p_port)), p_namespace),
												g_recorder, g_stop_keepers);
	}

	// The environment of the test seen from it, by name
	std::optional<cam::transport::EnvironmentInfo> environment_named(const cam::Environment& p_environment,
																	 const std::string& p_name) {
		for (const auto& l_info: p_environment.environments()) {
			if (l_info.m_name == p_name) {
				return l_info;
			}
		}
		return std::nullopt;
	}

	int attempts_of(const std::string& p_name) {
		for (const auto& l_entry: g_recorder.entries()) {
			const std::string l_prefix = p_name + ":sent:";
			if (l_entry.rfind(l_prefix, 0) == 0) {
				return std::stoi(l_entry.substr(l_prefix.size()));
			}
		}
		return -1;
	}

} // namespace

TEST_SUITE("zenoh") {

	TEST_CASE("the envelope codec is chosen by the network, per namespace") {
		std::uint16_t l_port = 17452;
		for (const auto& [l_name, l_codec]:
			 {std::pair{"compact", cam::Codec::Compact}, std::pair{"json", cam::Codec::Json}}) {
			CAPTURE(l_name);
			g_recorder.clear();
			TestEnvironment l_env_a("A");
			TestEnvironment l_env_b("B");
			const std::string l_namespace = std::string("cam-test-codec-") + l_name;
			REQUIRE(connect(l_env_a, zenoh(l_port, l_namespace, l_codec)));
			REQUIRE(connect(l_env_b, zenoh(l_port, l_namespace, l_codec)));
			const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
			l_env_b.add<Keeper>("keeper-b");
			l_env_a.add<RemoteSender>("sender", l_receiver);
			l_env_a.add<Keeper>("keeper-a");
			const bool l_delivered = run_until(
				{&l_env_b, &l_env_a}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
			CHECK(l_delivered);
			CHECK(l_env_b.statistics().m_rejected == 0);
			REQUIRE(l_env_a.disconnect());
			REQUIRE(l_env_b.disconnect());
			l_port++;
		}
		// An unknown codec, named in a URL of the facade, is refused before anything opens.
		const auto l_unknown = cam::transport::open("zenoh://?listen=tcp/127.0.0.1:17454&ns=cam-test-codec&codec=cbor");
		REQUIRE_FALSE(l_unknown);
		CHECK(l_unknown.error().m_code == cam::transport::ErrorCode::UnsupportedCodec);
	}

	TEST_CASE("a message sent by id to an agent of another peer is delivered") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, zenoh(17447, "cam-test-delivery")));
		REQUIRE(connect(l_env_b, zenoh(17447, "cam-test-delivery")));

		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");

		const bool l_delivered =
			run_until({&l_env_b, &l_env_a}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		CHECK(l_delivered);
		CHECK(g_recorder.count_of("receiver:\"hello from afar\"") == 1);
		CHECK(g_recorder.contains(
			"format:[sender -> receiver]: \"hello from afar\""));  // the name of the sender crossed the peers
		CHECK(l_env_a.statistics().m_sent >= 1);
		CHECK(l_env_b.statistics().m_delivered >= 1);
		CHECK(l_env_b.statistics().m_rejected == 0);
		CHECK(g_recorder.contains("A:transport:connected"));
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("the messages of one sender reach another peer in the order they were sent") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, zenoh(17460, "cam-test-order")));
		REQUIRE(connect(l_env_b, zenoh(17460, "cam-test-order")));

		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<OrderedSender>("sender", l_receiver, 200);
		l_env_a.add<Keeper>("keeper-a");

		const bool l_all = run_until({&l_env_b, &l_env_a}, [] { return received_by("receiver").size() >= 200; }, 30s);
		CHECK(l_all);
		const auto l_received = received_by("receiver");
		REQUIRE(l_received.size() == 200);
		for (int i = 0; i < 200; i++) {
			CHECK(l_received[i] == "o" + std::to_string(i));
		}
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("peers discover each other by liveliness and see a clean departure") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, zenoh(17448, "cam-test-discovery")));
		REQUIRE(connect(l_env_b, zenoh(17448, "cam-test-discovery")));
		l_env_a.add<Watcher>("watcher-a");
		l_env_b.add<Watcher>("watcher-b");

		const bool l_seen = run_until(
			{&l_env_a, &l_env_b},
			[] { return g_recorder.contains("watcher-a:seen:B") && g_recorder.contains("watcher-b:seen:A"); }, 15s);
		CHECK(l_seen);
		CHECK(g_recorder.contains("A:joined:B"));
		CHECK(g_recorder.contains("B:joined:A"));
		REQUIRE(l_env_b.disconnect());  // its liveliness token goes
		l_env_a.add<Keeper>("keeper-a");
		const bool l_left = run_until({&l_env_a}, [] { return g_recorder.contains("A:left:B"); }, 15s);
		CHECK(l_left);
		REQUIRE(l_env_a.disconnect());
	}

	TEST_CASE("a late joiner learns the agents of a running peer from the presence it answers") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_c("C");
		REQUIRE(connect(l_env_a, zenoh(17449, "cam-test-late")));
		const cam::AgentId l_receiver = l_env_a.add<Receiver>("receiver");
		l_env_a.add<Beacon>("beacon");
		// A runs alone first: its presence, with the receiver, is what the newcomer must get.
		g_stop_keepers = false;
		std::thread l_thread_a(&cam::Environment::start, &l_env_a);
		const bool l_alone = cam::test::wait_until([] { return g_recorder.contains("beacon:ready"); }, 5s);
		CHECK(l_alone);

		REQUIRE(connect(l_env_c, zenoh(17449, "cam-test-late")));
		l_env_c.add<RemoteSender>("sender", l_receiver);
		l_env_c.add<Keeper>("keeper-c");
		std::thread l_thread_c(&cam::Environment::start, &l_env_c);
		const bool l_delivered =
			cam::test::wait_until([] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		g_stop_keepers = true;
		l_thread_c.join();
		l_thread_a.join();
		CHECK(l_delivered);
		// The directory came from the presence answered by A, not from a directory event (none was sent).
		CHECK(attempts_of("sender") >= 1);
		CHECK(attempts_of("sender") <= 10);
		CHECK(g_recorder.contains("C:joined:A"));
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_c.disconnect());
	}

	TEST_CASE("a late joiner learns an idle peer through the presence query") {
		// A only connects: it runs no turn, so it never answers the presence of the newcomer; the presence query,
		// served by the transport of A from its cache, is the only way for C to learn it
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_c("C");
		REQUIRE(connect(l_env_a, zenoh(17455, "cam-test-idle")));
		REQUIRE(connect(l_env_c, zenoh(17455, "cam-test-idle")));
		l_env_c.add<Keeper>("keeper-c");
		const bool l_seen = run_until({&l_env_c}, [] { return g_recorder.contains("C:joined:A"); }, 10s);
		CHECK(l_seen);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_c.disconnect());
	}

	TEST_CASE("an agent migrates to another peer and back with its state") {
		g_recorder.clear();
		TestEnvironment l_home("home");
		TestEnvironment l_away("away");
		l_home.register_agent_type<Traveler>("Traveler");
		l_away.register_agent_type<Traveler>("Traveler");
		REQUIRE(connect(l_home, zenoh(17450, "cam-test-migration")));
		REQUIRE(connect(l_away, zenoh(17450, "cam-test-migration")));

		l_home.add<Traveler>("traveler", l_home.get_id(), l_away.get_id());
		l_home.add<Keeper>("keeper-home");
		l_away.add<Keeper>("keeper-away");

		const bool l_done = run_until({&l_away, &l_home}, [] { return recorded_prefix("traveler:done@"); }, 30s);
		CHECK(l_done);
		CHECK(g_recorder.count_of("traveler:setup@" + l_home.get_id()) == 2);
		CHECK(g_recorder.count_of("traveler:setup@" + l_away.get_id()) == 1);
		CHECK(g_recorder.count_of("traveler:done@" + l_home.get_id() + " counter=3") == 1);
		CHECK(l_home.statistics().m_migrations_completed == 2);
		CHECK(l_away.statistics().m_migrations_completed == 2);
		CHECK_FALSE(recorded_prefix("home:failure"));
		REQUIRE(l_home.disconnect());
		REQUIRE(l_away.disconnect());
	}

	TEST_CASE("two namespaces on the same peers never mix") {
		g_recorder.clear();
		TestEnvironment l_one_a("one-a");
		TestEnvironment l_one_b("one-b");
		TestEnvironment l_two("two");
		// Three sessions: one-a listens, the two others connect to it; "two" shares the links, not the namespace.
		REQUIRE(connect(l_one_a, zenoh(17451, "cam-test-ns-one")));
		REQUIRE(connect(l_one_b, zenoh(17451, "cam-test-ns-one")));
		REQUIRE(connect(l_two, zenoh(17451, "cam-test-ns-two")));
		l_one_a.add<Waver>("waver");
		l_one_a.add<Keeper>("keeper-1a");
		l_one_b.add<Receiver>("receiver-one");
		l_one_b.add<Watcher>("watcher-one");
		l_two.add<Receiver>("receiver-two");
		l_two.add<Watcher>("watcher-two");

		const bool l_waved =
			run_until({&l_one_a, &l_one_b, &l_two}, [] { return g_recorder.contains("receiver-one:\"wave\""); }, 15s);
		CHECK(l_waved);
		CHECK(g_recorder.count_of("receiver-two:\"wave\"") == 0);
		CHECK(g_recorder.contains("watcher-one:seen:one-a"));
		CHECK_FALSE(g_recorder.contains("watcher-two:seen:one-a"));
		CHECK_FALSE(g_recorder.contains("watcher-two:seen:one-b"));
		CHECK(l_two.environments().empty());
		REQUIRE(l_one_a.disconnect());
		REQUIRE(l_one_b.disconnect());
		REQUIRE(l_two.disconnect());
	}

	TEST_CASE("the facade refuses a zenoh URL without any endpoint") {
		const auto l_result = cam::transport::open("zenoh:///cam-test-none");
		REQUIRE_FALSE(l_result);
		CHECK(l_result.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		const auto l_parsed = cam::transport::parse_url(
			"zenoh://127.0.0.1:7447/lab?mode=client&listen=tcp/127.0.0.1:7448,tcp/127.0.0.1:7449");
		REQUIRE(l_parsed);
		CHECK(l_parsed.value().m_config.m_endpoint == "tcp/127.0.0.1:7447");
		CHECK(l_parsed.value().m_config.m_namespace == "lab");
		CHECK(l_parsed.value().m_options.size() == 2);
	}

	TEST_CASE(
		"two environments with the same Zenoh network: the first listens on the meeting point, the second connects") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, zenoh(17466, "cam-test-role")));  // listens on 127.0.0.1:17466
		REQUIRE(connect(l_env_b, zenoh(17466, "cam-test-role")));  // the port is taken: connects to A
		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");
		const bool l_delivered =
			run_until({&l_env_b, &l_env_a}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		CHECK(l_delivered);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	// Connected without a factory: the loopback of the process beside Zenoh.

	TEST_CASE(
		"two environments of this process on Zenoh reach each other through the loopback, even when their peers do not meet") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		// Two listening peers, neither connected to the other: Zenoh cannot carry anything between them
		REQUIRE(connect_beside(l_env_a, zenoh(17461, "cam-test-beside")));
		REQUIRE(connect_beside(l_env_b, zenoh(17462, "cam-test-beside")));
		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");
		const bool l_delivered =
			run_until({&l_env_b, &l_env_a}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		CHECK(l_delivered);
		CHECK(g_recorder.count_of("receiver:\"hello from afar\"") == 1);
		const auto l_environments = l_env_a.environments();
		CHECK(std::count_if(l_environments.begin(), l_environments.end(),
							[&l_env_b](const cam::transport::EnvironmentInfo& p_info) {
								return p_info.m_id == l_env_b.get_id();
							}) == 1);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("a broadcast between two environments of this process linked by Zenoh arrives once") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, zenoh(17463, "cam-test-once")));
		REQUIRE(connect_beside(l_env_b, zenoh(17463, "cam-test-once")));
		l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<Waver>("waver");
		l_env_a.add<Keeper>("keeper-a");
		// Once the wave arrived, one more second for a copy through Zenoh, which must be dropped
		std::optional<std::chrono::steady_clock::time_point> l_first;
		const bool l_delivered = run_until(
			{&l_env_b, &l_env_a},
			[&l_first] {
				if (!g_recorder.contains("receiver:\"wave\"")) {
					return false;
				}
				if (!l_first) {
					l_first = std::chrono::steady_clock::now();
				}
				return std::chrono::steady_clock::now() - *l_first >= 1s;
			},
			15s);
		CHECK(l_delivered);
		CHECK(g_recorder.count_of("receiver:\"wave\"") == 1);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("an environment without configuration and one on Zenoh in the default namespace reach each other") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");  // no configuration: the loopback of the process, namespace "default"
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_b, zenoh(17464)));
		const cam::AgentId l_receiver = l_env_a.add<Receiver>("receiver");
		l_env_a.add<Keeper>("keeper-a");
		l_env_b.add<RemoteSender>("sender", l_receiver);
		l_env_b.add<Keeper>("keeper-b");
		const bool l_delivered =
			run_until({&l_env_a, &l_env_b}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		CHECK(l_delivered);
		REQUIRE(l_env_b.disconnect());
	}

	// One Zenoh session per meeting point and namespace in the process (transport::open).

	TEST_CASE("the facade shares one Zenoh session per meeting point, namespace and options") {
		const std::string l_listen = "zenoh://?listen=tcp/127.0.0.1:17467&ns=cam-test-share";
		const auto l_first = cam::transport::open(l_listen);
		REQUIRE(l_first);
		// The port is taken by the first session: only the shared one can answer a second listen
		const auto l_second = cam::transport::open(l_listen);
		REQUIRE(l_second);
		CHECK(l_second.value() == l_first.value());
		// Connecting to the point it listens on is the same meeting point
		const auto l_connect = cam::transport::open("zenoh://127.0.0.1:17467/cam-test-share");
		REQUIRE(l_connect);
		CHECK(l_connect.value() == l_first.value());
		// Another namespace or another mode is another session, which connects to the first
		const auto l_namespace = cam::transport::open("zenoh://127.0.0.1:17467/cam-test-share-other");
		REQUIRE(l_namespace);
		CHECK(l_namespace.value() != l_first.value());
		const auto l_client = cam::transport::open("zenoh://127.0.0.1:17467/cam-test-share?mode=client");
		REQUIRE(l_client);
		CHECK(l_client.value() != l_first.value());
		// The same key with another codec is refused; open_unshared never shares
		const auto l_codec = cam::transport::open("zenoh://127.0.0.1:17467/cam-test-share?codec=json");
		REQUIRE_FALSE(l_codec);
		CHECK(l_codec.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		const auto l_own = cam::transport::open_unshared("zenoh://127.0.0.1:17467/cam-test-share");
		REQUIRE(l_own);
		CHECK(l_own.value() != l_first.value());
		CHECK(l_own.value()->node_id() != l_first.value()->node_id());
		for (const auto* l_transport: {&l_own, &l_client, &l_namespace, &l_first}) {
			CHECK(l_transport->value()->close(2s));
		}
	}

	TEST_CASE("the second environment of a meeting point shares the session of the first, which closes with the last") {
		const std::string l_listen = "zenoh://?listen=tcp/127.0.0.1:17468&ns=cam-test-holders";
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, zenoh(17468, "cam-test-holders")));  // listens on 127.0.0.1:17468
		REQUIRE(connect_beside(l_env_b, zenoh(17468, "cam-test-holders")));  // shares the session of A
		REQUIRE(l_env_a.disconnect());
		// B holds the session A opened: the port is still taken
		CHECK_FALSE(cam::transport::open_unshared(l_listen));
		REQUIRE(l_env_b.disconnect());
		// The last holder gone, the session is closed and the port free
		bool l_free = cam::test::wait_until(
			[&l_listen] {
				const auto l_transport = cam::transport::open_unshared(l_listen);
				return l_transport && l_transport.value()->close(2s);
			},
			5s);
		CHECK(l_free);
	}

	TEST_CASE("an environment of the meeting point with another codec is refused at once, without trying to connect") {
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, zenoh(17475, "cam-test-codec-clash", cam::Codec::Json)));
		const auto l_refused = connect_beside(l_env_b, zenoh(17475, "cam-test-codec-clash", cam::Codec::Protobuf));
		REQUIRE_FALSE(l_refused);
		CHECK(l_refused.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		// A configuration error is not a port taken: no second attempt by connection
		CHECK(l_refused.error().m_message.find("failed too") == std::string::npos);
		CHECK_FALSE(l_env_b.is_connected());
		REQUIRE(l_env_a.disconnect());
	}

	TEST_CASE("a message by id between two environments sharing a Zenoh session arrives once") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, zenoh(17469, "cam-test-once-id")));
		REQUIRE(connect_beside(l_env_b, zenoh(17469, "cam-test-once-id")));
		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");
		// Once the message arrived, one more second for a second copy, which must not come
		std::optional<std::chrono::steady_clock::time_point> l_first;
		const bool l_delivered = run_until(
			{&l_env_b, &l_env_a},
			[&l_first] {
				if (!g_recorder.contains("receiver:\"hello from afar\"")) {
					return false;
				}
				if (!l_first) {
					l_first = std::chrono::steady_clock::now();
				}
				return std::chrono::steady_clock::now() - *l_first >= 1s;
			},
			15s);
		CHECK(l_delivered);
		CHECK(g_recorder.count_of("receiver:\"hello from afar\"") == 1);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("an environment that arrives while another broadcasts receives each broadcast once") {
		g_recorder.clear();
		g_stop_keepers = false;
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, zenoh(17470, "cam-test-arrival")));
		REQUIRE(l_env_b.set_network(zenoh(17470, "cam-test-arrival")));  // connects at its first start, mid-stream
		l_env_a.add<Streamer>("streamer");
		l_env_a.add<Keeper>("keeper-a");
		l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		std::thread l_thread_a(&cam::Environment::start, &l_env_a);
		const bool l_streaming = cam::test::wait_until([] { return g_recorder.contains("streamer:w10"); }, 10s);
		std::thread l_thread_b(&cam::Environment::start, &l_env_b);
		const bool l_received = cam::test::wait_until([] { return received_by("receiver").size() >= 40; }, 15s);
		g_stop_keepers = true;
		l_thread_a.join();
		l_thread_b.join();
		CHECK(l_streaming);
		CHECK(l_received);
		const auto l_texts = received_by("receiver");
		const std::set<std::string> l_unique(l_texts.begin(), l_texts.end());
		CHECK(l_unique.size() == l_texts.size());
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	// Its session closes while callbacks run. Under ThreadSanitizer, network.zenoh.closures runs this case alone, by its
	// name, and fails when a closure is freed without a visible order after its last callback.
	TEST_CASE("an environment leaves again and again while another one broadcasts without pause") {
		g_recorder.clear();
		g_stop_keepers = false;
		cam::Environment l_env_a(
			{.m_turns = 0, .m_mode = Mode::Sequential, .m_endpoint = {.m_name = "A"}});  // no pause
		REQUIRE(connect(l_env_a, zenoh(17486, "cam-test-leave")));
		l_env_a.add<Flooder>("flooder");
		std::thread l_thread_a(&cam::Environment::start, &l_env_a);
		int l_left = 0;
		for (int i = 0; i < 20; i++) {
			TestEnvironment l_env_b("B");
			const bool l_connected = connect(l_env_b, zenoh(17486, "cam-test-leave")).has_value();
			const bool l_reached =
				cam::test::wait_until([&l_env_b] { return l_env_b.statistics().m_received > 0; }, 10s);
			l_left += l_connected && l_reached && l_env_b.disconnect() ? 1 : 0;
		}
		g_stop_keepers = true;
		l_thread_a.join();
		CHECK(l_left == 20);
		REQUIRE(l_env_a.disconnect());
	}

	// Two processes: this program and itself as a peer (Peer.hpp), whose two environments share one Zenoh session.

	TEST_CASE("another process: its two environments are one node, answer by id and receive a broadcast once each") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(connect_beside(l_parent, zenoh(17471, "cam-test-peer")));  // listens on 127.0.0.1:17471
		cam::test::PeerProcess l_peer(peer_command(17471, "cam-test-peer"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		l_parent.add<cam::test::peer::Caller>("caller", *l_echo, g_recorder, g_stop_keepers);
		l_parent.add<cam::test::peer::Waver>("waver", 2, g_stop_keepers);  // once peer-a and peer-b are seen
		l_parent.add<Keeper>("keeper");
		// Once the answer and both waves arrived, one more second for a second copy, which must not come
		std::optional<std::chrono::steady_clock::time_point> l_first;
		const bool l_done = run_until(
			{&l_parent},
			[&l_peer, &l_first] {
				if (!g_recorder.contains("caller:\"pong\"") || l_peer.count("record listener-a:\"wave\"") == 0 ||
					l_peer.count("record listener-b:\"wave\"") == 0) {
					return false;
				}
				if (!l_first) {
					l_first = std::chrono::steady_clock::now();
				}
				return std::chrono::steady_clock::now() - *l_first >= 1s;
			},
			30s);
		CHECK(l_done);
		// One node: both environments of the peer are reached through its one session
		const auto l_peer_a = environment_named(l_parent, "peer-a");
		const auto l_peer_b = environment_named(l_parent, "peer-b");
		REQUIRE(l_peer_a);
		REQUIRE(l_peer_b);
		CHECK(l_peer_a->m_online);
		CHECK(l_peer_b->m_online);
		CHECK_FALSE(l_peer_a->m_node.empty());
		CHECK(l_peer_a->m_node == l_peer_b->m_node);
		CHECK(g_recorder.count_of("caller:\"pong\"") == 1);
		REQUIRE(l_parent.disconnect());  // the peer sees the parent leave and ends
		CHECK(l_peer.finish() == 0);
		CHECK(l_peer.count("record listener-a:\"wave\"") == 1);
		CHECK(l_peer.count("record listener-b:\"wave\"") == 1);
		CHECK(l_peer.count("bye") == 1);
	}

	TEST_CASE("a request from outside reaches an agent of another process through Zenoh, and its reply comes back") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(connect_beside(l_parent, zenoh(17481, "cam-test-peer-ask")));  // listens on 127.0.0.1:17481
		cam::test::PeerProcess l_peer(peer_command(17481, "cam-test-peer-ask"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		l_parent.add<Keeper>("keeper");
		// Asked from this thread while the parent runs, as a service does; asked again while its directory does not
		// know the echo yet. The echo answers an address no directory knows, through the network the request came by
		std::future<cam::transport::Result<cam::MessagePointer>> l_reply;
		std::optional<std::string> l_answer;
		const bool l_done = run_until(
			{&l_parent},
			[&] {
				if (!l_reply.valid()) {
					l_reply = l_parent.ask(*l_echo, std::string("ping"), 10s);
				}
				if (l_reply.wait_for(0s) != std::future_status::ready) {
					return false;
				}
				const auto l_result = l_reply.get();
				if (!l_result && l_result.error().m_code == cam::transport::ErrorCode::UnknownDestination) {
					return false;
				}
				l_answer = l_result ? l_result.value()->to_string()
									: std::string("error:") + to_string(l_result.error().m_code);
				return true;
			},
			30s);
		CHECK(l_done);
		CHECK(l_answer == "\"pong\"");
		REQUIRE(l_parent.disconnect());  // the peer sees the parent leave and ends
		CHECK(l_peer.finish() == 0);
	}

	TEST_CASE("a client reads an environment of another process through Zenoh and the administration channel") {
		cam::test::PeerProcess l_peer(peer_command(17482, "cam-test-peer-admin"));
		REQUIRE(l_peer.started());
		const auto l_ready = l_peer.wait_for_prefix("ready ", 20s);
		REQUIRE(l_ready);
		const std::string l_peer_a = l_ready->substr(0, l_ready->find(' '));
		{
			const cam::Client l_client(zenoh(17482, "cam-test-peer-admin"), {.m_name = "parent"});
			std::optional<json> l_agents;
			CHECK(cam::test::wait_until(
				[&] {
					auto l_reply = l_client.ask_environment(l_peer_a, json{{"cam-admin", 1}, {"op", "agents"}}, 2s);
					if (l_reply.wait_for(5s) != std::future_status::ready) {
						return false;
					}
					const auto l_result = l_reply.get();
					if (!l_result) {
						return false;  // not known yet
					}
					l_agents = l_result.value()->as_json();
					return true;
				},
				20s));
			REQUIRE(l_agents);
			bool l_echo = false;
			for (const auto& l_agent: (*l_agents)["agents"]) {
				l_echo = l_echo || l_agent["name"] == "echo";
			}
			CHECK(l_echo);
			cam::test::peer::say_bye(l_client);
			CHECK(l_peer.wait_for("record listener-a:bye", 20s));
		}
		CHECK(l_peer.finish() == 0);  // the peer ends once the client said bye
	}

	TEST_CASE("an agent of another process answers an adapter of a client through Zenoh") {
		cam::test::PeerProcess l_peer(peer_command(17485, "cam-test-peer-adapter"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		{
			cam::Client l_client(zenoh(17485, "cam-test-peer-adapter"), {.m_name = "parent"});
			const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
			REQUIRE(l_client.attach(l_bus));
			cam::AdapterContext* const l_context = l_bus->context();
			REQUIRE(l_context);
			// The echo of the peer answers the adapter by its id, which the peer learned from the presence of the client
			CHECK(cam::test::wait_until(
				[&] { return static_cast<bool>(l_context->send(*l_echo, std::string("ping"))); }, 20s));
			CHECK(cam::test::wait_until([&l_bus] { return !l_bus->received().empty(); }, 20s));
			REQUIRE_FALSE(l_bus->received().empty());
			CHECK(l_bus->received().front().m_text == "\"pong\"");
			cam::test::peer::say_bye(l_client);
			CHECK(l_peer.wait_for("record listener-a:bye", 20s));
		}
		CHECK(l_peer.finish() == 0);  // the peer ends once the client said bye
	}

	TEST_CASE("an agent migrates to another process and back with its state") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		l_parent.register_agent_type<Traveler>("Traveler");
		REQUIRE(connect_beside(l_parent, zenoh(17472, "cam-test-peer-move")));
		cam::test::PeerProcess l_peer(peer_command(17472, "cam-test-peer-move"));
		REQUIRE(l_peer.started());
		const auto l_ready = l_peer.wait_for_prefix("ready ", 20s);
		REQUIRE(l_ready);
		const std::string l_away = l_ready->substr(0, l_ready->find(' '));
		l_parent.add<Traveler>("traveler", l_parent.get_id(), l_away);
		l_parent.add<Keeper>("keeper");
		const bool l_done = run_until({&l_parent}, [] { return recorded_prefix("traveler:done@"); }, 30s);
		CHECK(l_done);
		CHECK(g_recorder.count_of("traveler:done@" + l_parent.get_id() + " counter=3") == 1);  // state carried over
		CHECK(g_recorder.count_of("traveler:setup@" + l_parent.get_id()) == 2);
		REQUIRE(l_parent.disconnect());
		CHECK(l_peer.finish() == 0);
		CHECK(l_peer.count("record traveler:setup@" + l_away) == 1);
	}

#if !defined(_WIN32)
	TEST_CASE("the death of another process takes its environments offline") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(connect_beside(l_parent, zenoh(17473, "cam-test-peer-kill")));
		cam::test::PeerProcess l_peer(peer_command(17473, "cam-test-peer-kill"));
		REQUIRE(l_peer.started());
		const auto l_pid = l_peer.wait_for_prefix("pid ", 20s);
		REQUIRE(l_pid);
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		l_parent.add<Keeper>("keeper");
		bool l_killed = false;
		const bool l_left = run_until(
			{&l_parent},
			[&l_killed, &l_pid] {
				if (!l_killed && g_recorder.contains("parent:joined:peer-a") &&
					g_recorder.contains("parent:joined:peer-b")) {
					l_killed = cam::test::PeerProcess::kill(std::stol(*l_pid));
				}
				return g_recorder.contains("parent:left:peer-a") && g_recorder.contains("parent:left:peer-b");
			},
			30s);
		CHECK(l_killed);
		CHECK(l_left);
		if (!l_left) {
			for (const auto& l_entry: g_recorder.entries()) {
				MESSAGE(l_entry);
			}
		}
		CHECK(l_peer.finish() != 0);
		CHECK(l_peer.count("bye") == 0);
		// Another environment takes the session of the parent: it is not told of the dead ones
		TestEnvironment l_late("late");
		REQUIRE(connect_beside(l_late, zenoh(17473, "cam-test-peer-kill")));
		l_late.add<Beacon>("beacon");
		CHECK(run_until({&l_late}, [] { return g_recorder.contains("beacon:ready"); }, 10s));
		CHECK_FALSE(recorded_prefix("late:joined:peer-"));
		REQUIRE(l_late.disconnect());
		REQUIRE(l_parent.disconnect());
		std::error_code l_ignored;
		std::filesystem::remove_all(cam::test::peer::isolated_folder(std::stol(*l_pid)),
									l_ignored);  // killed: it could not
	}
#endif

	TEST_CASE(
		"two processes of the machine on Zenoh reach each other through the loopback of the machine, even when their peers do not meet") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(connect_beside(l_parent, zenoh(17476, "cam-test-machine-zenoh")));  // listens on 17476
		// The peer listens on 17477: no Zenoh link between them, only the loopback of the machine
		cam::test::PeerProcess l_peer(peer_command(17477, "cam-test-machine-zenoh", "serve-machine"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		l_parent.add<cam::test::peer::Caller>("caller", *l_echo, g_recorder, g_stop_keepers);
		l_parent.add<cam::test::peer::Waver>("waver", 2, g_stop_keepers);
		l_parent.add<Keeper>("keeper");
		std::optional<std::chrono::steady_clock::time_point> l_first;
		const bool l_done = run_until(
			{&l_parent},
			[&l_peer, &l_first] {
				if (!g_recorder.contains("caller:\"pong\"") || l_peer.count("record listener-a:\"wave\"") == 0 ||
					l_peer.count("record listener-b:\"wave\"") == 0) {
					return false;
				}
				if (!l_first) {
					l_first = std::chrono::steady_clock::now();
				}
				return std::chrono::steady_clock::now() - *l_first >= 1s;
			},
			30s);
		CHECK(l_done);
		CHECK(g_recorder.count_of("caller:\"pong\"") == 1);
		REQUIRE(l_parent.disconnect());
		CHECK(l_peer.finish() == 0);
		CHECK(l_peer.count("record listener-a:\"wave\"") == 1);
		CHECK(l_peer.count("record listener-b:\"wave\"") == 1);
	}

	TEST_CASE("a process reached through Zenoh and the loopback of the machine joins once and leaves once") {
		g_recorder.clear();
		// The peer is there first: it listens on 17478 and shares the rendezvous folder, two paths to it
		cam::test::PeerProcess l_peer(peer_command(17478, "cam-test-two-paths", "serve-machine"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		// Visitors come and go: each connects to Zenoh first, then to the loopback of the machine (connect_network), so
		// the peer may learn it through either path first; the order is a race, hence several visitors
		constexpr int VISITORS = 8;
		for (int l_visitor = 1; l_visitor <= VISITORS + 1; l_visitor++) {
			const std::string l_name = l_visitor <= VISITORS ? "visitor-" + std::to_string(l_visitor)
															 : "parent";  // the peer ends with "parent"
			CAPTURE(l_name);
			TestEnvironment l_environment(l_name);
			REQUIRE(connect_beside(l_environment, zenoh(17478, "cam-test-two-paths")));
			l_environment.add<Keeper>("keeper");
			const bool l_known = run_until(
				{&l_environment},
				[&] {
					return l_peer.count("record peer-a:joined:" + l_name) > 0 &&
						   l_peer.count("record peer-b:joined:" + l_name) > 0 &&
						   g_recorder.contains(l_name + ":joined:peer-a") &&
						   g_recorder.contains(l_name + ":joined:peer-b");
				},
				20s);
			CHECK(l_known);
			std::this_thread::sleep_for(300ms);  // time for the other path to report it too
			REQUIRE(l_environment.disconnect());  // a clean departure, on both paths
			if (l_visitor <= VISITORS) {
				CHECK(cam::test::wait_until(
					[&] {
						return l_peer.count("record peer-a:left:" + l_name) > 0 &&
							   l_peer.count("record peer-b:left:" + l_name) > 0;
					},
					10s));
				std::this_thread::sleep_for(300ms);
			}
		}
		CHECK(l_peer.finish() == 0);
		for (int l_visitor = 1; l_visitor <= VISITORS; l_visitor++) {
			const std::string l_name = "visitor-" + std::to_string(l_visitor);
			for (const char* l_peer_environment: {"peer-a", "peer-b"}) {
				CAPTURE(l_name);
				CAPTURE(l_peer_environment);
				CHECK(l_peer.count(std::string("record ") + l_peer_environment + ":joined:" + l_name) == 1);
				CHECK(l_peer.count(std::string("record ") + l_peer_environment + ":left:" + l_name) == 1);
				CHECK(g_recorder.count_of(l_name + ":joined:" + l_peer_environment) == 1);
			}
		}
	}

	TEST_CASE("a message by id that comes through Zenoh is kept, even from a sender known through the loopback") {
		// Between two processes of a machine, a sender may know its receiver only through Zenoh while the receiver knows
		// it through the loopback of the machine: the message by id takes the one path its sender knew. Here, in one
		// process: S is known to R through the loopback (its presence) and sends through Zenoh alone.
		g_recorder.clear();
		TestEnvironment l_environment("R");
		REQUIRE(connect_beside(l_environment, zenoh(17480, "cam-test-one-path")));  // Zenoh, and the loopback beside
		const cam::AgentId l_receiver = l_environment.add<Receiver>("receiver");
		l_environment.add<Keeper>("keeper");
		const std::string l_sender = cam::generate_uuid();
		const auto l_loopback = cam::transport::open("loopback://cam-test-one-path");  // the loopback R joined
		REQUIRE(l_loopback);
		cam::transport::Endpoint l_on_loopback(l_sender, cam::transport::EndpointConfig{.m_name = "S"});
		REQUIRE(l_on_loopback.attach(l_loopback.value()));
		cam::transport::Envelope l_presence_envelope;
		l_presence_envelope.m_kind = cam::transport::EnvelopeKind::Presence;
		l_presence_envelope.m_sender_environment = l_sender;
		l_presence_envelope.m_epoch = 1;
		l_presence_envelope.m_stream_kind = cam::transport::StreamKind::Presence;
		l_presence_envelope.m_stream_target = l_sender;
		l_presence_envelope.m_sequence = 1;
		cam::transport::Presence l_presence;
		l_presence.m_node_id = l_loopback.value()->node_id();
		l_presence.m_environment_id = l_sender;
		l_presence.m_environment_name = "S";
		l_presence.m_namespace = "cam-test-one-path";
		l_presence.m_online = true;
		l_presence_envelope.m_payload = std::move(l_presence);
		REQUIRE(l_loopback.value()->publish(
			l_on_loopback,
			cam::transport::Address{cam::transport::AddressKind::EnvPresence, "cam-test-one-path", l_sender},
			l_presence_envelope));
		const auto l_zenoh = cam::transport::open_unshared("zenoh://127.0.0.1:17480/cam-test-one-path");
		REQUIRE(l_zenoh);
		cam::transport::Endpoint l_on_zenoh(l_sender, cam::transport::EndpointConfig{.m_name = "S"});
		REQUIRE(l_on_zenoh.attach(l_zenoh.value()));
		cam::transport::Envelope l_message;
		l_message.m_kind = cam::transport::EnvelopeKind::Message;
		l_message.m_sender_environment = l_sender;
		l_message.m_epoch = 1;
		l_message.m_stream_kind = cam::transport::StreamKind::In;
		l_message.m_stream_target = l_environment.get_id();
		l_message.m_sequence = 1;
		l_message.m_sender_agent = cam::AgentId::generate().str();
		l_message.m_target_kind = cam::transport::TargetKind::Id;
		l_message.m_target_id = l_receiver.str();
		l_message.m_content_encoding = cam::ContentEncoding::Raw;
		const std::string l_text = "one path";
		l_message.m_content.assign(l_text.begin(), l_text.end());
		// Zenoh needs a moment to route to R: the message is published until R records it, at most 10 s
		const bool l_delivered = run_until(
			{&l_environment},
			[&] {
				if (g_recorder.contains("receiver:one path")) {
					return true;
				}
				(void) l_zenoh.value()->publish(l_on_zenoh,
												cam::transport::Address{cam::transport::AddressKind::EnvIn,
																		"cam-test-one-path", l_environment.get_id()},
												l_message);
				l_message.m_sequence++;  // a flow delivers its sequences in order, from 1
				std::this_thread::sleep_for(100ms);
				return false;
			},
			10s);
		CHECK(l_delivered);
		const auto l_known = environment_named(l_environment, "S");  // known through the loopback
		REQUIRE(l_known);
		CHECK(l_known->m_online);
		REQUIRE(l_on_zenoh.detach());
		REQUIRE(l_on_loopback.detach());
		CHECK(l_zenoh.value()->close(2s));
		REQUIRE(l_environment.disconnect());
	}

	TEST_CASE(
		"a message by id through Zenoh is delivered even when its receiver knows the sender through the machine") {
		g_recorder.clear();
		// The peer is there first, on 17479 and in the rendezvous folder of the test: two paths to it
		cam::test::PeerProcess l_peer(peer_command(17479, "cam-test-by-id", "serve-machine"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		// Each visitor connects to Zenoh first: it may learn the echo through Zenoh and send its ping there, while the
		// peer already knows it through the machine; the order is a race, hence several visitors
		constexpr int VISITORS = 8;
		for (int l_visitor = 1; l_visitor <= VISITORS + 1; l_visitor++) {
			const std::string l_name = l_visitor <= VISITORS ? "visitor-" + std::to_string(l_visitor)
															 : "parent";  // the peer ends with "parent"
			const std::string l_caller = "caller-" + std::to_string(l_visitor);
			CAPTURE(l_name);
			TestEnvironment l_environment(l_name);
			REQUIRE(connect_beside(l_environment, zenoh(17479, "cam-test-by-id")));
			l_environment.add<cam::test::peer::Caller>(l_caller, *l_echo, g_recorder, g_stop_keepers);
			l_environment.add<Keeper>("keeper");
			const bool l_answered =
				run_until({&l_environment}, [&] { return g_recorder.contains(l_caller + ":\"pong\""); }, 10s);
			CHECK(l_answered);
			REQUIRE(l_environment.disconnect());
		}
		CHECK(l_peer.finish() == 0);
	}

	TEST_CASE("two environments of this process on Zenoh in different namespaces stay isolated") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, zenoh(17465, "cam-test-ns-a")));
		REQUIRE(connect_beside(l_env_b, zenoh(17465, "cam-test-ns-b")));
		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Watcher>("watcher");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");
		// Nothing can arrive: two seconds without the message nor any environment seen
		const bool l_crossed = run_until(
			{&l_env_b, &l_env_a}, [] { return recorded_prefix("sender:sent") || recorded_prefix("watcher:seen"); }, 2s);
		CHECK_FALSE(l_crossed);
		CHECK_FALSE(g_recorder.contains("receiver:\"hello from afar\""));
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}
}

int main(int argc, char** argv) {
	cam::transports::enable_all();  // the network transports of this build
	const auto l_schemes = cam::transport::schemes();
	if (std::find(l_schemes.begin(), l_schemes.end(), "zenoh") == l_schemes.end()) {
		std::cout << "SKIP: this build has no Zenoh transport (CAM_TRANSPORT_ZENOH)\n";
		return 77;
	}
	g_self = std::filesystem::absolute(argv[0]).string();
	if (argc == 5 && std::string(argv[1]) == "--peer") {
		return run_peer(argv[2], argv[3], argv[4]);
	}
	doctest::Context l_context(argc, argv);
	return l_context.run();
}
