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

// The loopback across the processes of one machine (its machine scope, MachineBus): this program starts itself again
// as a peer (--peer <scenario> <namespace>, Peer.hpp) whose two environments share one transport. No network, no
// service: the processes meet in the rendezvous folder of the test (CAM_LOCAL_DIR, set by CTest for each test).

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>

#include "MemoryAdapter.hpp"
#include "Peer.hpp"
#include "PeerProcess.hpp"
#include "Recorder.hpp"
#include "environment.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;

	cam::test::Recorder g_recorder;
	std::atomic<bool> g_stop_keepers{false};
	std::string g_self;  // this program, started again as a peer

	constexpr int TURN_DELAY_MS = 20;
	constexpr int MAX_TURNS = 600;

	// Keeps its environment alive until the test raises the stop flag or MAX_TURNS turns elapsed.
	struct Keeper final : cam::Agent {
		explicit Keeper(const std::string& p_name) : Agent(p_name) {}
		int m_turns = 0;
		void default_action() override {
			if (g_stop_keepers.load() || ++m_turns >= MAX_TURNS) {
				stop();
			}
		}
	};

	// Ends its environment at its first turn.
	struct OneTurn final : cam::Agent {
		explicit OneTurn(const std::string& p_name) : Agent(p_name) {}
		void default_action() override { stop(); }
	};

	// The sequence numbers of envelopes, in order.
	std::vector<std::uint64_t> sequences_of(const std::vector<cam::transport::Envelope>& p_envelopes) {
		std::vector<std::uint64_t> l_sequences;
		for (const auto& l_envelope: p_envelopes) {
			l_sequences.push_back(l_envelope.m_sequence);
		}
		return l_sequences;
	}

	// The median of nine durations of a run, in milliseconds.
	template<typename Run> double median_ms(Run p_run) {
		std::vector<double> l_durations;
		for (int i = 0; i < 9; i++) {
			l_durations.push_back(p_run());
		}
		std::sort(l_durations.begin(), l_durations.end());
		return l_durations[l_durations.size() / 2];
	}

	// The sockets of the processes of the machine in a namespace: their names.
	std::vector<std::string> socket_names(const std::string& p_namespace) {
		std::error_code l_ignored;
		std::vector<std::string> l_names;
		for (const auto& l_entry: std::filesystem::directory_iterator(
				 cam::transport::MachineBus::rendezvous_folder(p_namespace), l_ignored)) {
			if (l_entry.path().extension() == ".sock") {
				l_names.push_back(l_entry.path().filename().string());
			}
		}
		return l_names;
	}
	std::size_t sockets_in(const std::string& p_namespace) {
		return socket_names(p_namespace).size();
	}

	// Opens a loopback of the machine, alone in its namespace, and lets it go: the socket it had.
	std::string opened_and_left(const std::string& p_namespace) {
		const auto l_transport = cam::transport::open_unshared("loopback://" + p_namespace);
		REQUIRE(l_transport);
		const auto l_names = socket_names(p_namespace);
		REQUIRE(l_names.size() == 1);
		return l_names.front();
	}

	double elapsed_ms(const std::chrono::steady_clock::time_point p_start) {
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - p_start).count();
	}

	// Travels to the other environment and back, carrying a counter, then reports.
	struct Traveler final : cam::Agent {
		explicit Traveler(const std::string& p_name) : Agent(p_name) {}
		Traveler(const std::string& p_name, std::string p_home_id, std::string p_away_id) :
				Agent(p_name),
				m_home_id(std::move(p_home_id)),
				m_away_id(std::move(p_away_id)) {}
		void setup() override { g_recorder.record(get_name() + ":setup@" + get_environment()->get_id()); }
		void default_action() override {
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

	// Environment recording its hooks as "<label>:joined:<name>" and "<label>:left:<name>".
	struct TestEnvironment final : cam::Environment {
		explicit TestEnvironment(std::string p_label) :
				Environment({.m_turns = 0,
							 .m_mode = cam::EnvironmentMasMode::Sequential,
							 .m_delay_after_turn = TURN_DELAY_MS,
							 .m_endpoint = {.m_name = p_label}}),
				m_label(std::move(p_label)) {}

	protected:
		void on_environment_joined(const cam::transport::EnvironmentInfo& p_info) override {
			g_recorder.record(m_label + ":joined:" + p_info.m_name);
		}
		void on_environment_left(const cam::transport::EnvironmentInfo& p_info) override {
			g_recorder.record(m_label + ":left:" + p_info.m_name);
		}

	private:
		std::string m_label;
	};

	cam::NetworkConfig loopback(const std::string& p_namespace) {
		return {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace};
	}

	// The peer: "loopback" (a loopback network in the namespace), "loopback-client" (the same, with a client),
	// "none" (no configuration, the namespace default), "isolated" (a loopback network, in a rendezvous folder of its own)
	std::string peer_command(const std::string& p_scenario, const std::string& p_namespace) {
		return "\"" + g_self + "\" --peer " + p_scenario + " " + p_namespace;
	}

	int run_peer(const std::string& p_scenario, const std::string& p_namespace) {
		if (p_scenario == "none") {
			return cam::test::peer::serve<Traveler>(cam::NetworkConfig{}, g_recorder, g_stop_keepers);
		}
		if (p_scenario == "isolated") {
			cam::test::peer::leave_machine_bus();
		} else if (p_scenario != "loopback" && p_scenario != "loopback-client") {
			std::cout << "unknown peer scenario: " << p_scenario << std::endl;
			return 2;
		}
		return cam::test::peer::serve<Traveler>(loopback(p_namespace), g_recorder, g_stop_keepers,
												p_scenario == "loopback-client");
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

	std::optional<cam::transport::EnvironmentInfo> environment_named(const cam::Environment& p_environment,
																	 const std::string& p_name) {
		for (const auto& l_info: p_environment.environments()) {
			if (l_info.m_name == p_name) {
				return l_info;
			}
		}
		return std::nullopt;
	}

	bool recorded_prefix(const std::string& p_prefix) {
		for (const auto& l_entry: g_recorder.entries()) {
			if (l_entry.rfind(p_prefix, 0) == 0) {
				return true;
			}
		}
		return false;
	}

	using cam::test::ScopedVariable;

} // namespace

TEST_SUITE("machine") {

	TEST_CASE(
		"another process of the machine: its two environments are one node, answer by id and receive a broadcast once each") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(l_parent.set_network(loopback("cam-test-machine")));
		REQUIRE(l_parent.connect());
		cam::test::PeerProcess l_peer(peer_command("loopback", "cam-test-machine"));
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

	TEST_CASE("a request from outside reaches an agent of another process of the machine, and its reply comes back") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(l_parent.set_network(loopback("cam-test-machine-ask")));
		REQUIRE(l_parent.connect());
		cam::test::PeerProcess l_peer(peer_command("loopback", "cam-test-machine-ask"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		l_parent.add<Keeper>("keeper");
		// Asked from this thread while the parent runs, as a service does; asked again while its directory does not
		// know the echo yet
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
		REQUIRE(l_parent.disconnect());
		CHECK(l_peer.finish() == 0);
	}

	TEST_CASE("a client reads an environment of another process of the machine through the administration channel") {
		cam::test::PeerProcess l_peer(peer_command("loopback", "cam-test-machine-admin"));
		REQUIRE(l_peer.started());
		const auto l_ready = l_peer.wait_for_prefix("ready ", 20s);
		REQUIRE(l_ready);
		const std::string l_peer_a = l_ready->substr(0, l_ready->find(' '));
		{
			const cam::Client l_client(loopback("cam-test-machine-admin"), {.m_name = "parent"});
			// The agents of peer-a, once its directory reached the client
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
			std::vector<std::string> l_names;
			for (const auto& l_agent: (*l_agents)["agents"]) {
				l_names.push_back(l_agent["name"].get<std::string>());
			}
			CHECK(std::find(l_names.begin(), l_names.end(), "echo") != l_names.end());
			CHECK(std::find(l_names.begin(), l_names.end(), "listener-a") != l_names.end());
			cam::test::peer::say_bye(l_client);
			CHECK(l_peer.wait_for("record listener-a:bye", 20s));
		}
		CHECK(l_peer.finish() == 0);  // the peer ends once the client said bye
	}

	TEST_CASE("an adapter of a client is reached by id from another process of the machine") {
		cam::test::PeerProcess l_peer(peer_command("loopback", "cam-test-machine-adapter"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		const auto l_echo_text = l_peer.wait_for_prefix("agent echo ", 5s);
		REQUIRE(l_echo_text);
		const auto l_echo = cam::AgentId::parse(*l_echo_text);
		REQUIRE(l_echo);
		{
			cam::Client l_client(loopback("cam-test-machine-adapter"), {.m_name = "parent"});
			const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
			REQUIRE(l_client.attach(l_bus));
			cam::AdapterContext* const l_context = l_bus->context();
			REQUIRE(l_context);
			// The echo of the peer answers the adapter by its id, which the peer learned from the client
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

	TEST_CASE("an agent migrates to another process of the machine and back with its state") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		l_parent.register_agent_type<Traveler>("Traveler");
		REQUIRE(l_parent.set_network(loopback("cam-test-machine-move")));
		REQUIRE(l_parent.connect());
		cam::test::PeerProcess l_peer(peer_command("loopback", "cam-test-machine-move"));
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
	TEST_CASE("the death of another process of the machine takes its environments offline") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(l_parent.set_network(loopback("cam-test-machine-kill")));
		REQUIRE(l_parent.connect());
		cam::test::PeerProcess l_peer(peer_command("loopback", "cam-test-machine-kill"));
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
		CHECK(l_peer.finish() != 0);
		CHECK(l_peer.count("bye") == 0);
		REQUIRE(l_parent.disconnect());
		// A killed process cannot remove its socket (the next process of the folder would, after a while): the test does
		std::error_code l_ignored;
		std::filesystem::remove_all(cam::transport::MachineBus::rendezvous_folder("cam-test-machine-kill"), l_ignored);
	}

	TEST_CASE("the death of another process of the machine calls no hook for its client") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(l_parent.set_network(loopback("cam-test-machine-kill-client")));
		REQUIRE(l_parent.connect());
		cam::test::PeerProcess l_peer(peer_command("loopback-client", "cam-test-machine-kill-client"));
		REQUIRE(l_peer.started());
		const auto l_pid = l_peer.wait_for_prefix("pid ", 20s);
		REQUIRE(l_pid);
		REQUIRE(l_peer.wait_for_prefix("client ", 20s));
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		l_parent.add<Keeper>("keeper");
		bool l_killed = false;
		// The client of the peer announced itself before its environments: once they joined, the parent knows it too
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
		CHECK_FALSE(g_recorder.contains("parent:joined:peer-client"));
		CHECK_FALSE(g_recorder.contains("parent:left:peer-client"));
		CHECK(l_peer.finish() != 0);
		REQUIRE(l_parent.disconnect());
		std::error_code l_ignored;
		std::filesystem::remove_all(cam::transport::MachineBus::rendezvous_folder("cam-test-machine-kill-client"),
									l_ignored);
	}
#endif

	TEST_CASE("without configuration, two processes of the machine meet in the namespace default") {
		g_recorder.clear();
		cam::test::PeerProcess l_peer(peer_command("none", "default"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		{
			TestEnvironment l_parent("parent");  // no network: the loopback of the machine, namespace default
			l_parent.add<Keeper>("keeper");
			const bool l_met = run_until(
				{&l_parent},
				[] {
					return g_recorder.contains("parent:joined:peer-a") && g_recorder.contains("parent:joined:peer-b");
				},
				20s);
			CHECK(l_met);
		}  // the parent is gone: the peer sees it leave and ends
		CHECK(l_peer.finish() == 0);
		CHECK(l_peer.count("bye") == 1);
	}

	TEST_CASE("two rendezvous folders never meet") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		REQUIRE(l_parent.set_network(loopback("cam-test-machine-apart")));
		REQUIRE(l_parent.connect());
		cam::test::PeerProcess l_peer(peer_command("isolated", "cam-test-machine-apart"));
		REQUIRE(l_peer.started());
		REQUIRE(l_peer.wait_for_prefix("ready ", 20s));
		l_parent.add<Keeper>("keeper");
		// Nothing can arrive: two seconds without any environment seen
		const bool l_met = run_until({&l_parent}, [] { return recorded_prefix("parent:joined:"); }, 2s);
		CHECK_FALSE(l_met);
		REQUIRE(l_parent.disconnect());
		const auto l_pid = l_peer.wait_for_prefix("pid ", 1s);
		REQUIRE(l_pid);
#if !defined(_WIN32)
		CHECK(
			cam::test::PeerProcess::kill(std::stol(*l_pid)));  // it never sees the parent: no waiting for its deadline
#endif
		(void) l_peer.finish();
		std::error_code l_ignored;
		std::filesystem::remove_all(cam::test::peer::isolated_folder(std::stol(*l_pid)), l_ignored);
	}

	TEST_CASE("a socket file left by a dead process is removed, a fresh one is kept") {
		const auto l_folder = cam::transport::MachineBus::rendezvous_folder("cam-test-stale");
		std::filesystem::create_directories(l_folder);
		const auto l_stale = l_folder / "000000000000.sock";
		const auto l_fresh = l_folder / "111111111111.sock";
		std::ofstream(l_stale).put('x');
		std::ofstream(l_fresh).put('x');
		std::filesystem::last_write_time(l_stale,
										 std::filesystem::file_time_type::clock::now() - std::chrono::seconds(60));
		const auto l_transport = cam::transport::open_unshared("loopback://cam-test-stale");
		REQUIRE(l_transport);
		CHECK_FALSE(std::filesystem::exists(l_stale));  // refuses connections for a minute: its process is dead
		CHECK(std::filesystem::exists(l_fresh));  // may be a newcomer between its bind and its listen
		REQUIRE(l_transport.value()->close(std::chrono::milliseconds(1000)));
		std::filesystem::remove(l_fresh);
	}

	TEST_CASE("a process keeps running when another process of the machine leaves while it publishes to it") {
		// Two buses of this process stand for two processes: a write on a link whose other end just closed must fail,
		// never raise SIGPIPE, which would end the whole process. With the network transports built in, the old code
		// survived this case: the defect showed in the core build
		std::atomic<int> l_lost{0};
		cam::transport::MachineBus::Handlers l_handlers{
			.m_receive = [](const cam::transport::Address&, std::vector<std::uint8_t>&&) {},
			.m_node_lost = [&l_lost](const std::string&) { l_lost.fetch_add(1); },
			.m_snapshot = [] { return std::vector<std::pair<cam::transport::Address, std::vector<std::uint8_t>>>{}; }};
		cam::transport::MachineBus l_stays("cam-test-leaver", "stays-node", 0us, 1 << 20, l_handlers);
		auto l_leaves =
			std::make_unique<cam::transport::MachineBus>("cam-test-leaver", "leaves-node", 0us, 1 << 20, l_handlers);
		REQUIRE(l_stays.open());
		REQUIRE(l_leaves->open());
		REQUIRE(cam::test::wait_until([&l_stays] { return l_stays.linked_nodes().size() == 1; }, 5s));
		std::atomic<bool> l_publishing{true};
		std::thread l_publisher([&l_stays, &l_publishing] {
			const cam::transport::Address l_address{cam::transport::AddressKind::AllIn, "cam-test-leaver", {}};
			const std::vector<std::uint8_t> l_bytes(64, 0x2A);
			while (l_publishing.load()) {
				l_stays.publish(l_address, l_bytes);
			}
		});
		std::this_thread::sleep_for(50ms);
		l_leaves.reset();  // closes its links while the other one writes to them
		CHECK(cam::test::wait_until([&l_lost] { return l_lost.load() == 1; }, 5s));
		std::this_thread::sleep_for(50ms);
		l_publishing = false;
		l_publisher.join();
		CHECK(l_stays.linked_nodes().empty());
		l_stays.close();
	}

#if !defined(_WIN32)
	TEST_CASE("the frames of the bus are read however they are cut, and a link that sends anything else is closed") {
		cam::test::Recorder l_received;
		cam::transport::MachineBus l_bus(
			"cam-test-frames", "stays-node", 0us, 1 << 10,
			{.m_receive =
				 [&l_received](const cam::transport::Address& p_address, std::vector<std::uint8_t>&& p_bytes) {
					 l_received.record(p_address.m_target + ":" + std::to_string(p_bytes.size()));
				 },
			 .m_node_lost = [](const std::string&) {},
			 .m_snapshot =
				 [] { return std::vector<std::pair<cam::transport::Address, std::vector<std::uint8_t>>>{}; }});
		REQUIRE(l_bus.open());
		// A bare socket on the bus, as another process would open it
		sockaddr_un l_address{};
		l_address.sun_family = AF_UNIX;
		const std::string l_path =
			(cam::transport::MachineBus::rendezvous_folder("cam-test-frames") / "stays-node.sock").string();
		REQUIRE(l_path.size() < sizeof l_address.sun_path);
		l_path.copy(l_address.sun_path, l_path.size());
		const int l_socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
		REQUIRE(l_socket >= 0);
		REQUIRE(::connect(l_socket, reinterpret_cast<const sockaddr*>(&l_address), sizeof l_address) == 0);
		const auto l_write = [l_socket](const std::string& p_bytes) {
			CHECK(::send(l_socket, p_bytes.data(), p_bytes.size(), 0) == static_cast<ssize_t>(p_bytes.size()));
		};
		// Its size on four bytes, the kind of its address, the size of its target on two, the target, the envelope
		const auto l_frame = [](const std::string& p_target, const std::size_t p_size) {
			std::string l_bytes(4, '\0');
			l_bytes[0] = static_cast<char>(3 + p_target.size() + p_size);
			l_bytes += '\0';
			l_bytes += static_cast<char>(p_target.size());
			l_bytes += '\0';
			return l_bytes + p_target + std::string(p_size, 'x');
		};
		const auto l_closed = [l_socket] {
			std::array<char, 256> l_bytes{};
			timeval l_wait{.tv_sec = 5, .tv_usec = 0};
			(void) ::setsockopt(l_socket, SOL_SOCKET, SO_RCVTIMEO, &l_wait, sizeof l_wait);
			ssize_t l_read = 0;
			do {  // its own hello first
				l_read = ::recv(l_socket, l_bytes.data(), l_bytes.size(), 0);
			} while (l_read > 0);
			return l_read == 0;
		};
		SUBCASE("two frames and the start of a third, then its end") {
			const std::string l_third = l_frame("c", 30);
			l_write(l_frame("a", 10) + l_frame("b", 20) + l_third.substr(0, 9));
			CHECK(cam::test::wait_until([&l_received] { return l_received.entries().size() == 2; }, 5s));
			l_write(l_third.substr(9, 2));
			l_write(l_third.substr(11));
			CHECK(cam::test::wait_until([&l_received] { return l_received.entries().size() == 3; }, 5s));
			CHECK(l_received.entries() == std::vector<std::string>{"a:10", "b:20", "c:30"});
		}
		SUBCASE("a size too small for a frame") {
			l_write(std::string("\1\0\0\0x", 5));
			CHECK(l_closed());
		}
		SUBCASE("a size beyond the largest envelope") {
			l_write(std::string("\0\0\1\0x", 5));
			CHECK(l_closed());
		}
		SUBCASE("a target longer than its frame") {
			l_write(std::string("\4\0\0\0\0\5\0x", 8));
			CHECK(l_closed());
		}
		::close(l_socket);
		l_bus.close();
	}

	TEST_CASE("a writer that saw a link alive never writes to its descriptor once the link is lost and closed") {
		// A writer is held before its write while the link is lost and its descriptor closed; new sockets then take the
		// freed numbers, the one of that link among them. Released, the writer must not write into any of them
		std::atomic<int> l_lost{0};
		std::atomic<bool> l_hold{false};
		std::atomic<bool> l_held{false};
		std::atomic<bool> l_release{false};
		cam::transport::MachineBus::Handlers l_handlers{
			.m_receive = [](const cam::transport::Address&, std::vector<std::uint8_t>&&) {},
			.m_node_lost = [&l_lost](const std::string&) { l_lost.fetch_add(1); },
			.m_snapshot = [] { return std::vector<std::pair<cam::transport::Address, std::vector<std::uint8_t>>>{}; },
			.m_before_write =
				[&l_hold, &l_held, &l_release] {
					if (l_hold.exchange(false)) {
						l_held = true;
						while (!l_release.load()) {
							std::this_thread::sleep_for(1ms);
						}
					}
				}};
		cam::transport::MachineBus l_stays("cam-test-reused", "stays-node", 0us, 1 << 20, l_handlers);
		auto l_leaves =
			std::make_unique<cam::transport::MachineBus>("cam-test-reused", "leaves-node", 0us, 1 << 20, l_handlers);
		REQUIRE(l_stays.open());
		REQUIRE(l_leaves->open());
		REQUIRE(cam::test::wait_until(
			[&] { return l_stays.linked_nodes().size() == 1 && l_leaves->linked_nodes().size() == 1; }, 5s));
		l_hold = true;
		std::thread l_writer([&l_stays] {
			l_stays.publish(cam::transport::Address{cam::transport::AddressKind::AllIn, "cam-test-reused", {}},
							std::vector<std::uint8_t>(64, 0x2A));
		});
		CHECK(cam::test::wait_until([&l_held] { return l_held.load(); }, 5s));
		l_leaves.reset();  // the link is lost: the bus that stays closes its descriptor
		CHECK(cam::test::wait_until([&l_lost] { return l_lost.load() == 1; }, 5s));
		std::vector<std::array<int, 2>> l_pairs(8);
		for (auto& l_pair: l_pairs) {
			CHECK(::socketpair(AF_UNIX, SOCK_STREAM, 0, l_pair.data()) == 0);
		}
		l_release = true;
		l_writer.join();
		std::size_t l_received = 0;
		for (const auto& l_pair: l_pairs) {
			for (const int l_end: l_pair) {
				char l_byte = 0;
				while (::recv(l_end, &l_byte, 1, MSG_DONTWAIT) == 1) {
					++l_received;
				}
			}
		}
		CHECK(l_received == 0);
		for (const auto& l_pair: l_pairs) {
			::close(l_pair[0]);
			::close(l_pair[1]);
		}
		l_stays.close();
	}
#endif

	TEST_CASE("the nodes of the bus are read from another thread while a hello arrives") {
		// For ThreadSanitizer: the hello of a newcomer is held while the bus that stays already has the link; a thread that
		// synchronises with nobody reads its nodes all along, then the hello arrives and names the node of the link on the
		// reader thread
		std::atomic<bool> l_reading{true};
		std::atomic<std::size_t> l_reads{0};
		std::atomic<bool> l_hold{false};
		std::atomic<bool> l_held{false};
		std::atomic<bool> l_release{false};
		std::atomic<bool> l_accepted{false};
		const cam::transport::MachineBus::Handlers l_quiet{
			.m_receive = [](const cam::transport::Address&, std::vector<std::uint8_t>&&) {},
			.m_node_lost = [](const std::string&) {},
			.m_snapshot = [] { return std::vector<std::pair<cam::transport::Address, std::vector<std::uint8_t>>>{}; }};
		cam::transport::MachineBus::Handlers l_stays_handlers = l_quiet;
		l_stays_handlers.m_before_write = [&l_accepted] { l_accepted = true; };  // its own hello: the link is there
		cam::transport::MachineBus::Handlers l_comes_handlers = l_quiet;
		l_comes_handlers.m_before_write = [&l_hold, &l_held, &l_release] {
			if (l_hold.exchange(false)) {
				l_held = true;
				while (!l_release.load()) {
					std::this_thread::sleep_for(1ms);
				}
			}
		};
		cam::transport::MachineBus l_stays("cam-test-hello", "stays-node", 0us, 1 << 20, l_stays_handlers);
		cam::transport::MachineBus l_comes("cam-test-hello", "comes-node", 0us, 1 << 20, l_comes_handlers);
		REQUIRE(l_stays.open());
		std::thread l_poller([&l_stays, &l_reading, &l_reads] {
			while (l_reading.load(std::memory_order_relaxed)) {
				(void) l_stays.linked_nodes();
				l_reads.fetch_add(1, std::memory_order_relaxed);
			}
		});
		// A first read before the newcomer comes, however slow the machine: the poller reads all along its hello
		CHECK(cam::test::wait_until([&l_reads] { return l_reads.load(std::memory_order_relaxed) > 0; }, 5s));
		l_hold = true;
		std::thread l_opener([&l_comes] { (void) l_comes.open(); });
		CHECK(cam::test::wait_until([&l_held, &l_accepted] { return l_held.load() && l_accepted.load(); }, 5s));
		std::this_thread::sleep_for(
			50ms);  // the reader of the bus that stays has taken the new link; the poller reads it
		l_release = true;
		l_opener.join();
		CHECK(cam::test::wait_until([&l_stays] { return l_stays.linked_nodes().size() == 1; }, 5s));
		l_reading.store(false, std::memory_order_relaxed);
		l_poller.join();
		CHECK(l_reads.load() > 0);
		l_comes.close();
		l_stays.close();
	}

	TEST_CASE(
		"a newcomer of another process is given the presence with the directory events since, and continues from the last") {
		// On node a, PEER announces itself with x and adds y before node b opens (b learns them from the snapshot of a),
		// then z (b learns it from the bus): what b gives a newcomer has the three agents and the number of the last event,
		// so the next event follows without a gap, neither lost nor held
		const std::string l_peer_id = "bbbbbbbb-0000-4000-8000-000000000002";
		const auto l_a = cam::transport::open_unshared("loopback://cam-test-directory");
		REQUIRE(l_a);
		const cam::transport::Address l_stream{cam::transport::AddressKind::EnvPresence, "cam-test-directory",
											   l_peer_id};
		const auto l_event = [&l_peer_id](const std::string& p_agent, const cam::transport::DirectoryEventKind p_kind) {
			cam::transport::DirectoryEvent l_directory;
			l_directory.m_event = p_kind;
			l_directory.m_agent_id = "agent-" + p_agent;
			l_directory.m_agent_name = p_agent;
			l_directory.m_environment_id = l_peer_id;
			cam::transport::Envelope l_envelope;
			l_envelope.m_kind = cam::transport::EnvelopeKind::Directory;
			l_envelope.m_payload = std::move(l_directory);
			return l_envelope;
		};
		cam::transport::Endpoint l_peer(l_peer_id, cam::transport::EndpointConfig{});
		REQUIRE(l_peer.attach(l_a.value()));
		cam::transport::Presence l_announced;
		l_announced.m_node_id = l_a.value()->node_id();
		l_announced.m_environment_id = l_peer_id;
		l_announced.m_environment_name = "peer";
		l_announced.m_namespace = "cam-test-directory";
		l_announced.m_agents = {{"agent-x", "x"}};
		cam::transport::Envelope l_presence;
		l_presence.m_kind = cam::transport::EnvelopeKind::Presence;
		l_presence.m_payload = std::move(l_announced);
		REQUIRE(l_peer.enqueue(l_stream, std::move(l_presence)));
		REQUIRE(l_peer.enqueue(l_stream, l_event("y", cam::transport::DirectoryEventKind::AgentAdded)));
		CHECK(l_peer.flush_outbox().empty());

		// The next envelopes an endpoint makes ready, waited for
		const auto l_next = [](cam::transport::Endpoint& p_endpoint) {
			std::vector<cam::transport::Envelope> l_ready;
			(void) cam::test::wait_until([&p_endpoint, &l_ready] { return !(l_ready = p_endpoint.drain()).empty(); },
										 5s);
			return l_ready;
		};
		using Agents = std::vector<std::pair<std::string, std::string>>;
		const auto l_b = cam::transport::open_unshared("loopback://cam-test-directory");
		REQUIRE(l_b);
		cam::transport::Endpoint l_watcher("cccccccc-0000-4000-8000-000000000003", cam::transport::EndpointConfig{});
		REQUIRE(l_watcher.attach(l_b.value()));
		auto l_ready = l_next(l_watcher);
		REQUIRE(l_ready.size() == 1);
		CHECK(l_ready[0].m_sequence == 2);
		CHECK(std::get<cam::transport::Presence>(l_ready[0].m_payload).m_agents ==
			  Agents{{"agent-x", "x"}, {"agent-y", "y"}});
		REQUIRE(l_peer.enqueue(l_stream, l_event("z", cam::transport::DirectoryEventKind::AgentAdded)));
		CHECK(l_peer.flush_outbox().empty());
		CHECK(sequences_of(l_next(l_watcher)) == std::vector<std::uint64_t>{3});

		cam::transport::Endpoint l_newcomer("aaaaaaaa-0000-4000-8000-000000000001",
											cam::transport::EndpointConfig{.m_reorder_turns = 1});
		REQUIRE(l_newcomer.attach(l_b.value()));
		l_ready = l_newcomer.drain();
		REQUIRE(l_ready.size() == 1);
		CHECK(l_ready[0].m_sequence == 3);
		CHECK(std::get<cam::transport::Presence>(l_ready[0].m_payload).m_agents ==
			  Agents{{"agent-x", "x"}, {"agent-y", "y"}, {"agent-z", "z"}});
		REQUIRE(l_peer.enqueue(l_stream, l_event("x", cam::transport::DirectoryEventKind::AgentRemoved)));
		CHECK(l_peer.flush_outbox().empty());
		CHECK(sequences_of(l_next(l_newcomer)) == std::vector<std::uint64_t>{4});
		CHECK(sequences_of(l_next(l_watcher)) == std::vector<std::uint64_t>{4});
		for (const cam::transport::Endpoint* l_endpoint: {&l_watcher, &l_newcomer}) {
			CHECK(l_endpoint->statistics().m_lost == 0);
			CHECK(l_endpoint->statistics().m_out_of_order == 0);
		}
		REQUIRE(l_newcomer.detach());
		REQUIRE(l_watcher.detach());
		REQUIRE(l_peer.detach());
	}

	TEST_CASE("a machine that cannot be joined leaves the loopback to the process, and says why") {
		const ScopedVariable l_long("CAM_LOCAL_DIR",
									(std::filesystem::temp_directory_path() / std::string(200, 'x')).string());
		const auto l_opened = cam::transport::open_unshared("loopback://cam-test-long");
		REQUIRE(l_opened);
		const auto l_loopback = std::dynamic_pointer_cast<cam::transport::LoopbackTransport>(l_opened.value());
		REQUIRE(l_loopback);
		REQUIRE(l_loopback->machine_error());
		CHECK(l_loopback->machine_error()->m_code == cam::transport::ErrorCode::InvalidConfiguration);
		// The environments of the process still meet through it
		cam::Environment l_a({.m_turns = 1, .m_endpoint = {.m_name = "A"}});
		cam::Environment l_b({.m_turns = 1, .m_endpoint = {.m_name = "B"}});
		REQUIRE(l_a.set_network(loopback("cam-test-long")));
		REQUIRE(l_b.set_network(loopback("cam-test-long")));
		REQUIRE(l_a.connect(l_opened.value(), {.m_name = "A"}));
		REQUIRE(l_b.connect(l_opened.value(), {.m_name = "B"}));
		REQUIRE(l_b.environments().size() == 1);
		CHECK(l_b.environments()[0].m_name == "A");
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("the end of an environment or a client of the machine does not wait for the reader of the machine bus") {
		// Without configuration, both join the loopback of the machine, whose reader sleeps in poll() (50 ms at most)
		// while nothing comes; closing the bus wakes it, so their end takes far less than half of that sleep
		SUBCASE("an environment, as the benches") {
			const double l_median = median_ms([] {
				std::optional<cam::Environment> l_environment;
				l_environment.emplace(cam::EnvironmentConfig{.m_turns = 1});
				l_environment->add<OneTurn>("one-turn");
				l_environment->start();
				const auto l_start = std::chrono::steady_clock::now();
				l_environment.reset();
				return elapsed_ms(l_start);
			});
			CHECK(l_median < 25.0);
		}
		SUBCASE("a client") {
			const double l_median = median_ms([] {
				std::optional<cam::Client> l_client;
				l_client.emplace();
				const auto l_start = std::chrono::steady_clock::now();
				l_client.reset();
				return elapsed_ms(l_start);
			});
			CHECK(l_median < 25.0);
		}
		SUBCASE("a bus that is not kept for the next transport") {
			const double l_median = median_ms([] {
				cam::transport::MachineBus l_bus("cam-test-close", "closing-node", 0us, 1 << 20, {});
				REQUIRE(l_bus.open());
				std::this_thread::sleep_for(2ms);  // its reader sleeps
				const auto l_start = std::chrono::steady_clock::now();
				l_bus.close();
				return elapsed_ms(l_start);
			});
			CHECK(l_median < 25.0);
		}
	}

#if !defined(_WIN32)
	TEST_CASE("the socket of a transport that ended serves the next one of the process, for a moment") {
		const std::string l_namespace = "cam-test-kept";
		const std::string l_first = opened_and_left(l_namespace);
		CHECK(sockets_in(l_namespace) == 1);
		SUBCASE("the next one takes it, and another process links with it") {
			const auto l_next = cam::transport::open_unshared("loopback://" + l_namespace);
			REQUIRE(l_next);
			CHECK(socket_names(l_namespace) == std::vector{l_first});
			cam::transport::MachineBus l_peer(l_namespace, "peer-node", 0us, 1 << 20, {});
			REQUIRE(l_peer.open());
			CHECK(cam::test::wait_until(
				[&] { return l_peer.linked_nodes() == std::vector<std::string>{l_next.value()->node_id()}; }, 5s));
			l_peer.close();
		}
		SUBCASE("nobody takes it: it leaves by itself") {
			CHECK(cam::test::wait_until([&] { return sockets_in(l_namespace) == 0; }, 5s));
			CHECK(opened_and_left(l_namespace) != l_first);
		}
		SUBCASE("another process comes: it finds nobody, and the next transport links with it") {
			cam::transport::MachineBus l_peer(l_namespace, "peer-node", 0us, 1 << 20, {});
			REQUIRE(l_peer.open());
			CHECK(cam::test::wait_until([&] { return sockets_in(l_namespace) == 1; }, 500ms));
			CHECK(l_peer.linked_nodes().empty());
			const auto l_next = cam::transport::open_unshared("loopback://" + l_namespace);
			REQUIRE(l_next);
			const auto l_names = socket_names(l_namespace);
			CHECK(std::find(l_names.begin(), l_names.end(), l_first) == l_names.end());
			CHECK(cam::test::wait_until(
				[&] { return l_peer.linked_nodes() == std::vector<std::string>{l_next.value()->node_id()}; }, 5s));
			l_peer.close();
		}
		SUBCASE("another namespace does not take it") {
			CHECK(opened_and_left("cam-test-kept-other") != l_first);
			CHECK(sockets_in(l_namespace) == 0);
		}
		SUBCASE("a child of fork() that ends leaves it to its parent") {
			const pid_t l_child = ::fork();
			REQUIRE(l_child >= 0);
			if (l_child == 0) {
				::alarm(5);  // never waits for a thread that it does not have
				std::exit(0);
			}
			int l_status = -1;
			REQUIRE(::waitpid(l_child, &l_status, 0) == l_child);
			CHECK(l_status == 0);
			CHECK(sockets_in(l_namespace) == 1);
			CHECK(opened_and_left(l_namespace) == l_first);
		}
	}

	TEST_CASE("the socket of a transport that knew another process is closed with it") {
		const std::string l_namespace = "cam-test-known";
		cam::transport::MachineBus l_peer(l_namespace, "peer-node", 0us, 1 << 20, {});
		REQUIRE(l_peer.open());
		REQUIRE(cam::transport::open_unshared("loopback://" + l_namespace));
		CHECK(sockets_in(l_namespace) == 1);  // the peer's
		CHECK(cam::test::wait_until([&] { return l_peer.linked_nodes().empty(); }, 5s));
		l_peer.close();
	}
	TEST_CASE("a rendezvous folder that other users could change is refused; an open folder of the user is closed") {
		using std::filesystem::perms;
		const auto l_closed = [](const std::filesystem::path& p_folder) {
			return (std::filesystem::status(p_folder).permissions() & (perms::group_all | perms::others_all)) ==
				   perms::none;
		};
		const auto l_machine_error = [](const std::string& p_namespace) {
			const auto l_opened = cam::transport::open_unshared("loopback://" + p_namespace);
			REQUIRE(l_opened);
			const auto l_loopback = std::dynamic_pointer_cast<cam::transport::LoopbackTransport>(l_opened.value());
			REQUIRE(l_loopback);
			return l_loopback->machine_error();
		};
		const auto l_parent = std::filesystem::temp_directory_path() / ("cam-open-" + std::to_string(::getpid()));
		const auto l_folder = l_parent / "cam-test-open";
		std::filesystem::create_directories(l_parent);
		{
			// A parent where anyone writes: another user could put a folder of their own in place of the namespace
			std::filesystem::permissions(l_parent, perms::all, std::filesystem::perm_options::replace);
			const ScopedVariable l_local("CAM_LOCAL_DIR", l_parent.string());
			const auto l_error = l_machine_error("cam-test-open");
			REQUIRE(l_error);
			CHECK(l_error->m_code == cam::transport::ErrorCode::InvalidConfiguration);
			CHECK(l_error->m_message ==
				  "the rendezvous folder " + l_parent.string() + " is refused: other users may write in it");
			CHECK(std::filesystem::status(l_parent).permissions() ==
				  perms::all);  // given by CAM_LOCAL_DIR: checked, not changed
		}
		{
			// The parent closed to the writes of the others; the folder of the namespace, found open, is closed
			std::filesystem::permissions(l_parent,
										 perms::owner_all | perms::group_read | perms::group_exec | perms::others_read |
											 perms::others_exec,
										 std::filesystem::perm_options::replace);
			std::filesystem::permissions(l_folder, perms::all, std::filesystem::perm_options::replace);
			const ScopedVariable l_local("CAM_LOCAL_DIR", l_parent.string());
			CHECK_FALSE(l_machine_error("cam-test-open"));
			CHECK(l_closed(l_folder));
			// The folder of the namespace as a link: another folder would be taken for it
			std::filesystem::create_directories(l_parent / "elsewhere");
			const auto l_open_to_reading =
				perms::owner_all | perms::group_read | perms::group_exec | perms::others_read | perms::others_exec;
			std::filesystem::permissions(l_parent / "elsewhere", l_open_to_reading,
										 std::filesystem::perm_options::replace);
			std::filesystem::create_directory_symlink(l_parent / "elsewhere", l_parent / "cam-test-link");
			const auto l_error = l_machine_error("cam-test-link");
			REQUIRE(l_error);
			CHECK(l_error->m_message ==
				  "the rendezvous folder " + (l_parent / "cam-test-link").string() + " is refused: a symbolic link");
			// Refused, not followed: the folder it names keeps its rights
			CHECK(std::filesystem::status(l_parent / "elsewhere").permissions() == l_open_to_reading);
		}
		{
			// Without CAM_LOCAL_DIR, the default parent is closed as well, even found open to reading
			const ScopedVariable l_default("CAM_LOCAL_DIR", "");
			const auto l_default_folder = cam::transport::MachineBus::rendezvous_folder("cam-test-default-parent");
			std::error_code l_ignored;
			std::filesystem::permissions(l_default_folder.parent_path(),
										 perms::owner_all | perms::group_read | perms::group_exec | perms::others_read |
											 perms::others_exec,
										 std::filesystem::perm_options::replace, l_ignored);
			CHECK_FALSE(l_machine_error("cam-test-default-parent"));
			CHECK(l_closed(l_default_folder));
			CHECK(l_closed(l_default_folder.parent_path()));
			std::filesystem::remove_all(l_default_folder, l_ignored);
		}
		{
			// The default parent as a link: whoever made it could point it elsewhere later
			const auto l_named = l_parent / "elsewhere";
			const auto l_link = l_parent / "default";
			std::filesystem::create_directory_symlink(l_named, l_link);
			CHECK(cam::transport::MachineBus::why_unsafe(l_link, cam::transport::MachineBus::Place::DefaultParent) ==
				  "a symbolic link");
			// Given by CAM_LOCAL_DIR, the link is the choice of the user: followed
			const ScopedVariable l_local("CAM_LOCAL_DIR", l_link.string());
			CHECK_FALSE(l_machine_error("cam-test-open"));
		}
		{
			// A parent of root that anyone writes in but no one can empty of the folders of others (sticky, as /tmp)
			const ScopedVariable l_tmp("CAM_LOCAL_DIR", "/tmp");
			const std::string l_namespace = "cam-test-sticky-" + std::to_string(::getpid());
			CHECK_FALSE(l_machine_error(l_namespace));
			CHECK(l_closed(std::filesystem::path("/tmp") / l_namespace));
			std::error_code l_ignored;
			std::filesystem::remove_all(std::filesystem::path("/tmp") / l_namespace, l_ignored);
		}
		std::error_code l_ignored;
		std::filesystem::remove_all(l_parent, l_ignored);
	}
#endif
}

int main(int argc, char** argv) {
	g_self = std::filesystem::absolute(argv[0]).string();
	if (argc == 4 && std::string(argv[1]) == "--peer") {
		return run_peer(argv[2], argv[3]);
	}
	doctest::Context l_context(argc, argv);
	return l_context.run();
}
