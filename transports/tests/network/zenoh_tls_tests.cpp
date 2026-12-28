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


// Zenoh with certificates: who comes in, who does not, and what somebody on the way can read. The certificates are those
// of tests/tools/certificates.sh, in the folder that CAM_TEST_CERTIFICATES names; the program skips (exit code 77) without
// them or without the transport. POSIX only.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <transport/all/Transports.h>

#include "ListeningRelay.hpp"
#include "Recorder.hpp"
#include "environment.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;

	cam::test::Recorder g_recorder;
	std::atomic<bool> g_stop{false};
	std::string g_folder;  // of the certificates

	// What must not be read on the way
	constexpr const char* SECRET = "the-secret-of-the-lighthouse";

	std::string file(const std::string& p_name) {
		return g_folder + "/" + p_name;
	}

	// A meeting point of this machine; the certificate of a name, or none
	cam::NetworkConfig zenoh(const std::uint16_t p_port, const std::string& p_certificate = {}) {
		cam::NetworkConfig l_network{
			.m_protocol = cam::Protocol::Zenoh, .m_port = p_port, .m_namespace = "cam-test-tls"};
		if (!p_certificate.empty()) {
			l_network.m_ca_file = file("ca.crt");
			l_network.m_certificate_file = file(p_certificate + ".crt");
			l_network.m_key_file = file(p_certificate + ".key");
		}
		return l_network;
	}

	// Broadcasts the secret at each turn, and records who it hears
	struct Talker final : cam::Agent {
		using Agent::Agent;
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(name() + " heard " + p_message->sender_name() + ": " + p_message->to_string());
			talk();
		}
		void default_action() override { talk(); }

	private:
		void talk() {
			(void) broadcast(SECRET, {.m_scope = cam::Scope::Network});
			if (g_stop.load()) {
				stop();
			}
		}
	};

	bool heard(const std::string& p_who, const std::string& p_whom) {
		return g_recorder.contains(p_who + " heard " + p_whom + ": " + SECRET);
	}

	// An environment that meets the others through Zenoh alone, with one agent of its name
	struct Program {
		explicit Program(const std::string& p_name) :
				m_environment({.m_delay_after_turn = 20, .m_endpoint = {.m_name = p_name}}) {
			m_environment.set_transport_factory([](const std::string& p_url, cam::transport::TransportConfig p_config) {
				p_config.m_connect_timeout = 1500ms;
				return cam::transport::open_unshared(p_url, std::move(p_config));
			});
			m_environment.add<Talker>(p_name);
		}

		cam::Result<void> join(cam::NetworkConfig p_network) {
			if (auto l_set = m_environment.set_network(std::move(p_network)); !l_set) {
				return l_set;
			}
			return m_environment.connect();
		}

		cam::Environment m_environment;
	};

	// Runs the programs until the condition holds, or for a time
	template<typename Condition>
	bool run_until(const std::vector<Program*>& p_programs, Condition p_condition,
				   const std::chrono::milliseconds p_time) {
		g_stop = false;
		std::vector<std::thread> l_threads;
		for (Program* l_program: p_programs) {
			l_threads.emplace_back([l_program] { l_program->m_environment.start(); });
		}
		const bool l_held = cam::test::wait_until(p_condition, p_time);
		g_stop = true;
		for (auto& l_thread: l_threads) {
			l_thread.join();
		}
		return l_held;
	}

	// The addresses this process listens on that are not of the machine alone: its TCP sockets that have a port and no
	// peer (macOS does not answer SO_ACCEPTCONN)
	int open_to_the_network() {
		int l_count = 0;
		for (int l_socket = 0; l_socket < 1024; l_socket++) {
			int l_type = 0;
			socklen_t l_size = sizeof(l_type);
			if (::getsockopt(l_socket, SOL_SOCKET, SO_TYPE, &l_type, &l_size) != 0 || l_type != SOCK_STREAM) {
				continue;
			}
			sockaddr_storage l_peer{};
			socklen_t l_peer_length = sizeof(l_peer);
			if (::getpeername(l_socket, reinterpret_cast<sockaddr*>(&l_peer), &l_peer_length) == 0 ||
				errno != ENOTCONN) {
				continue;
			}
			sockaddr_storage l_address{};
			socklen_t l_length = sizeof(l_address);
			if (::getsockname(l_socket, reinterpret_cast<sockaddr*>(&l_address), &l_length) != 0) {
				continue;
			}
			if (l_address.ss_family == AF_INET) {
				const auto* const l_ip = reinterpret_cast<const sockaddr_in*>(&l_address);
				l_count += l_ip->sin_addr.s_addr != htonl(INADDR_LOOPBACK) ? 1 : 0;
			} else if (l_address.ss_family == AF_INET6) {
				const auto* const l_ip = reinterpret_cast<const sockaddr_in6*>(&l_address);
				l_count += IN6_IS_ADDR_LOOPBACK(&l_ip->sin6_addr) ? 0 : 1;
			}
		}
		return l_count;
	}

	cam::ErrorCode code_of(const cam::Result<void>& p_result) {
		return p_result ? cam::ErrorCode::None : p_result.error().m_code;
	}

}  // namespace

