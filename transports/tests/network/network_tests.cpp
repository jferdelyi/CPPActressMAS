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

// Network behaviour through the MQTT transport: delivery to a remote agent, discovery of the other
// environments, migration there and back, isolation of two namespaces, reconnection. Each environment
// of this process is its own node (one connection) on the broker given by CAM_MQTT_HOST and
// CAM_MQTT_PORT; without them, if the port does not answer, or if this build has no MQTT transport, the
// whole executable skips with exit code 77 (CTest SKIP_RETURN_CODE). The reconnection test also needs
// CAM_MQTT_BROKER_CONTROL (path of a script accepting "stop" and "start"); it is skipped otherwise.
// Every wait is a condition with a deadline, never a fixed sleep.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>
#if !defined(_WIN32)
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <transport/ThreadSanitizer.h>
#include <transport/all/Transports.h>
#if CAM_TRANSPORT_MQTT
#include <transport/mqtt/MqttTransport.h>
#endif

#include "Peer.hpp"
#include "PeerProcess.hpp"
#include "Recorder.hpp"
#include "environment.hpp"
#include "tcp_probe.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	std::string g_url;  // mqtt://host:port, for the facade
	std::string g_host;
	std::uint16_t g_port = 0;
	std::string g_broker_control;
	// A listener of the broker for MQTTS, the authority that signed it and another one (CAM_MQTT_TLS_PORT,
	// CAM_MQTT_CA_FILE, CAM_MQTT_OTHER_CA_FILE): the TLS cases are skipped without them
	std::uint16_t g_tls_port = 0;
	std::string g_ca_file;
	std::string g_other_ca_file;
	cam::test::Recorder g_recorder;

	constexpr int TURN_DELAY_MS = 20;
	constexpr int MAX_TURNS = 600;  // 12 s of simulation at most per environment

	// Keeps its environment alive until the test raises the stop flag or MAX_TURNS turns elapsed, then
	// stops so that start() returns. The test never removes an agent from outside during a turn.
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

	// Records the messages it receives; stops with the keepers so that its environment ends.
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

	// Sends one message by id to an agent of another environment, retrying every turn until the
	// directory knows the receiver; stops with the keepers.
	struct RemoteSender final : cam::Agent {
		RemoteSender(const std::string& p_name, cam::AgentId p_target_id) : Agent(p_name), m_target_id(p_target_id) {}
		void default_action() override {
			if (!m_sent && send(m_target_id, json("hello from afar"))) {
				m_sent = true;
				g_recorder.record(get_name() + ":sent");
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		cam::AgentId m_target_id;
		bool m_sent = false;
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

	// Sends "ping<n>" by id every 25 turns (reconnection test).
	struct Pinger final : cam::Agent {
		Pinger(const std::string& p_name, cam::AgentId p_target_id) : Agent(p_name), m_target_id(p_target_id) {}
		void default_action() override {
			if (++m_turns % 25 == 0) {
				(void) send(m_target_id, json("ping" + std::to_string(m_turns / 25)));
			}
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		cam::AgentId m_target_id;
		int m_turns = 0;
	};

	// Broadcasts "wave" on the network at its second turn; stops with the keepers.
	struct Waver final : cam::Agent {
		explicit Waver(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			if (!m_done) {
				m_done = true;
				(void) broadcast(json("wave"), cam::transport::SendOptions{.m_scope = cam::transport::Scope::Network});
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
			const std::string l_text = "w" + std::to_string(m_next++);
			(void) broadcast(l_text, cam::transport::SendOptions{.m_scope = cam::transport::Scope::Network});
			g_recorder.record(get_name() + ":" + l_text);
			if (g_stop_keepers.load()) {
				stop();
			}
		}

	private:
		int m_next = 0;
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

	// The broker is shared: two test processes running at once (two machines, two presets) must not meet,
	// so every namespace of this process carries a random suffix.
	const std::string& process_suffix() {
		static const std::string s_suffix = [] {
			std::random_device l_device;
			return std::to_string(l_device() % 1000000);
		}();
		return s_suffix;
	}

	// One node per environment on the broker, in the namespace of the test.
	cam::NetworkConfig mqtt(const std::string& p_namespace, const cam::Codec p_codec = cam::Codec::Protobuf) {
		return {.m_protocol = cam::Protocol::Mqtt,
				.m_host = g_host,
				.m_port = g_port,
				.m_namespace = p_namespace + "-" + process_suffix(),
				.m_codec = p_codec};
	}

	// ThreadSanitizer names the frames of a race through another program (atos on macOS), and stops this one for up to
	// 8 s meanwhile, a report that a suppression then hides included: a connection under way needs more than its 5 s.
#if defined(CAM_THREAD_SANITIZER)
	const std::chrono::milliseconds CONNECT_TIMEOUT{20000};
#else
	const std::chrono::milliseconds CONNECT_TIMEOUT = cam::transport::TransportConfig{}.m_connect_timeout;
#endif

	// Through a factory of the environment: an MQTT client of its own, without the loopback of the process beside it,
	// so that two environments of this process talk through the broker.
	cam::transport::Result<void> connect(cam::Environment& p_environment, cam::NetworkConfig p_network) {
		p_environment.set_transport_factory([](const std::string& p_url, cam::transport::TransportConfig p_config) {
			p_config.m_connect_timeout = CONNECT_TIMEOUT;
			return cam::transport::open_unshared(p_url, std::move(p_config));
		});
		if (auto l_result = p_environment.set_network(std::move(p_network)); !l_result) {
			return l_result;
		}
		return p_environment.connect();
	}

	// Without a factory: MQTT, and the loopback of the process beside it.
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

	/**
	 * The default action of SIGPIPE, which ends the program, for the time of a scope (nothing on Windows, which has no
	 * SIGPIPE). zenoh-c ignores SIGPIPE for the whole process when it loads: in this program, which links it, a write
	 * that raises SIGPIPE would pass unseen, while it ends a program without Zenoh.
	 **/
	class DefaultSigpipe {
	public:
		DefaultSigpipe() {
#if !defined(_WIN32)
			m_previous = std::signal(SIGPIPE, SIG_DFL);
#endif
		}

		~DefaultSigpipe() {
#if !defined(_WIN32)
			std::signal(SIGPIPE, m_previous);
#endif
		}

		DefaultSigpipe(const DefaultSigpipe&) = delete;
		DefaultSigpipe& operator=(const DefaultSigpipe&) = delete;

	private:
#if !defined(_WIN32)
		/**
		 * The action before.
		 **/
		void (*m_previous)(int) = SIG_DFL;
#endif
	};

	// A broker over TLS whose certificate is refused: the failure comes at once with the reason of the library, not as
	// a broker that does not answer at the end of the connection timeout (5 s by default)
	void check_certificate_refused(const std::string& p_url) {
		const auto l_start = std::chrono::steady_clock::now();
		const auto l_refused = cam::transport::open_unshared(p_url);
		const auto l_elapsed = std::chrono::steady_clock::now() - l_start;
		REQUIRE_FALSE(l_refused);
		INFO(l_refused.error().m_message);
		CHECK(l_refused.error().m_code == cam::transport::ErrorCode::TransportFailure);
		CHECK(l_refused.error().m_message.find("certificate") != std::string::npos);
		CHECK(l_elapsed < 2s);
	}

#if CAM_TRANSPORT_MQTT && !defined(_WIN32)
	/**
	 * A TCP relay on 127.0.0.1 to a broker, which resets on demand the connections it carries (RST, as a broken link
	 * would): the client reads the reset, then writes on a connection already gone.
	 **/
	class ResettingRelay {
	public:
		/**
		 * Listens on a free port of 127.0.0.1 and relays each connection to the broker.
		 * @param p_host Host of the broker
		 * @param p_port Port of the broker
		 **/
		ResettingRelay(std::string p_host, const std::uint16_t p_port) : m_host(std::move(p_host)), m_port(p_port) {
			m_listener = ::socket(AF_INET, SOCK_STREAM, 0);
			sockaddr_in l_address{};
			l_address.sin_family = AF_INET;
			l_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			socklen_t l_length = sizeof(l_address);
			if (m_listener < 0 || ::bind(m_listener, reinterpret_cast<sockaddr*>(&l_address), l_length) != 0 ||
				::listen(m_listener, 4) != 0 ||
				::getsockname(m_listener, reinterpret_cast<sockaddr*>(&l_address), &l_length) != 0) {
				return;
			}
			m_listen_port = ntohs(l_address.sin_port);
			m_thread = std::thread(&ResettingRelay::run, this);
		}

		ResettingRelay(const ResettingRelay&) = delete;
		ResettingRelay& operator=(const ResettingRelay&) = delete;

		~ResettingRelay() {
			m_stop = true;
			if (m_thread.joinable()) {
				m_thread.join();
			}
			if (m_listener >= 0) {
				::close(m_listener);
			}
		}

		/**
		 * @return The port it listens on, 0 if it could not listen
		 **/
		[[nodiscard]] std::uint16_t port() const { return m_listen_port; }

		/**
		 * Resets the connections it carries now; the next ones are relayed again.
		 **/
		void reset() { m_reset = true; }

	private:
		/**
		 * A connection of a client and the one it opened to the broker.
		 **/
		struct Pair {
			int m_client = -1;
			int m_broker = -1;
		};

		// A connection to the broker, -1 if it does not answer
		[[nodiscard]] int connect_broker() const {
			addrinfo l_hints{};
			l_hints.ai_family = AF_INET;
			l_hints.ai_socktype = SOCK_STREAM;
			addrinfo* l_result = nullptr;
			if (getaddrinfo(m_host.c_str(), std::to_string(m_port).c_str(), &l_hints, &l_result) != 0 || !l_result) {
				return -1;
			}
			int l_socket = ::socket(l_result->ai_family, l_result->ai_socktype, l_result->ai_protocol);
			if (l_socket >= 0 && ::connect(l_socket, l_result->ai_addr, l_result->ai_addrlen) != 0) {
				::close(l_socket);
				l_socket = -1;
			}
			freeaddrinfo(l_result);
			return l_socket;
		}

		// Copies what one side sent to the other; false once either side is gone
		static bool forward(const int p_from, const int p_to) {
			char l_buffer[16384];
			const ssize_t l_read = ::recv(p_from, l_buffer, sizeof(l_buffer), 0);
			if (l_read <= 0) {
				return false;
			}
			for (ssize_t l_done = 0; l_done < l_read;) {
				const ssize_t l_sent =
					::send(p_to, l_buffer + l_done, static_cast<std::size_t>(l_read - l_done), MSG_NOSIGNAL);
				if (l_sent <= 0) {
					return false;
				}
				l_done += l_sent;
			}
			return true;
		}

		static void close_pair(const Pair& p_pair) {
			::close(p_pair.m_client);
			::close(p_pair.m_broker);
		}

		void run() {
			std::vector<Pair> l_pairs;
			while (!m_stop) {
				if (m_reset.exchange(false)) {
					for (const Pair& l_pair: l_pairs) {
						const linger l_abort{1, 0};  // the close sends a RST, not a FIN
						setsockopt(l_pair.m_client, SOL_SOCKET, SO_LINGER, &l_abort, sizeof(l_abort));
						close_pair(l_pair);
					}
					l_pairs.clear();
				}
				std::vector<pollfd> l_polled{{m_listener, POLLIN, 0}};
				for (const Pair& l_pair: l_pairs) {
					l_polled.push_back({l_pair.m_client, POLLIN, 0});
					l_polled.push_back({l_pair.m_broker, POLLIN, 0});
				}
				if (::poll(l_polled.data(), static_cast<nfds_t>(l_polled.size()), 20) <= 0) {
					continue;
				}
				std::vector<Pair> l_kept;
				for (std::size_t l_index = 0; l_index < l_pairs.size(); ++l_index) {
					const Pair& l_pair = l_pairs[l_index];
					const bool l_alive =
						(l_polled[1 + 2 * l_index].revents == 0 || forward(l_pair.m_client, l_pair.m_broker)) &&
						(l_polled[2 + 2 * l_index].revents == 0 || forward(l_pair.m_broker, l_pair.m_client));
					if (l_alive) {
						l_kept.push_back(l_pair);
					} else {
						close_pair(l_pair);
					}
				}
				l_pairs = std::move(l_kept);
				if ((l_polled[0].revents & POLLIN) != 0) {
					const int l_client = ::accept(m_listener, nullptr, nullptr);
					const int l_broker = l_client >= 0 ? connect_broker() : -1;
					if (l_broker >= 0) {
						l_pairs.push_back({l_client, l_broker});
					} else if (l_client >= 0) {
						::close(l_client);
					}
				}
			}
			for (const Pair& l_pair: l_pairs) {
				close_pair(l_pair);
			}
		}

		/**
		 * Host of the broker.
		 **/
		std::string m_host;

		/**
		 * Port of the broker.
		 **/
		std::uint16_t m_port;

		/**
		 * The socket it listens on.
		 **/
		int m_listener = -1;

		/**
		 * The port it listens on, 0 if it could not listen.
		 **/
		std::uint16_t m_listen_port = 0;

		/**
		 * Set to stop the relay.
		 **/
		std::atomic<bool> m_stop{false};

		/**
		 * Set to reset the connections carried now.
		 **/
		std::atomic<bool> m_reset{false};

		/**
		 * The thread that relays.
		 **/
		std::thread m_thread;
	};

	/**
	 * A broker that takes one connection, reads its CONNECT and gives the answer of the test: a refusal, or none at all.
	 **/
	class FakeBroker {
	public:
		explicit FakeBroker(std::vector<std::uint8_t> p_answer) {
			sockaddr_in l_address{};
			l_address.sin_family = AF_INET;
			l_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			socklen_t l_length = sizeof(l_address);
			m_listener = ::socket(AF_INET, SOCK_STREAM, 0);
			if (m_listener < 0 || ::bind(m_listener, reinterpret_cast<sockaddr*>(&l_address), l_length) != 0 ||
				::listen(m_listener, 4) != 0 ||
				::getsockname(m_listener, reinterpret_cast<sockaddr*>(&l_address), &l_length) != 0) {
				return;
			}
			m_port = ntohs(l_address.sin_port);
			m_thread = std::thread([this, l_answer = std::move(p_answer)] { serve(l_answer); });
		}
		FakeBroker(const FakeBroker&) = delete;
		FakeBroker& operator=(const FakeBroker&) = delete;
		~FakeBroker() {
			m_stop.store(true);
			if (m_thread.joinable()) {
				m_thread.join();
			}
			if (m_listener >= 0) {
				::close(m_listener);
			}
		}

		// "tcp://127.0.0.1:<port>", as the configuration of a transport names its broker
		[[nodiscard]] std::string endpoint() const { return "tcp://127.0.0.1:" + std::to_string(m_port); }

		// The CONNECT it read, once: to call after an opening that got its answer
		[[nodiscard]] std::string connect_packet() { return m_connect.get_future().get(); }

	private:
		void serve(const std::vector<std::uint8_t>& p_answer) {
			if (!readable(m_listener)) {
				return;
			}
			const int l_client = ::accept(m_listener, nullptr, nullptr);
			std::array<char, 1024> l_connect{};
			const auto l_size = readable(l_client) ? ::recv(l_client, l_connect.data(), l_connect.size(), 0) : 0;
			m_connect.set_value(std::string(l_connect.data(), l_size > 0 ? static_cast<std::size_t>(l_size) : 0));
			if (!p_answer.empty()) {
				(void) ::send(l_client, p_answer.data(), p_answer.size(), 0);
			}
			// As a broker does, it closes the connection once the client ended its side
			while (readable(l_client) && ::recv(l_client, l_connect.data(), l_connect.size(), 0) > 0) {}
			::close(l_client);
		}

		// Wait for something to read, until the end of the test
		[[nodiscard]] bool readable(const int p_socket) const {
			while (!m_stop.load()) {
				pollfd l_polled{p_socket, POLLIN, 0};
				if (::poll(&l_polled, 1, 20) > 0) {
					return true;
				}
			}
			return false;
		}

		int m_listener = -1;
		std::uint16_t m_port = 0;
		std::promise<std::string> m_connect;
		std::atomic<bool> m_stop{false};
		std::thread m_thread;
	};
#endif

	// This program, started again as a peer: --peer serve <broker port> <namespace>
	std::string g_self;

	std::string peer_command(const std::string& p_namespace) {
		return "\"" + g_self + "\" --peer serve " + std::to_string(g_port) + " " + p_namespace;
	}

	// The peer mode of this program, on the broker of the environment variables
	int run_peer(const std::string& p_scenario, const std::string& p_port, const std::string& p_namespace) {
		if (p_scenario != "serve") {
			std::cout << "unknown peer scenario: " << p_scenario << std::endl;
			return 2;
		}
		cam::test::peer::leave_machine_bus();  // this test is about the network: the two processes meet only through it
		const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Mqtt,
										   .m_host = g_host,
										   .m_port = static_cast<std::uint16_t>(std::stoi(p_port)),
										   .m_namespace = p_namespace};
		return cam::test::peer::serve<Traveler>(l_network, g_recorder, g_stop_keepers);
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

	bool recorded_prefix(const std::string& p_prefix) {
		for (const auto& l_entry: g_recorder.entries()) {
			if (l_entry.rfind(p_prefix, 0) == 0) {
				return true;
			}
		}
		return false;
	}

}  // namespace

TEST_SUITE("mqtt") {

	TEST_CASE("a message sent by id to an agent of another environment is delivered through the broker") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, mqtt("cam-test-delivery")));
		REQUIRE(connect(l_env_b, mqtt("cam-test-delivery")));

		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");

		const bool l_delivered =
			run_until({&l_env_b, &l_env_a}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		CHECK(l_delivered);
		CHECK(g_recorder.count_of("receiver:\"hello from afar\"") == 1);
		CHECK(g_recorder.contains(
			"format:[sender -> receiver]: \"hello from afar\""));  // the name of the sender crossed the broker
		CHECK(g_recorder.contains("sender:sent"));
		CHECK(l_env_a.statistics().m_sent >= 1);
		CHECK(l_env_b.statistics().m_delivered >= 1);
		CHECK(l_env_b.statistics().m_rejected == 0);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("the messages of one sender cross the broker in the order they were sent") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, mqtt("cam-test-order")));
		REQUIRE(connect(l_env_b, mqtt("cam-test-order")));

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

	TEST_CASE("a transport is opened once and a closed port is refused") {
		const auto l_opened = cam::transport::open(g_url + "/cam-test-open-" + process_suffix());
		REQUIRE(l_opened);
		const auto l_again = l_opened.value()->open();
		CHECK_FALSE(l_again);
		CHECK(l_again.error().m_code == cam::transport::ErrorCode::AlreadyConnected);
		CHECK(l_opened.value()->close(2s));
		// Nothing listens on port 1: the connection is refused at once, no broker involved.
		const auto l_refused = cam::transport::open("mqtt://127.0.0.1:1/cam-test-open");
		CHECK_FALSE(l_refused);
	}

#if CAM_TRANSPORT_MQTT && !defined(_WIN32)
	TEST_CASE("a broker that refuses the connection or never answers fails the opening, which says why") {
		// A CONNACK of MQTT 5 then of MQTT 3.1.1: not authorized
		const std::vector<std::uint8_t> l_refusal_5{0x20, 0x03, 0x00, 0x87, 0x00};
		const std::vector<std::uint8_t> l_refusal_3{0x20, 0x02, 0x00, 0x05};
		for (const bool l_mqtt5: {true, false}) {
			CAPTURE(l_mqtt5);
			FakeBroker l_broker(l_mqtt5 ? l_refusal_5 : l_refusal_3);
			cam::transport::TransportConfig l_config{.m_namespace = "cam-test-refused",
													 .m_endpoint = l_broker.endpoint()};
			l_config.m_session_expiry = 258s;
			l_config.m_username = "reader";
			l_config.m_password = "wrong";
			cam::transport::MqttTransport l_transport(l_config, {.m_mqtt5 = l_mqtt5});
			const auto l_opened = l_transport.open();
			REQUIRE_FALSE(l_opened);
			CHECK(l_opened.error().m_category == cam::transport::ErrorCategory::Transport);
			CHECK(l_opened.error().m_message.starts_with("connection refused by the broker: "));
			// "Not authorized" or "not authorised": each version of MQTT has its own table of reasons
			CHECK(l_opened.error().m_message.find("ot authori") != std::string::npos);
			// The credentials, each after its length, and in MQTT 5 the expiry of the session (property 0x11, seconds)
			const std::string l_connect = l_broker.connect_packet();
			CHECK(l_connect.ends_with(std::string("\x00\x06reader\x00\x05wrong", 15)));
			CHECK((l_connect.find(std::string("\x11\x00\x00\x01\x02", 5)) != std::string::npos) == l_mqtt5);
		}
		const FakeBroker l_silent({});
		cam::transport::MqttTransport l_transport(
			{.m_namespace = "cam-test-silent", .m_endpoint = l_silent.endpoint(), .m_connect_timeout = 200ms});
		const auto l_opened = l_transport.open();
		REQUIRE_FALSE(l_opened);
		CHECK(l_opened.error().m_code == cam::transport::ErrorCode::Timeout);
		CHECK(l_opened.error().m_message == "no answer from the broker " + l_silent.endpoint());
	}

	TEST_CASE(
		"over TLS, a certificate of the client without an authority file, or a file that is not there, is refused") {
		// Refused before any connection: nothing listens on port 1
		const auto l_open = [](const std::string& p_ca_file) {
			cam::transport::TransportConfig l_config{.m_namespace = "cam-test-tls-files",
													 .m_endpoint = "ssl://127.0.0.1:1"};
			l_config.m_tls = true;
			l_config.m_ca_file = p_ca_file;
			l_config.m_certificate_file = "client.crt";
			l_config.m_key_file = "client.key";
			return cam::transport::MqttTransport(l_config).open();
		};
		const auto l_alone = l_open("");
		REQUIRE_FALSE(l_alone);
		CHECK(l_alone.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		const auto l_absent = l_open("no-such-authority.crt");
		REQUIRE_FALSE(l_absent);
		CHECK(l_absent.error().m_message.starts_with("TLS configuration failed: "));
	}
#endif

	TEST_CASE("a message crosses a broker over TLS, whose certificate is checked against the authority given") {
		if (g_tls_port == 0) {
			MESSAGE("skipped: CAM_MQTT_TLS_PORT, CAM_MQTT_CA_FILE and CAM_MQTT_OTHER_CA_FILE not set");
			return;
		}
		const DefaultSigpipe l_sigpipe;  // as in a program without Zenoh
		g_recorder.clear();
		auto l_network = mqtt("cam-test-tls");
		l_network.m_protocol = cam::Protocol::Mqtts;
		l_network.m_port = g_tls_port;
		l_network.m_ca_file = g_ca_file;
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, l_network));
		REQUIRE(connect(l_env_b, l_network));

		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<RemoteSender>("sender", l_receiver);
		l_env_a.add<Keeper>("keeper-a");

		const auto l_arrived = [] { return g_recorder.contains("receiver:\"hello from afar\""); };
		const bool l_delivered = run_until({&l_env_b, &l_env_a}, l_arrived, 15s);
		CHECK(l_delivered);
		CHECK(g_recorder.count_of("receiver:\"hello from afar\"") == 1);
		CHECK(l_env_b.statistics().m_rejected == 0);
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	TEST_CASE("a broker over TLS whose certificate another authority signed is refused, unless the check is off") {
		if (g_tls_port == 0) {
			MESSAGE("skipped: CAM_MQTT_TLS_PORT, CAM_MQTT_CA_FILE and CAM_MQTT_OTHER_CA_FILE not set");
			return;
		}
		const DefaultSigpipe l_sigpipe;  // as in a program without Zenoh
		const std::string l_namespace = "cam-test-tls-" + process_suffix();
		const std::string l_url = "mqtts://" + g_host + ":" + std::to_string(g_tls_port) + "/" + l_namespace;
		SUBCASE("another authority: refused") {
			check_certificate_refused(l_url + "?ca=" + g_other_ca_file);
		}
		SUBCASE("the check off: accepted, encrypted but trusting anyone") {
			const auto l_accepted = cam::transport::open_unshared(l_url + "?ca=" + g_other_ca_file + "&verify=0");
			REQUIRE(l_accepted);
			CHECK(l_accepted.value()->close(2s));
		}
		SUBCASE("the authority that signed it: accepted") {
			const auto l_accepted = cam::transport::open_unshared(l_url + "?ca=" + g_ca_file);
			REQUIRE(l_accepted);
			CHECK(l_accepted.value()->close(2s));
		}
	}

	TEST_CASE("without an authority file, a broker over TLS is checked against the authorities of the system") {
		if (g_tls_port == 0) {
			MESSAGE("skipped: CAM_MQTT_TLS_PORT, CAM_MQTT_CA_FILE and CAM_MQTT_OTHER_CA_FILE not set");
			return;
		}
		const DefaultSigpipe l_sigpipe;  // as in a program without Zenoh
		const std::string l_namespace = "cam-test-tls-system-" + process_suffix();
		const std::string l_url = "mqtts://" + g_host + ":" + std::to_string(g_tls_port) + "/" + l_namespace;
		// OpenSSL reads the file of the authorities of the system in SSL_CERT_FILE
		SUBCASE("an authority of the system signed it: accepted") {
			const cam::test::ScopedVariable l_system("SSL_CERT_FILE", g_ca_file);
			const auto l_accepted = cam::transport::open_unshared(l_url);
			REQUIRE(l_accepted);
			CHECK(l_accepted.value()->close(2s));
		}
		SUBCASE("no authority of the system signed it: refused") {
			const cam::test::ScopedVariable l_system("SSL_CERT_FILE", g_other_ca_file);
			check_certificate_refused(l_url);
		}
		SUBCASE("the check off: accepted") {
			const auto l_accepted = cam::transport::open_unshared(l_url + "?verify=0");
			REQUIRE(l_accepted);
			CHECK(l_accepted.value()->close(2s));
		}
		SUBCASE("a certificate of the client without the file of the authority: refused before connecting") {
			const auto l_refused = cam::transport::open_unshared(l_url + "?cert=" + g_ca_file + "&key=" + g_ca_file);
			REQUIRE_FALSE(l_refused);
			CHECK(l_refused.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		}
	}

#if !defined(_WIN32)
	TEST_CASE("over TLS the transport ignores a default SIGPIPE and keeps a handler of the application") {
		if (g_tls_port == 0) {
			MESSAGE("skipped: CAM_MQTT_TLS_PORT, CAM_MQTT_CA_FILE and CAM_MQTT_OTHER_CA_FILE not set");
			return;
		}
		const DefaultSigpipe l_sigpipe;  // as in a program without Zenoh
		const std::string l_url = "mqtts://" + g_host + ":" + std::to_string(g_tls_port) + "/cam-test-tls-sigpipe-" +
								  process_suffix() + "?ca=" + g_ca_file;
		const auto l_action = [] {
			struct sigaction l_current{};
			(void) sigaction(SIGPIPE, nullptr, &l_current);
			return l_current.sa_handler;
		};
		SUBCASE("the default action: ignored") {
			const auto l_opened = cam::transport::open_unshared(l_url);
			REQUIRE(l_opened);
			CHECK(l_action() == SIG_IGN);
			CHECK(l_opened.value()->close(2s));
		}
		SUBCASE("a handler of the application: kept") {
			void (*const l_handler)(int) = [](int) {};
			std::signal(SIGPIPE, l_handler);
			const auto l_opened = cam::transport::open_unshared(l_url);
			REQUIRE(l_opened);
			CHECK(l_action() == l_handler);
			CHECK(l_opened.value()->close(2s));
		}
	}
#endif

#if CAM_TRANSPORT_MQTT && !defined(_WIN32)
	TEST_CASE("a connection over TLS reset under the transport is reported and recovered and the process goes on") {
		if (g_tls_port == 0) {
			MESSAGE("skipped: CAM_MQTT_TLS_PORT, CAM_MQTT_CA_FILE and CAM_MQTT_OTHER_CA_FILE not set");
			return;
		}
		const DefaultSigpipe l_sigpipe;  // as in a program without Zenoh
		ResettingRelay l_relay(g_host, g_tls_port);
		REQUIRE(l_relay.port() != 0);
		g_recorder.clear();
		auto l_network = mqtt("cam-test-tls-reset");
		l_network.m_protocol = cam::Protocol::Mqtts;
		l_network.m_host = "127.0.0.1";
		l_network.m_port = l_relay.port();
		l_network.m_ca_file = g_ca_file;
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, l_network));
		REQUIRE(connect(l_env_b, mqtt("cam-test-tls-reset")));
		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<Pinger>("pinger", l_receiver);
		l_env_a.add<Keeper>("keeper-a");
		const auto l_pings = [] {
			std::set<std::string> l_found;
			for (const auto& l_entry: g_recorder.entries()) {
				if (l_entry.rfind("receiver:\"ping", 0) == 0) {
					l_found.insert(l_entry);
				}
			}
			return l_found.size();
		};

		g_stop_keepers = false;
		std::thread l_thread_b(&cam::Environment::start, &l_env_b);
		std::thread l_thread_a(&cam::Environment::start, &l_env_a);
		const bool l_first = cam::test::wait_until([] { return g_recorder.contains("receiver:\"ping1\""); }, 15s);
		CHECK(l_first);

		l_relay.reset();
		const bool l_lost = cam::test::wait_until([] { return g_recorder.contains("A:transport:disconnected"); }, 30s);
		CHECK(l_lost);
		const bool l_back = cam::test::wait_until([] { return g_recorder.contains("A:transport:reconnected"); }, 60s);
		CHECK(l_back);
		const std::size_t l_before = l_pings();
		const bool l_again = cam::test::wait_until([&l_pings, l_before] { return l_pings() > l_before; }, 30s);
		CHECK(l_again);
		g_stop_keepers = true;
		l_thread_a.join();
		l_thread_b.join();
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}
#endif

#if CAM_TRANSPORT_MQTT
	TEST_CASE("the broker keeps an envelope beyond the maximum of a receiver, and delivers one of exactly that size") {
		// The receiver takes 64 KiB, its sender 1 MiB; the longest namespace and ids: the longest topic of a message
		constexpr std::size_t LIMIT = 64 * 1024;
		const std::string l_namespace = ("cam-test-packet-" + process_suffix() + std::string(32, 'x')).substr(0, 32);
		cam::transport::TransportConfig l_small;
		l_small.m_max_envelope_bytes = LIMIT;
		const auto l_receiving = cam::transport::open_unshared(g_url + "/" + l_namespace, l_small);
		const auto l_sending = cam::transport::open_unshared(g_url + "/" + l_namespace);
		REQUIRE(l_receiving);
		REQUIRE(l_sending);
		const std::string l_large_id(128, 'l');
		const std::string l_exact_id(128, 'e');
		cam::transport::Endpoint l_large(l_large_id, cam::transport::EndpointConfig{});
		cam::transport::Endpoint l_exact(l_exact_id, cam::transport::EndpointConfig{});
		cam::transport::Endpoint l_sender(std::string(128, 's'), cam::transport::EndpointConfig{});
		REQUIRE(l_large.attach(l_receiving.value()));
		REQUIRE(l_exact.attach(l_receiving.value()));
		REQUIRE(l_sender.attach(l_sending.value()));

		// A message to an endpoint, its content as long as it takes to bring the envelope to its size
		const auto l_message = [&l_sender, &l_sending](const std::string& p_target, const std::size_t p_size) {
			cam::transport::Envelope l_envelope = l_sender.make_envelope(cam::transport::EnvelopeKind::Message);
			l_envelope.m_stream_kind = cam::transport::StreamKind::In;
			l_envelope.m_stream_target = p_target;
			l_envelope.m_sequence = 1;
			l_envelope.m_sender_agent = std::string(128, 'a');
			l_envelope.m_target_kind = cam::transport::TargetKind::Id;
			l_envelope.m_target_id = std::string(128, 'r');
			l_envelope.m_content_encoding = cam::ContentEncoding::Raw;
			for (int i = 0; i < 4; i++) {
				// The length of the content is written before it: it may grow with it
				const std::size_t l_size = l_sending.value()->codec()->encode(l_envelope).value().size();
				if (l_size == p_size) {
					break;
				}
				l_envelope.m_content.resize(l_envelope.m_content.size() + p_size - l_size, 'c');
			}
			return l_envelope;
		};
		const auto l_too_large = l_message(l_large_id, 2 * LIMIT);
		const auto l_at_limit = l_message(l_exact_id, LIMIT);
		CHECK(l_sending.value()->codec()->encode(l_at_limit).value().size() == LIMIT);
		const cam::transport::Address l_to_large{cam::transport::AddressKind::EnvIn, l_namespace, l_large_id};
		const cam::transport::Address l_to_exact{cam::transport::AddressKind::EnvIn, l_namespace, l_exact_id};
		REQUIRE(l_sending.value()->publish(l_sender, l_to_large, l_too_large));
		REQUIRE(l_sending.value()->publish(l_sender, l_to_exact, l_at_limit));

		// The messages an endpoint got (each one gets the presence of the node of the sender too)
		using Envelopes = std::vector<cam::transport::Envelope>;
		const auto l_messages = [](cam::transport::Endpoint& p_endpoint, Envelopes& p_messages) {
			for (auto& l_envelope: p_endpoint.drain()) {
				if (l_envelope.m_kind == cam::transport::EnvelopeKind::Message) {
					p_messages.push_back(std::move(l_envelope));
				}
			}
			return p_messages.size();
		};
		Envelopes l_at_exact;
		const bool l_exact_arrived = cam::test::wait_until([&] { return l_messages(l_exact, l_at_exact) != 0; }, 10s);
		CHECK(l_exact_arrived);
		REQUIRE(l_at_exact.size() == 1);
		CHECK(l_at_exact[0].m_content.size() == l_at_limit.m_content.size());
		// Published first on the same connection, the larger one reached the broker first: it never came here
		const auto* l_mqtt = dynamic_cast<const cam::transport::MqttTransport*>(l_receiving.value().get());
		REQUIRE(l_mqtt);
		CHECK(l_mqtt->oversized() == 0);
		Envelopes l_at_large;
		CHECK(l_messages(l_large, l_at_large) == 0);
		REQUIRE(l_large.detach());
		REQUIRE(l_exact.detach());
		REQUIRE(l_sender.detach());
		CHECK(l_receiving.value()->close(2s));
		CHECK(l_sending.value()->close(2s));
	}
#endif

	TEST_CASE("the envelope codec is chosen by the network, per namespace") {
		for (const auto& [l_name, l_codec]:
			 {std::pair{"compact", cam::Codec::Compact}, std::pair{"json", cam::Codec::Json}}) {
			CAPTURE(l_name);
			g_recorder.clear();
			TestEnvironment l_env_a("A");
			TestEnvironment l_env_b("B");
			REQUIRE(connect(l_env_a, mqtt(std::string("cam-test-codec-") + l_name, l_codec)));
			REQUIRE(connect(l_env_b, mqtt(std::string("cam-test-codec-") + l_name, l_codec)));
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
		}
	}

	TEST_CASE("an environment discovers the other environments connected to the broker") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, mqtt("cam-test-discovery")));
		REQUIRE(connect(l_env_b, mqtt("cam-test-discovery")));
		l_env_a.add<Watcher>("watcher-a");
		l_env_b.add<Watcher>("watcher-b");

		const bool l_seen = run_until(
			{&l_env_a, &l_env_b},
			[] { return g_recorder.contains("watcher-a:seen:B") && g_recorder.contains("watcher-b:seen:A"); }, 15s);
		CHECK(l_seen);
		CHECK(cam::transport::is_canonical_uuid(l_env_a.get_id()));
		CHECK(l_env_a.get_id() != l_env_b.get_id());
		CHECK(g_recorder.contains("A:transport:connected"));
		REQUIRE(l_env_b.disconnect());
		// A learns the departure at its next boundary.
		l_env_a.add<Keeper>("keeper-a");
		const bool l_left = run_until({&l_env_a}, [] { return g_recorder.contains("A:left:B"); }, 10s);
		CHECK(l_left);
		REQUIRE(l_env_a.disconnect());
	}

	TEST_CASE("an agent migrates to another environment and back with its state") {
		g_recorder.clear();
		TestEnvironment l_home("home");
		TestEnvironment l_away("away");
		l_home.register_agent_type<Traveler>("Traveler");
		l_away.register_agent_type<Traveler>("Traveler");
		REQUIRE(connect(l_home, mqtt("cam-test-migration")));
		REQUIRE(connect(l_away, mqtt("cam-test-migration")));

		l_home.add<Traveler>("traveler", l_home.get_id(), l_away.get_id());
		l_home.add<Keeper>("keeper-home");
		l_away.add<Keeper>("keeper-away");

		const bool l_done = run_until({&l_away, &l_home}, [] { return recorded_prefix("traveler:done@"); }, 30s);
		CHECK(l_done);
		CHECK(g_recorder.count_of("traveler:setup@" + l_home.get_id()) == 2);  // departure and return
		CHECK(g_recorder.count_of("traveler:setup@" + l_away.get_id()) == 1);
		CHECK(g_recorder.count_of("traveler:done@" + l_home.get_id() + " counter=3") == 1);  // state carried over
		CHECK(l_home.statistics().m_migrations_completed == 2);
		CHECK(l_away.statistics().m_migrations_completed == 2);
		CHECK_FALSE(recorded_prefix("home:failure"));
		REQUIRE(l_home.disconnect());
		REQUIRE(l_away.disconnect());
	}

	TEST_CASE("two namespaces on the same broker never mix") {
		g_recorder.clear();
		TestEnvironment l_one_a("one-a");
		TestEnvironment l_one_b("one-b");
		TestEnvironment l_two("two");
		REQUIRE(connect(l_one_a, mqtt("cam-test-ns-one")));
		REQUIRE(connect(l_one_b, mqtt("cam-test-ns-one")));
		REQUIRE(connect(l_two, mqtt("cam-test-ns-two")));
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
		for (const auto& l_info: l_two.environments()) {
			MESSAGE("two knows: id=" << l_info.m_id << " name=" << l_info.m_name << " node=" << l_info.m_node
									 << " online=" << l_info.m_online);
		}
		CHECK(l_two.environments().empty());
		REQUIRE(l_one_a.disconnect());
		REQUIRE(l_one_b.disconnect());
		REQUIRE(l_two.disconnect());
	}

	TEST_CASE("a lost connection is reported and recovered with its subscriptions") {
		if (g_broker_control.empty()) {
			MESSAGE("skipped: CAM_MQTT_BROKER_CONTROL not set (script accepting stop and start)");
			return;
		}
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect(l_env_a, mqtt("cam-test-reconnect")));
		REQUIRE(connect(l_env_b, mqtt("cam-test-reconnect")));
		const cam::AgentId l_receiver = l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<Pinger>("pinger", l_receiver);
		l_env_a.add<Keeper>("keeper-a");

		g_stop_keepers = false;
		std::thread l_thread_b(&cam::Environment::start, &l_env_b);
		std::thread l_thread_a(&cam::Environment::start, &l_env_a);
		const bool l_first = cam::test::wait_until([] { return g_recorder.contains("receiver:\"ping1\""); }, 15s);
		CHECK(l_first);

		CHECK(std::system((g_broker_control + " stop").c_str()) == 0);
		const bool l_lost = cam::test::wait_until([] { return g_recorder.contains("A:transport:disconnected"); }, 30s);
		CHECK(l_lost);
		CHECK(std::system((g_broker_control + " start").c_str()) == 0);
		const bool l_back = cam::test::wait_until(
			[] {
				return g_recorder.contains("A:transport:reconnected") && g_recorder.contains("B:transport:reconnected");
			},
			60s);
		CHECK(l_back);
		const std::size_t l_before = g_recorder.count();
		const bool l_again = cam::test::wait_until(
			[l_before] {
				for (const auto& l_entry: g_recorder.entries()) {
					if (l_entry.rfind("receiver:\"ping", 0) == 0 && l_entry != "receiver:\"ping1\"") {
						return true;
					}
				}
				return g_recorder.count() > l_before + 1000;
			},
			30s);
		CHECK(l_again);
		if (!l_again) {
			for (const auto& l_entry: g_recorder.entries()) {
				MESSAGE(l_entry);
			}
			MESSAGE("A sent=" << l_env_a.statistics().m_sent << " lost=" << l_env_a.statistics().m_lost
							  << " B received=" << l_env_b.statistics().m_received << " delivered="
							  << l_env_b.statistics().m_delivered << " rejected=" << l_env_b.statistics().m_rejected
							  << " unknown=" << l_env_b.statistics().m_unknown_destination);
		}
		g_stop_keepers = true;
		l_thread_a.join();
		l_thread_b.join();
		REQUIRE(l_env_a.disconnect());
		REQUIRE(l_env_b.disconnect());
	}

	// Connected without a factory: the loopback of the process beside the broker.

	TEST_CASE("a broadcast between two environments of this process on the broker arrives once") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, mqtt("cam-test-once")));
		REQUIRE(connect_beside(l_env_b, mqtt("cam-test-once")));
		l_env_b.add<Receiver>("receiver");
		l_env_b.add<Keeper>("keeper-b");
		l_env_a.add<Waver>("waver");
		l_env_a.add<Keeper>("keeper-a");
		// Once the wave arrived, one more second for a copy through the broker, which must be dropped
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

	// One MQTT client per broker and namespace in the process (transport::open).

	TEST_CASE("the facade shares one MQTT client per broker, namespace and version") {
		const std::string l_url = g_url + "/cam-test-share-" + process_suffix();
		const auto l_first = cam::transport::open(l_url);
		REQUIRE(l_first);
		const auto l_second = cam::transport::open(l_url + "?mqtt=5");  // the default version, written out
		REQUIRE(l_second);
		CHECK(l_second.value() == l_first.value());
		// Another namespace or another version is another client
		const auto l_namespace = cam::transport::open(g_url + "/cam-test-share-other-" + process_suffix());
		REQUIRE(l_namespace);
		CHECK(l_namespace.value() != l_first.value());
		const auto l_version = cam::transport::open(l_url + "?mqtt=3.1.1");
		REQUIRE(l_version);
		CHECK(l_version.value() != l_first.value());
		// The same key with other credentials or another codec is refused, before any connection
		for (const char* l_query: {"?user=someone-else", "?codec=json", "?verify=0"}) {
			CAPTURE(l_query);
			const auto l_other = cam::transport::open(l_url + l_query);
			REQUIRE_FALSE(l_other);
			CHECK(l_other.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		}
		// open_unshared never shares
		const auto l_own = cam::transport::open_unshared(l_url);
		REQUIRE(l_own);
		CHECK(l_own.value() != l_first.value());
		CHECK(l_own.value()->node_id() != l_first.value()->node_id());
		for (const auto* l_transport: {&l_own, &l_version, &l_namespace, &l_first}) {
			CHECK(l_transport->value()->close(2s));
		}
	}

	TEST_CASE("a message by id between two environments sharing an MQTT client arrives once") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, mqtt("cam-test-once-id")));
		REQUIRE(connect_beside(l_env_b, mqtt("cam-test-once-id")));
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

	TEST_CASE("an environment that arrives while another broadcasts on the broker receives each broadcast once") {
		g_recorder.clear();
		g_stop_keepers = false;
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, mqtt("cam-test-arrival")));
		REQUIRE(l_env_b.set_network(mqtt("cam-test-arrival")));  // connects at its first start, mid-stream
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

	// Two processes: this program and itself as a peer (Peer.hpp), whose two environments share one MQTT client.

	TEST_CASE(
		"another process on the broker: its two environments are one node, answer by id and receive a broadcast once each") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		const cam::NetworkConfig l_network = mqtt("cam-test-peer");
		REQUIRE(connect_beside(l_parent, l_network));
		cam::test::PeerProcess l_peer(peer_command(l_network.m_namespace));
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
		// One node: both environments of the peer are reached through its one client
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

	TEST_CASE(
		"a request from outside reaches an agent of another process through the broker, and its reply comes back") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		const cam::NetworkConfig l_network = mqtt("cam-test-peer-ask");
		REQUIRE(connect_beside(l_parent, l_network));
		cam::test::PeerProcess l_peer(peer_command(l_network.m_namespace));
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

	TEST_CASE("a client reads an environment of another process through the broker and the administration channel") {
		const cam::NetworkConfig l_network = mqtt("cam-test-peer-admin");
		cam::test::PeerProcess l_peer(peer_command(l_network.m_namespace));
		REQUIRE(l_peer.started());
		const auto l_ready = l_peer.wait_for_prefix("ready ", 20s);
		REQUIRE(l_ready);
		const std::string l_peer_a = l_ready->substr(0, l_ready->find(' '));
		{
			const cam::Client l_client(l_network, {.m_name = "parent"});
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

	TEST_CASE("an agent migrates to another process through the broker and back with its state") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		l_parent.register_agent_type<Traveler>("Traveler");
		const cam::NetworkConfig l_network = mqtt("cam-test-peer-move");
		REQUIRE(connect_beside(l_parent, l_network));
		cam::test::PeerProcess l_peer(peer_command(l_network.m_namespace));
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
	TEST_CASE("the death of another process takes its environments offline through its testament") {
		g_recorder.clear();
		TestEnvironment l_parent("parent");
		const cam::NetworkConfig l_network = mqtt("cam-test-peer-kill");
		REQUIRE(connect_beside(l_parent, l_network));
		cam::test::PeerProcess l_peer(peer_command(l_network.m_namespace));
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
		REQUIRE(l_parent.disconnect());
		std::error_code l_ignored;
		std::filesystem::remove_all(cam::test::peer::isolated_folder(std::stol(*l_pid)),
									l_ignored);  // killed: it could not
	}
#endif

	TEST_CASE("two environments of this process on the broker in different namespaces stay isolated") {
		g_recorder.clear();
		TestEnvironment l_env_a("A");
		TestEnvironment l_env_b("B");
		REQUIRE(connect_beside(l_env_a, mqtt("cam-test-ns-a")));
		REQUIRE(connect_beside(l_env_b, mqtt("cam-test-ns-b")));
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

	// An environment of this process on the loopback of the namespace, and one on the broker with the loopback beside
	TEST_CASE("the loopback beside a network takes its codec, and an environment that cannot join it says so") {
		g_recorder.clear();
		const auto l_network = mqtt("cam-test-beside-codec", cam::Codec::Json);
		const std::string l_refusal = "N:failure:invalid configuration";
		TestEnvironment l_local("L");
		REQUIRE(l_local.set_network({.m_protocol = cam::Protocol::Loopback,
									 .m_namespace = l_network.m_namespace,
									 .m_codec = cam::Codec::Json}));
		REQUIRE(l_local.connect());
		TestEnvironment l_env("N");

		SUBCASE("the codec of the network: the loopback is joined") {
			REQUIRE(connect_beside(l_env, l_network));
			const cam::AgentId l_receiver = l_env.add<Receiver>("receiver");
			l_env.add<Keeper>("keeper-n");
			l_local.add<RemoteSender>("sender", l_receiver);
			l_local.add<Keeper>("keeper-l");
			const bool l_delivered =
				run_until({&l_env, &l_local}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
			CHECK(l_delivered);
			CHECK_FALSE(g_recorder.contains(l_refusal));
		}
		SUBCASE("another codec: the network alone, and the refusal reported") {
			auto l_other = l_network;
			l_other.m_codec = cam::Codec::Compact;
			REQUIRE(connect_beside(l_env, l_other));
			l_env.add<Keeper>("keeper-n");
			const bool l_reported = run_until({&l_env}, [&l_refusal] { return g_recorder.contains(l_refusal); }, 5s);
			CHECK(l_reported);
		}
		REQUIRE(l_env.disconnect());
		REQUIRE(l_local.disconnect());
	}

	TEST_CASE("the statistics of an environment on a network count the loopback beside it") {
		// Nothing else on the broker in this namespace: what N receives comes through the loopback
		g_recorder.clear();
		const auto l_network = mqtt("cam-test-beside-stats");
		TestEnvironment l_local("L");
		REQUIRE(l_local.set_network({.m_protocol = cam::Protocol::Loopback, .m_namespace = l_network.m_namespace}));
		REQUIRE(l_local.connect());
		TestEnvironment l_env("N");
		REQUIRE(connect_beside(l_env, l_network));
		const cam::AgentId l_receiver = l_env.add<Receiver>("receiver");
		l_env.add<Keeper>("keeper-n");
		l_local.add<RemoteSender>("sender", l_receiver);
		l_local.add<Keeper>("keeper-l");
		const bool l_delivered =
			run_until({&l_env, &l_local}, [] { return g_recorder.contains("receiver:\"hello from afar\""); }, 15s);
		CHECK(l_delivered);
		CHECK(l_env.statistics().m_delivered >= 1);
		REQUIRE(l_env.disconnect());
		REQUIRE(l_local.disconnect());
	}
}

int main(int argc, char** argv) {
	cam::transports::enable_all();  // the network transports of this build
	const auto l_host = cam::test::environment_variable("CAM_MQTT_HOST");
	const auto l_port = cam::test::environment_variable("CAM_MQTT_PORT");
	if (!l_host || !l_port) {
		std::cout << "SKIP: CAM_MQTT_HOST and CAM_MQTT_PORT are not set; the MQTT tests need a broker\n";
		return 77;
	}
	const auto l_schemes = cam::transport::schemes();
	if (std::find(l_schemes.begin(), l_schemes.end(), "mqtt") == l_schemes.end()) {
		std::cout << "SKIP: this build has no MQTT transport (CAM_TRANSPORT_MQTT)\n";
		return 77;
	}
	if (!cam::test::tcp_port_open(*l_host, std::atoi(l_port->c_str()), 2s)) {
		std::cout << "SKIP: no broker answers on " << *l_host << ":" << *l_port << "\n";
		return 77;
	}
	g_url = "mqtt://" + *l_host + ":" + *l_port;
	g_host = *l_host;
	g_port = static_cast<std::uint16_t>(std::atoi(l_port->c_str()));
	if (const auto l_control = cam::test::environment_variable("CAM_MQTT_BROKER_CONTROL"); l_control) {
		g_broker_control = *l_control;
	}
	const auto l_tls_port = cam::test::environment_variable("CAM_MQTT_TLS_PORT");
	const auto l_ca_file = cam::test::environment_variable("CAM_MQTT_CA_FILE");
	const auto l_other_ca_file = cam::test::environment_variable("CAM_MQTT_OTHER_CA_FILE");
	if (l_tls_port && l_ca_file && l_other_ca_file) {
		g_tls_port = static_cast<std::uint16_t>(std::atoi(l_tls_port->c_str()));
		g_ca_file = *l_ca_file;
		g_other_ca_file = *l_other_ca_file;
	}
	g_self = std::filesystem::absolute(argv[0]).string();
	if (argc == 5 && std::string(argv[1]) == "--peer") {
		return run_peer(argv[2], argv[3], argv[4]);
	}
	doctest::Context l_context(argc, argv);
	return l_context.run();
}
