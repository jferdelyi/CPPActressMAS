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

// End-to-end transport benchmark: a ping agent in environment A and a
// pong agent in environment B exchange round trips by id through the directory. A round trip takes at least two turns
// (a remote message reaches its agent at the turn after its reception), so the figure measures the transport path, not
// the local one. Three paths:
// - by default, A and B in this process, each its own node of the transport (two Zenoh sessions, two MQTT clients);
// - --shared: A and B in this process through their network, as a program connects them: one transport for both, and
//   the loopback of the process between them;
// - --peer: B in another process, this program started again with --serve; --peer-command CMD starts B with a command
//   of yours instead (another machine, a container), which prints "pong <id>" as --serve does.
// Usage: bench_Transport [--transport loopback|mqtt|zenoh] [--host HOST] [--port PORT] [--pings N] [--trials N]
//                        [--shared | --peer | --peer-command CMD | --serve]
// The host and the port of the meeting point: 127.0.0.1 and, for MQTT, CAM_MQTT_HOST and CAM_MQTT_PORT or 1883, for
// Zenoh 17460 (the first one listens on it, the other connects to it). Exit code 77 when the transport is not compiled
// in or the broker does not answer (skipped).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

#include <Environment.h>
#include <transport/Facade.h>
#include <transport/loopback/LoopbackTransport.h>

#include "PeerProcess.hpp"
#include "common.hpp"

namespace {

	using namespace std::chrono_literals;

	struct Settings {
		std::string m_transport = "loopback";
		std::string m_host;       // empty: CAM_MQTT_HOST for MQTT, otherwise 127.0.0.1
		std::uint16_t m_port = 0;  // 0: the port of the benchmark for the transport
		long m_pings = 2000;
		int m_trials = 5;
		bool m_shared = false;        // A and B through their network: one transport, the loopback between them
		bool m_serve = false;         // B alone, for a ping in another process
		std::string m_peer_command;   // B in another process, started by this command
	};

	const char* const USAGE = "usage: bench_Transport [--transport loopback|mqtt|zenoh] [--host HOST] [--port PORT] [--pings N] [--trials N] "
							  "[--shared | --peer | --peer-command CMD | --serve]\n";

	std::atomic<long> g_received{0};
	std::atomic<bool> g_done{false};

	// Answers every ping with a pong to its sender.
	class Pong final : public cam::Agent {
	public:
		explicit Pong(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			const auto& l_bytes = p_message->as_bytes();
			(void) send(p_message->get_sender(), l_bytes.data(), l_bytes.size());
		}
		void default_action() override {
			if (g_done.load()) {
				stop();
			}
		}
	};

	// Sends a ping, waits for the pong, sends the next one; stops after N round trips (or when asked).
	class Ping final : public cam::Agent {
	public:
		Ping(const std::string& p_name, const cam::AgentId& p_pong_id, const long p_pings) :
				Agent(p_name), m_pong_id(p_pong_id), m_pings(p_pings) {}
		void action(const cam::MessagePointer&) override {
			g_received.fetch_add(1, std::memory_order_relaxed);
			if (++m_count >= m_pings || g_done.load()) {
				g_done.store(true);
				stop();
				return;
			}
			ping();
		}
		void default_action() override {
			if (g_done.load()) {
				stop();
				return;
			}
			if (!m_started && ping()) {
				m_started = true;  // the directory knows the pong agent: the first ping is out
			}
		}
	private:
		bool ping() {
			static const std::string s_payload = "ping";
			return static_cast<bool>(send(m_pong_id, reinterpret_cast<const std::uint8_t*>(s_payload.data()), s_payload.size()));
		}
		cam::AgentId m_pong_id;
		long m_pings;
		long m_count = 0;
		bool m_started = false;
	};

	// Opens the transport of one environment according to the settings. By default, the loopback is the one given, and
	// a network transport goes through a factory of the environment: a transport of its own, without the loopback of the
	// process beside it, so that the two environments of this process talk through the network. With --shared, the
	// environment connects through its network alone, as a program does.
	cam::transport::Result<void> connect(cam::Environment& p_environment, const Settings& p_settings,
										 const std::shared_ptr<cam::transport::Transport>& p_loopback) {
		if (p_settings.m_transport == "loopback" && !p_settings.m_shared) {
			return p_environment.connect(p_loopback);
		}
		if (!p_settings.m_shared) {
			p_environment.set_transport_factory([](const std::string& p_url, cam::transport::TransportConfig p_config) {
				return cam::transport::open_unshared(p_url, std::move(p_config));
			});
		}
		cam::Protocol l_protocol = cam::Protocol::Loopback;
		if (p_settings.m_transport == "mqtt") {
			l_protocol = cam::Protocol::Mqtt;
		} else if (p_settings.m_transport == "zenoh") {
			l_protocol = cam::Protocol::Zenoh;
		}
		const cam::NetworkConfig l_network{.m_protocol = l_protocol, .m_host = p_settings.m_host, .m_port = p_settings.m_port,
										   .m_namespace = "cam-bench"};
		if (const auto l_result = p_environment.set_network(l_network); !l_result) {
			return l_result;
		}
		return p_environment.connect();
	}