TEST_SUITE("zenoh with certificates") {

	TEST_CASE("a port open to the network is seen") {
		const int l_open = ::socket(AF_INET, SOCK_STREAM, 0);
		REQUIRE(l_open >= 0);
		sockaddr_in l_address{};
		l_address.sin_family = AF_INET;
		l_address.sin_addr.s_addr = htonl(INADDR_ANY);
		const bool l_listens = ::bind(l_open, reinterpret_cast<const sockaddr*>(&l_address), sizeof(l_address)) == 0 &&
							   ::listen(l_open, 1) == 0;
		const int l_seen = open_to_the_network();
		::close(l_open);
		REQUIRE(l_listens);
		CHECK(l_seen == 1);
		CHECK(open_to_the_network() == 0);
	}

	TEST_CASE("three programs of a machine hear each other, and listen on this machine only") {
		for (const auto& [l_port, l_certificate]: {std::pair<std::uint16_t, std::string>{17540, ""},
												   std::pair<std::uint16_t, std::string>{17541, "member"}}) {
			CAPTURE(l_certificate);
			g_recorder.clear();
			Program l_first("first");
			Program l_second("second");
			Program l_third("third");
			REQUIRE(l_first.join(zenoh(l_port, l_certificate)));
			REQUIRE(l_second.join(zenoh(l_port, l_certificate)));
			REQUIRE(l_third.join(zenoh(l_port, l_certificate)));
			// The second and the third meet at the first, then link to each other
			const auto l_all = [] {
				return heard("first", "second") && heard("second", "first") && heard("second", "third") &&
					   heard("third", "second");
			};
			CHECK(run_until({&l_first, &l_second, &l_third}, l_all, 15s));
			CHECK(open_to_the_network() == 0);
		}
	}

	TEST_CASE("somebody on the way reads what travels in clear, and nothing with certificates") {
		for (const auto& [l_port, l_certificate, l_read]:
			 {std::tuple<std::uint16_t, std::string, bool>{17542, "", true},
			  std::tuple<std::uint16_t, std::string, bool>{17543, "member", false}}) {
			CAPTURE(l_certificate);
			g_recorder.clear();
			Program l_first("first");
			Program l_second("second");
			REQUIRE(l_first.join(zenoh(l_port, l_certificate)));
			const cam::test::ListeningRelay l_relay(l_port);
			REQUIRE(l_relay.port() != 0);
			// The port of the relay is taken: the second program connects there, and goes through it
			REQUIRE(l_second.join(zenoh(l_relay.port(), l_certificate)));
			CHECK(run_until({&l_first, &l_second}, [] { return heard("first", "second"); }, 15s));
			CHECK_FALSE(l_relay.heard().empty());
			CHECK((l_relay.heard().find(SECRET) != std::string::npos) == l_read);
		}
	}

	TEST_CASE("only a certificate of the authority comes in") {
		g_recorder.clear();
		Program l_first("first");
		REQUIRE(l_first.join(zenoh(17544, "member")));

		Program l_clear("clear");
		CHECK(code_of(l_clear.join(zenoh(17544))) == cam::ErrorCode::Timeout);

		Program l_stranger("stranger");  // it knows the authority, which did not sign it
		CHECK(code_of(l_stranger.join(zenoh(17544, "stranger"))) == cam::ErrorCode::Timeout);

		Program l_expired("expired");
		CHECK(code_of(l_expired.join(zenoh(17544, "expired"))) == cam::ErrorCode::Timeout);

		Program l_mistaken("mistaken");  // signed, but it trusts another authority: it refuses the first program
		cam::NetworkConfig l_other = zenoh(17544, "member");
		l_other.m_ca_file = file("other-ca.crt");
		CHECK(code_of(l_mistaken.join(l_other)) == cam::ErrorCode::Timeout);

		// The authority is trusted, not the name: a certificate made for another host of the system comes in
		Program l_elsewhere("elsewhere");
		REQUIRE(l_elsewhere.join(zenoh(17544, "elsewhere")));
		CHECK(run_until({&l_first, &l_elsewhere}, [] { return heard("first", "elsewhere"); }, 15s));
		CHECK_FALSE(heard("first", "clear"));
		CHECK_FALSE(heard("first", "stranger"));
		CHECK_FALSE(heard("first", "expired"));
		CHECK_FALSE(heard("first", "mistaken"));
	}

	TEST_CASE("a program with a certificate never speaks in clear") {
		g_recorder.clear();
		Program l_clear("clear");
		REQUIRE(l_clear.join(zenoh(17545)));
		Program l_member("member");
		CHECK(code_of(l_member.join(zenoh(17545, "member"))) == cam::ErrorCode::Timeout);
	}

	TEST_CASE("a setting that would leave something unchecked is refused") {
		const auto l_refused = [](const cam::NetworkConfig& p_network) {
			Program l_program("refused");
			return code_of(l_program.join(p_network));
		};
		const cam::NetworkConfig l_whole = zenoh(17546, "member");
		for (std::string cam::NetworkConfig::* const l_file:
			 {&cam::NetworkConfig::m_ca_file, &cam::NetworkConfig::m_certificate_file,
			  &cam::NetworkConfig::m_key_file}) {
			cam::NetworkConfig l_network = l_whole;
			l_network.*l_file = "";
			Program l_program("incomplete");
			const auto l_joined = l_program.join(l_network);
			REQUIRE_FALSE(l_joined);
			CHECK(l_joined.error().m_code == cam::ErrorCode::InvalidConfiguration);
			CHECK(l_joined.error().m_message.find("is missing") != std::string::npos);
			l_network.*l_file = file("absent.crt");
			CHECK(l_refused(l_network) == cam::ErrorCode::InvalidConfiguration);
		}
		cam::NetworkConfig l_unchecked = l_whole;
		l_unchecked.m_verify_peer = false;
		CHECK(l_refused(l_unchecked) == cam::ErrorCode::InvalidConfiguration);

		// The endpoints of a URL: none in clear with certificates, none encrypted without
		const std::string l_files =
			"&ca=" + file("ca.crt") + "&cert=" + file("member.crt") + "&key=" + file("member.key");
		for (const std::string& l_url:
			 {"zenoh://?ns=cam-test-tls&listen=tls/127.0.0.1:17546,tcp/127.0.0.1:17547" + l_files,
			  "zenoh://?ns=cam-test-tls&connect=tcp/127.0.0.1:17546" + l_files,
			  std::string("zenoh://?ns=cam-test-tls&listen=tls/127.0.0.1:17546")}) {
			CAPTURE(l_url);
			const auto l_transport = cam::transport::open(l_url);
			REQUIRE_FALSE(l_transport);
			CHECK(l_transport.error().m_code == cam::ErrorCode::InvalidConfiguration);
		}
	}

	TEST_CASE("the environments of a program share a session only with the same certificates") {
		const std::string l_url = "zenoh://?ns=cam-test-tls&listen=tls/127.0.0.1:17548&ca=" + file("ca.crt");
		const auto l_first = cam::transport::open(l_url + "&cert=" + file("member.crt") + "&key=" + file("member.key"));
		REQUIRE(l_first);
		const auto l_same = cam::transport::open("zenoh://127.0.0.1:17548/cam-test-tls?ca=" + file("ca.crt") +
												 "&cert=" + file("member.crt") + "&key=" + file("member.key"));
		REQUIRE(l_same);
		CHECK(l_same.value() == l_first.value());
		const auto l_other =
			cam::transport::open(l_url + "&cert=" + file("elsewhere.crt") + "&key=" + file("elsewhere.key"));
		REQUIRE_FALSE(l_other);
		CHECK(l_other.error().m_code == cam::ErrorCode::InvalidConfiguration);
	}
}

int main(int argc, char** argv) {
	cam::transports::enable_all();
	const auto l_schemes = cam::transport::schemes();
	const auto l_folder = cam::test::environment_variable("CAM_TEST_CERTIFICATES");
	if (std::find(l_schemes.begin(), l_schemes.end(), "zenoh") == l_schemes.end() || !l_folder || l_folder->empty()) {
		std::cout << "SKIP: this build has no Zenoh transport, or CAM_TEST_CERTIFICATES names no folder\n";
		return 77;
	}
	g_folder = *l_folder;
	doctest::Context l_context(argc, argv);
	return l_context.run();
}
