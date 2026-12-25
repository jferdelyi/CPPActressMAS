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
//
// The MQTT transport and the MQTT adapter with a broker that answers no more, or cuts the connection: each call returns
// within its delay, and the transport connects again. The broker is played by the test on 127.0.0.1, so that no other
// one is needed (POSIX sockets, not built on Windows).

#include <doctest/doctest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#if CAM_ADAPTER_MQTT
#include <CPPActressMAS/Environment.h>
#include <adapter/mqtt/MqttAdapter.h>
#endif
#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/util/Identifier.h>
#include <transport/mqtt/MqttTransport.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Clock = std::chrono::steady_clock;

	// A call bounded by its delay returns long before the keep-alive, 30 s, and before this on a loaded machine
	constexpr auto s_bound = 5s;

	// The system gives up on an address that never answers after 7 s at the earliest (macOS, 127.0.0.1)
	constexpr auto s_connection_bound = 3s;

	enum class Mood {
		Refuses,  // refuses the connection: not authorized
		Answers,  // acknowledges what the transport sends
		Silent,  // accepts the connections, then neither reads nor closes them, as a frozen program
		Cuts,  // closes the connection, and each new one at once
		Full,  // closes the connection and accepts none: with a full queue, the next ones never get an answer
	};

	/**
	 * The broker of the test: one connection at a time, no message delivered, in the mood the test gives it.
	 **/
	class SmallBroker {
	public:
		explicit SmallBroker(const Mood p_mood) : m_mood(p_mood) {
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
			m_thread = std::thread(&SmallBroker::run, this);
		}
		SmallBroker(const SmallBroker&) = delete;
		SmallBroker& operator=(const SmallBroker&) = delete;
		~SmallBroker() {
			m_stop.store(true);
			if (m_thread.joinable()) {
				m_thread.join();
			}
			if (m_listener >= 0) {
				::close(m_listener);
			}
		}

		void set_mood(const Mood p_mood) { m_mood.store(p_mood); }

		[[nodiscard]] std::uint16_t port() const { return m_port; }

		[[nodiscard]] std::string endpoint() const { return "tcp://127.0.0.1:" + std::to_string(m_port); }

		// When each connection came
		[[nodiscard]] std::vector<Clock::time_point> connections() const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			return m_connections;
		}

	private:
		void run() {
			int l_client = -1;
			std::string l_received;
			while (!m_stop.load()) {
				std::array<pollfd, 2> l_polled{{{m_listener, POLLIN, 0}, {l_client, POLLIN, 0}}};
				(void) ::poll(l_polled.data(), l_client >= 0 && m_mood.load() != Mood::Silent ? 2 : 1, 10);
				if (l_client >= 0 && (m_mood.load() == Mood::Cuts || m_mood.load() == Mood::Full ||
									  !read(l_client, l_polled[1].revents, l_received))) {
					::close(l_client);
					l_client = -1;
				}
				if (l_client < 0 && m_mood.load() != Mood::Full && (l_polled[0].revents & POLLIN) != 0) {
					l_client = ::accept(m_listener, nullptr, nullptr);
					l_received.clear();
					const std::lock_guard<std::mutex> l_lock(m_mutex);
					m_connections.push_back(Clock::now());
				}
			}
			if (l_client >= 0) {
				::close(l_client);
			}
		}

		// Reads what came and answers each whole packet; false once the client closed or left (DISCONNECT)
		bool read(const int p_client, const short p_events, std::string& p_received) {
			if (p_events == 0 || m_mood.load() == Mood::Silent) {
				return true;
			}
			std::array<char, 4096> l_buffer{};
			const auto l_size = ::recv(p_client, l_buffer.data(), l_buffer.size(), 0);
			if (l_size <= 0) {
				return false;
			}
			p_received.append(l_buffer.data(), static_cast<std::size_t>(l_size));
			while (p_received.size() >= 2) {
				// The type, then the length of the rest, seven bits a byte
				std::size_t l_length = 0;
				std::size_t l_start = 1;
				for (int l_shift = 0; l_start < p_received.size(); l_shift += 7) {
					const auto l_byte = static_cast<unsigned char>(p_received[l_start++]);
					l_length |= static_cast<std::size_t>(l_byte & 0x7F) << l_shift;
					if (l_byte < 0x80) {
						break;
					}
				}
				if (p_received.size() < l_start + l_length) {
					break;
				}
				const int l_type = static_cast<unsigned char>(p_received[0]) >> 4;
				if (l_type == 14) {
					return false;
				}
				answer(p_client, l_type, p_received.substr(l_start, l_length));
				p_received.erase(0, l_start + l_length);
			}
			return true;
		}

		// The acknowledgement of a CONNECT (1), of a PUBLISH of QoS 1 (3) or of a SUBSCRIBE to one topic (8), in MQTT 5
		void answer(const int p_client, const int p_type, const std::string& p_body) const {
			std::string l_answer;
			if (p_type == 1) {
				l_answer = m_mood.load() == Mood::Refuses ? std::string("\x20\x03\x00\x87\x00", 5)
														  : std::string("\x20\x03\x00\x00\x00", 5);
			} else if (p_type == 3) {
				const std::size_t l_topic = static_cast<std::size_t>(static_cast<unsigned char>(p_body[0])) * 256 +
											static_cast<unsigned char>(p_body[1]);
				l_answer = std::string("\x40\x02", 2) + p_body.substr(2 + l_topic, 2);
			} else if (p_type == 8) {
				l_answer = std::string("\x90\x04", 2) + p_body.substr(0, 2) + std::string("\x00\x01", 2);
			}
			if (!l_answer.empty()) {
				(void) ::send(p_client, l_answer.data(), l_answer.size(), 0);
			}
		}

		std::atomic<Mood> m_mood;
		std::atomic<bool> m_stop{false};
		int m_listener = -1;
		std::uint16_t m_port = 0;
		mutable std::mutex m_mutex;
		std::vector<Clock::time_point> m_connections;
		std::thread m_thread;
	};

	cam::transport::TransportConfig config(const SmallBroker& p_broker, const std::chrono::milliseconds p_timeout) {
		return {.m_namespace = "cam-test-small", .m_endpoint = p_broker.endpoint(), .m_connect_timeout = p_timeout};
	}

	/**
	 * Connections that wait in the queue of a broker, as many as it takes: the address then answers no more.
	 **/
	class Crowd {
	public:
		explicit Crowd(const SmallBroker& p_broker) {
			sockaddr_in l_address{};
			l_address.sin_family = AF_INET;
			l_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			l_address.sin_port = htons(p_broker.port());
			while (!m_full && m_sockets.size() < 64) {
				const int l_socket = ::socket(AF_INET, SOCK_STREAM, 0);
				if (l_socket < 0) {
					return;
				}
				(void) ::fcntl(l_socket, F_SETFL, O_NONBLOCK);
				(void) ::connect(l_socket, reinterpret_cast<const sockaddr*>(&l_address), sizeof(l_address));
				pollfd l_polled{l_socket, POLLOUT, 0};
				m_full = ::poll(&l_polled, 1, 300) == 0;
				if (m_full) {
					::close(l_socket);
				} else {
					m_sockets.push_back(l_socket);
				}
			}
		}
		Crowd(const Crowd&) = delete;
		Crowd& operator=(const Crowd&) = delete;
		~Crowd() { leave(); }

		void leave() {
			for (const int l_socket: m_sockets) {
				::close(l_socket);
			}
			m_sockets.clear();
		}

		[[nodiscard]] bool full() const { return m_full; }

		[[nodiscard]] std::size_t size() const { return m_sockets.size(); }

	private:
		std::vector<int> m_sockets;
		bool m_full = false;
	};

}  // namespace