	// The environment of the pong in --serve: counts the environments that leave (one ping environment per trial).
	class ServeEnvironment final : public cam::Environment {
	public:
		ServeEnvironment() : Environment(0, cam::EnvironmentMasMode::Sequential) {}
		std::atomic<int> m_departures{0};
	protected:
		void on_environment_left(const cam::transport::EnvironmentInfo&) override { m_departures.fetch_add(1); }
	};

	// --serve: the pong alone, until the ping environments of every trial have left, or 300 s per trial
	int serve(const Settings& p_settings) {
		ServeEnvironment l_environment;
		if (const auto l_result = connect(l_environment, p_settings, nullptr); !l_result) {
			std::cout << "skipped: " << l_result.error().m_message << std::endl;
			return 77;
		}
		const cam::AgentId l_pong = l_environment.add<Pong>("pong");
		std::cout << "pong " << l_pong.str() << std::endl;
		std::thread l_thread(&cam::Environment::start, &l_environment);
		(void) cam::test::wait_until([&] { return l_environment.m_departures.load() >= p_settings.m_trials; },
									 std::chrono::seconds(300) * p_settings.m_trials, 50ms);
		g_done.store(true);
		l_thread.join();
		(void) l_environment.disconnect();
		std::cout << "bye" << std::endl;
		return 0;
	}

	bool has_scheme(const std::string& p_scheme) {
		for (const auto& l_scheme: cam::transport::schemes()) {
			if (l_scheme == p_scheme) {
				return true;
			}
		}
		return false;
	}

} // namespace

int main(int argc, char** argv) {
	Settings l_settings;
	bool l_peer = false;
	for (int i = 1; i < argc; i++) {
		const std::string l_argument = argv[i];
		const char* l_value = i + 1 < argc ? argv[i + 1] : nullptr;
		if (l_argument == "--transport" && l_value) {
			l_settings.m_transport = argv[++i];
		} else if (l_argument == "--host" && l_value) {
			l_settings.m_host = argv[++i];
		} else if (l_argument == "--port" && l_value) {
			l_settings.m_port = static_cast<std::uint16_t>(std::atoi(argv[++i]));
		} else if (l_argument == "--pings" && l_value) {
			l_settings.m_pings = std::atol(argv[++i]);
		} else if (l_argument == "--trials" && l_value) {
			l_settings.m_trials = std::atoi(argv[++i]);
		} else if (l_argument == "--shared") {
			l_settings.m_shared = true;
		} else if (l_argument == "--serve") {
			l_settings.m_serve = true;
		} else if (l_argument == "--peer") {
			l_peer = true;
		} else if (l_argument == "--peer-command" && l_value) {
			l_settings.m_peer_command = argv[++i];
		} else {
			std::cerr << USAGE;
			return 2;
		}
	}
	const int l_modes = (l_settings.m_shared ? 1 : 0) + (l_settings.m_serve ? 1 : 0) + (l_peer ? 1 : 0) + (l_settings.m_peer_command.empty() ? 0 : 1);
	const bool l_network = l_settings.m_transport == "mqtt" || l_settings.m_transport == "zenoh";
	if ((!l_network && l_settings.m_transport != "loopback") || l_modes > 1 || ((l_modes == 1 && !l_settings.m_shared) && !l_network)) {
		std::cerr << USAGE;  // another process needs a network transport
		return 2;
	}
	if (l_settings.m_transport == "mqtt") {
		const char* l_host = std::getenv("CAM_MQTT_HOST");
		const char* l_port = std::getenv("CAM_MQTT_PORT");
		if (l_settings.m_host.empty() && l_host) {
			l_settings.m_host = l_host;
		}
		if (l_settings.m_port == 0) {
			l_settings.m_port = static_cast<std::uint16_t>(l_port ? std::atoi(l_port) : 1883);
		}
	}
	if (l_settings.m_transport == "zenoh" && l_settings.m_port == 0) {
		l_settings.m_port = 17460;
	}
	if (l_settings.m_host.empty()) {
		l_settings.m_host = "127.0.0.1";
	}
	if (l_settings.m_transport != "loopback" && !has_scheme(l_settings.m_transport)) {
		std::cout << "skipped: this build has no " << l_settings.m_transport << " transport\n";
		return 77;
	}

	if (l_settings.m_serve) {
		return serve(l_settings);
	}
	if (l_peer) {
		l_settings.m_peer_command = "\"" + std::filesystem::absolute(argv[0]).string() + "\" --serve --transport " + l_settings.m_transport +
									" --host " + l_settings.m_host + " --port " + std::to_string(l_settings.m_port) + " --trials " +
									std::to_string(l_settings.m_trials);
	}
	// B in another process, started before the trials: with Zenoh it is the listening peer A connects to
	std::optional<cam::test::PeerProcess> l_server;
	std::optional<cam::AgentId> l_remote_pong;
	if (!l_settings.m_peer_command.empty()) {
		l_server.emplace(l_settings.m_peer_command);
		const auto l_pong_text = l_server->wait_for_prefix("pong ", 60s);
		l_remote_pong = l_pong_text ? cam::AgentId::parse(*l_pong_text) : std::nullopt;
		if (!l_remote_pong) {
			for (const auto& l_line: l_server->lines()) {
				std::cout << l_line << std::endl;
			}
			std::cout << "skipped: the pong process did not start" << std::endl;
			return 77;
		}
	}
	const char* l_path = l_server ? "peer process" : (l_settings.m_shared ? "shared, loopback of the process" : "two nodes in this process");
	std::cout << "Transport " << l_settings.m_transport << " (" << l_path << "), " << l_settings.m_pings << " round trips per trial" << std::endl;
	double l_total_rate = 0.0;
	for (int l_trial = 1; l_trial <= l_settings.m_trials; l_trial++) {
		g_received = 0;
		g_done = false;
		// One transport instance per environment (two nodes), opened outside the timed zone.
		std::shared_ptr<cam::transport::Transport> l_loopback;
		if (l_settings.m_transport == "loopback") {
			cam::transport::LoopbackOptions l_options;
			l_options.m_serialize = true;
			l_loopback = std::make_shared<cam::transport::LoopbackTransport>(cam::transport::TransportConfig{}, l_options);
			if (!l_loopback->open()) {
				return 1;
			}
		}
		cam::Environment l_environment_a(0, cam::EnvironmentMasMode::Sequential);
		cam::Environment l_environment_b(0, cam::EnvironmentMasMode::Sequential);
		// A first: with Zenoh in this process it is the listening peer B connects to.
		if (const auto l_result = connect(l_environment_a, l_settings, l_loopback); !l_result) {
			std::cout << "skipped: " << l_result.error().m_message << std::endl;
			return 77;
		}
		if (!l_server) {
			if (const auto l_result = connect(l_environment_b, l_settings, l_loopback); !l_result) {
				std::cout << "skipped: " << l_result.error().m_message << std::endl;
				return 77;
			}
		}
		const cam::AgentId l_pong = l_server ? *l_remote_pong : l_environment_b.add<Pong>("pong");
		l_environment_a.add<Ping>("ping", l_pong, l_settings.m_pings);

		// Watchdog: a trial that does not finish within 300 s is abandoned (the keepers stop the environments).
		std::atomic<bool> l_finished{false};
		std::thread l_watchdog([&] {
			for (int i = 0; i < 3000 && !l_finished.load(); i++) {
				std::this_thread::sleep_for(100ms);
			}
			if (!l_finished.load()) {
				g_done.store(true);
			}
		});
		const bench::Stopwatch l_stopwatch;
		std::thread l_thread_b;
		if (!l_server) {
			l_thread_b = std::thread(&cam::Environment::start, &l_environment_b);
		}
		std::thread l_thread_a(&cam::Environment::start, &l_environment_a);
		l_thread_a.join();
		if (l_thread_b.joinable()) {
			l_thread_b.join();
		}
		const double l_milliseconds = static_cast<double>(l_stopwatch.elapsed_us()) / 1000.0;
		l_finished.store(true);
		l_watchdog.join();
		if (g_received.load() < l_settings.m_pings) {
			std::cout << "skipped: only " << g_received.load() << " round trips within 300 s" << std::endl;
			return 77;
		}

		const long l_messages = g_received.load() * 2;  // a ping and a pong per round trip
		const double l_rate = l_milliseconds > 0.0 ? static_cast<double>(l_messages) / l_milliseconds : 0.0;
		l_total_rate += l_rate;
		std::cout << "Trial " << l_trial << "\n" << l_messages << " msg\n" << static_cast<long>(l_milliseconds) << " ms\n"
				  << (l_milliseconds * 1000.0 / static_cast<double>(g_received.load() > 0 ? g_received.load() : 1)) << " us per round trip\n" << std::endl;
		(void) l_environment_a.disconnect();  // the pong process counts this departure
		if (!l_server) {
			(void) l_environment_b.disconnect();
		}
	}
	std::cout << (l_total_rate / l_settings.m_trials) << " msg/ms\n";
	if (l_server && l_server->finish() != 0) {
		std::cout << "the pong process failed" << std::endl;
		return 1;
	}
	return 0;
}