TEST_SUITE("mqtt_silent") {

	TEST_CASE("the opening of the transport gives up at its delay when the broker never answers") {
		const SmallBroker l_broker(Mood::Silent);
		cam::transport::MqttTransport l_transport(config(l_broker, 200ms));
		const auto l_start = Clock::now();
		const auto l_opened = l_transport.open();
		CHECK(Clock::now() - l_start < s_bound);
		REQUIRE_FALSE(l_opened);
		CHECK(l_opened.error().m_code == cam::transport::ErrorCode::Timeout);
	}

	TEST_CASE("the opening of the transport gives up at its delay when the address never answers") {
		SmallBroker l_broker(Mood::Full);
		Crowd l_crowd(l_broker);
		REQUIRE(l_crowd.full());
		const std::size_t l_waiting = l_crowd.size();
		{
			cam::transport::MqttTransport l_transport(config(l_broker, 200ms));
			const auto l_start = Clock::now();
			const auto l_opened = l_transport.open();
			CHECK(Clock::now() - l_start < s_connection_bound);
			REQUIRE_FALSE(l_opened);
			CHECK(l_opened.error().m_code == cam::transport::ErrorCode::Timeout);
		}
		// The connection succeeds once the transport is gone: its thread, left alone, ends without it (sanitizers)
		l_crowd.leave();
		l_broker.set_mood(Mood::Answers);
		CHECK(cam::test::wait_until([&] { return l_broker.connections().size() > l_waiting; }, 40s));
		std::this_thread::sleep_for(200ms);
	}

	// Under ThreadSanitizer, these openings also check that no thread disconnects while the network one closes the socket
	TEST_CASE("a broker that refuses or cuts the connection fails the opening at once, without another attempt") {
		for (const Mood l_mood: {Mood::Refuses, Mood::Cuts}) {
			CAPTURE(static_cast<int>(l_mood));
			const SmallBroker l_broker(l_mood);
			cam::transport::MqttTransport l_transport(config(l_broker, 20s));
			const auto l_start = Clock::now();
			const auto l_opened = l_transport.open();
			CHECK(Clock::now() - l_start < s_bound);
			REQUIRE_FALSE(l_opened);
			CHECK(l_opened.error().m_code == cam::transport::ErrorCode::TransportFailure);
			// Each says why
			CHECK(l_opened.error().m_message.starts_with("connection refused by the broker: ") ==
				  (l_mood == Mood::Refuses));
			CHECK((l_opened.error().m_message.find(" lost before the broker answered") != std::string::npos) ==
				  (l_mood == Mood::Cuts));
			CHECK(l_broker.connections().size() == 1);
		}
	}

#if CAM_ADAPTER_MQTT
	TEST_CASE("a certificate given to the adapter without TLS is refused before it connects") {
		const SmallBroker l_broker(Mood::Answers);
		for (const auto l_file: {&cam::MqttAdapterConfig::m_ca_file, &cam::MqttAdapterConfig::m_certificate_file,
								 &cam::MqttAdapterConfig::m_key_file}) {
			cam::Environment l_environment;
			cam::MqttAdapterConfig l_config;
			l_config.m_port = l_broker.port();
			l_config.*l_file = "some.pem";
			const auto l_attached = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
			REQUIRE_FALSE(l_attached);
			CHECK(l_attached.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		}
		CHECK(l_broker.connections().empty());
	}

	TEST_CASE("over TLS, the adapter refuses a certificate without its authority and a file that is not there") {
		cam::MqttAdapterConfig l_config;
		l_config.m_port = 1;  // refused before any connection: nothing listens there
		l_config.m_tls = true;
		l_config.m_certificate_file = "client.crt";
		l_config.m_key_file = "client.key";
		cam::Environment l_environment;
		const auto l_alone = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
		REQUIRE_FALSE(l_alone);
		CHECK(l_alone.error().m_code == cam::transport::ErrorCode::InvalidConfiguration);
		l_config.m_ca_file = "no-such-authority.crt";
		const auto l_absent = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
		REQUIRE_FALSE(l_absent);
		CHECK(l_absent.error().m_message.starts_with("TLS configuration failed: "));
	}

	TEST_CASE("the default port of the adapter is the one of MQTT, or of MQTT over TLS") {
		// An address of the documentation, which nobody has: the error names the port
		for (const bool l_tls: {false, true}) {
			cam::Environment l_environment;
			cam::MqttAdapterConfig l_config;
			l_config.m_host = "192.0.2.1";
			l_config.m_tls = l_tls;
			l_config.m_connect_timeout = 50ms;
			const auto l_attached = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
			REQUIRE_FALSE(l_attached);
			INFO(l_attached.error().m_message);
			CHECK(l_attached.error().m_message.find(l_tls ? "192.0.2.1:8883" : "192.0.2.1:1883") != std::string::npos);
		}
	}

	TEST_CASE("a broker that cuts the connection before it answers fails the opening of the adapter at once") {
		const SmallBroker l_broker(Mood::Cuts);
		cam::Environment l_environment;
		cam::MqttAdapterConfig l_config;
		l_config.m_port = l_broker.port();
		l_config.m_connect_timeout = 20s;
		const auto l_start = Clock::now();
		const auto l_attached = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
		CHECK(Clock::now() - l_start < s_bound);
		REQUIRE_FALSE(l_attached);
		CHECK(l_attached.error().m_code == cam::transport::ErrorCode::TransportFailure);
		CHECK(l_broker.connections().size() == 1);
	}

	TEST_CASE("a broker that refuses the connection fails the opening of the adapter at once") {
		const SmallBroker l_broker(Mood::Refuses);
		cam::Environment l_environment;
		cam::MqttAdapterConfig l_config;
		l_config.m_host = "127.0.0.1";
		l_config.m_port = l_broker.port();
		l_config.m_connect_timeout = 20s;
		const auto l_start = Clock::now();
		const auto l_attached = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
		CHECK(Clock::now() - l_start < s_bound);
		REQUIRE_FALSE(l_attached);
		CHECK(l_attached.error().m_code == cam::transport::ErrorCode::TransportFailure);
		CHECK(l_broker.connections().size() == 1);
	}

	TEST_CASE("the opening of the adapter gives up at its delay when the broker never answers") {
		const SmallBroker l_broker(Mood::Silent);
		cam::Environment l_environment;
		cam::MqttAdapterConfig l_config;
		l_config.m_host = "127.0.0.1";
		l_config.m_port = l_broker.port();
		l_config.m_connect_timeout = 200ms;
		const auto l_start = Clock::now();
		const auto l_attached = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
		CHECK(Clock::now() - l_start < s_bound);
		REQUIRE_FALSE(l_attached);
		CHECK(l_attached.error().m_code == cam::transport::ErrorCode::Timeout);
	}

	TEST_CASE("the opening of the adapter gives up at its delay when the address never answers") {
		const SmallBroker l_broker(Mood::Full);
		const Crowd l_crowd(l_broker);
		REQUIRE(l_crowd.full());
		cam::Environment l_environment;
		cam::MqttAdapterConfig l_config;
		l_config.m_host = "127.0.0.1";
		l_config.m_port = l_broker.port();
		l_config.m_connect_timeout = 200ms;
		const auto l_start = Clock::now();
		const auto l_attached = l_environment.attach(std::make_shared<cam::MqttAdapter>("bus", l_config));
		CHECK(Clock::now() - l_start < s_connection_bound);
		REQUIRE_FALSE(l_attached);
		CHECK(l_attached.error().m_code == cam::transport::ErrorCode::Timeout);
	}
#endif

	TEST_CASE(
		"a transport opened again starts afresh: a refusal ends the attempts, a first connection is no recovery") {
		SmallBroker l_broker(Mood::Answers);
		// An endpoint hears of a recovery only after a gap
		cam::transport::Endpoint l_endpoint(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "again"});
		const auto l_transport = std::make_shared<cam::transport::MqttTransport>(
			config(l_broker, 3s), cam::transport::MqttOptions{.m_reconnect_min = 1s, .m_reconnect_max = 1s});
		REQUIRE(l_transport->open());
		REQUIRE(l_endpoint.attach(l_transport));
		REQUIRE(l_transport->close(1s));
		REQUIRE(l_transport->open());
		std::this_thread::sleep_for(100ms);
		for (const auto l_event: l_endpoint.take_events()) {
			CHECK(l_event != cam::transport::TransportEvent::Reconnected);
		}
		REQUIRE(l_transport->close(1s));
		const std::size_t l_before = l_broker.connections().size();
		l_broker.set_mood(Mood::Refuses);
		const auto l_opened = l_transport->open();
		REQUIRE_FALSE(l_opened);
		CHECK(l_opened.error().m_message.starts_with("connection refused by the broker: "));
		CHECK(l_broker.connections().size() == l_before + 1);
	}

	TEST_CASE("the closing of the transport keeps to its delay when the broker answers no more") {
		SmallBroker l_broker(Mood::Answers);
		cam::transport::MqttTransport l_transport(config(l_broker, 5s));
		REQUIRE(l_transport.open());
		l_broker.set_mood(Mood::Silent);
		const auto l_start = Clock::now();
		CHECK(l_transport.close(200ms));
		CHECK(Clock::now() - l_start < s_bound);
	}

	TEST_CASE("the closing of the transport does not wait for the next reconnection") {
		SmallBroker l_broker(Mood::Answers);
		cam::transport::MqttTransport l_transport(config(l_broker, 5s),
												  {.m_reconnect_min = 20s, .m_reconnect_max = 20s});
		REQUIRE(l_transport.open());
		l_broker.set_mood(Mood::Cuts);
		REQUIRE(cam::test::wait_until([&] { return !l_transport.is_connected(); }, 5s));
		const auto l_start = Clock::now();
		CHECK(l_transport.close(200ms));
		CHECK(Clock::now() - l_start < s_bound);
		CHECK(l_broker.connections().size() == 1);
	}

	TEST_CASE("the closing of the transport does not wait for a reconnection that never gets an answer") {
		SmallBroker l_broker(Mood::Answers);
		cam::transport::MqttTransport l_transport(config(l_broker, 5s), {.m_reconnect_min = 1s, .m_reconnect_max = 1s});
		REQUIRE(l_transport.open());
		const Crowd l_crowd(l_broker);
		REQUIRE(l_crowd.full());
		l_broker.set_mood(Mood::Full);
		REQUIRE(cam::test::wait_until([&] { return !l_transport.is_connected(); }, 5s));
		std::this_thread::sleep_for(1500ms);  // the reconnection began
		const auto l_start = Clock::now();
		CHECK(l_transport.close(200ms));
		CHECK(Clock::now() - l_start < s_connection_bound);
	}

	TEST_CASE("the transport connects again, later each time, and at once again after a success") {
		SmallBroker l_broker(Mood::Answers);
		cam::transport::MqttTransport l_transport(config(l_broker, 5s),
												  {.m_reconnect_min = 1s, .m_reconnect_max = 30s});
		REQUIRE(l_transport.open());
		// Cut, then cut again at the first reconnection: the second one waits four times longer, and succeeds
		l_broker.set_mood(Mood::Cuts);
		REQUIRE(cam::test::wait_until([&] { return l_broker.connections().size() == 2; }, 10s));
		std::this_thread::sleep_for(200ms);  // cut as soon as it came
		l_broker.set_mood(Mood::Answers);
		REQUIRE(cam::test::wait_until([&] { return l_transport.is_connected(); }, 15s));
		const auto l_first = l_broker.connections();
		REQUIRE(l_first.size() == 3);
		CHECK(l_first[2] - l_first[1] > 3s);
		// The delay starts again from the shortest: the next one would be 9 s
		l_broker.set_mood(Mood::Cuts);
		REQUIRE(cam::test::wait_until([&] { return !l_transport.is_connected(); }, 5s));
		const auto l_cut = Clock::now();
		l_broker.set_mood(Mood::Answers);
		REQUIRE(cam::test::wait_until([&] { return l_transport.is_connected(); }, 15s));
		CHECK(Clock::now() - l_cut < 6s);
		CHECK(l_transport.close(5s));
	}
}
