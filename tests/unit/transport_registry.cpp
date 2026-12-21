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
// The registry of the schemes (transport/Facade.h): a transport joins the core by registering its scheme, a URL of a
// scheme nobody registered is refused before anything opens. This program links no transport library: ActressMAS, MQTT
// and Zenoh are not registered here. Loopback only: no network.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>

namespace {


	// A transport for a scheme of the tests: the loopback, with the configuration of its URL
	cam::transport::Result<std::shared_ptr<cam::transport::Transport>>
	make_test_transport(cam::transport::ParsedUrl& p_url,
						std::shared_ptr<const cam::transport::EnvelopeCodec> p_codec) {
		return std::shared_ptr<cam::transport::Transport>(std::make_shared<cam::transport::LoopbackTransport>(
			std::move(p_url.m_config), cam::transport::LoopbackOptions{}, std::move(p_codec)));
	}

	// How many times a scheme is listed
	long listed(const std::string& p_scheme) {
		const auto l_schemes = cam::transport::schemes();
		return static_cast<long>(std::count(l_schemes.begin(), l_schemes.end(), p_scheme));
	}

} // namespace

TEST_SUITE("transport registry") {

	TEST_CASE("without their libraries, MQTT and Zenoh URLs are refused, and only the loopback is listed") {
		CHECK(cam::transport::schemes() == std::vector<std::string>{"loopback"});
		for (const auto& [l_url, l_call]: {std::pair{"mqtt://127.0.0.1:1/unit", "cam::transport::mqtt::enable()"},
										   std::pair{"mqtts://127.0.0.1:1/unit", "cam::transport::mqtt::enable()"},
										   std::pair{"zenoh://127.0.0.1:1/unit", "cam::transport::zenoh::enable()"}}) {
			CAPTURE(l_url);
			const auto l_refused = cam::transport::open(l_url);
			REQUIRE_FALSE(l_refused);
			CHECK(l_refused.error().m_code == cam::transport::ErrorCode::NotSupported);
			CHECK(l_refused.error().m_message.find(l_call) != std::string::npos);
		}
	}

	TEST_CASE("an ActressMAS URL without its library is refused, and the refusal names the call that brings it") {
		CHECK(listed("actressmas") == 0);
		const auto l_refused = cam::transport::open("actressmas://127.0.0.1:1/Container1");
		REQUIRE_FALSE(l_refused);
		CHECK(l_refused.error().m_code == cam::transport::ErrorCode::NotSupported);
		CHECK(l_refused.error().m_message.find("cam::transport::actressmas::enable()") != std::string::npos);
		// Through the network of an environment, the same refusal
		cam::Environment l_env(
			{.m_network = {.m_protocol = cam::Protocol::ActressMas, .m_port = 1, .m_container = "Container1"}});
		const auto l_connected = l_env.connect();
		REQUIRE_FALSE(l_connected);
		CHECK(l_connected.error().m_code == cam::transport::ErrorCode::NotSupported);
		CHECK_FALSE(l_env.is_connected());
	}

	TEST_CASE("a registered scheme opens its transport, and an environment connects to it") {
		CHECK(listed("unit-registry") == 0);
		REQUIRE_FALSE(cam::transport::open("unit-registry://nowhere/unit-registry"));
		register_scheme("unit-registry", make_test_transport);
		CHECK(listed("unit-registry") == 1);
		CHECK(cam::transport::schemes().front() == "loopback");
		const auto l_transport = cam::transport::open("unit-registry://nowhere/unit-registry");
		REQUIRE(l_transport);
		CHECK(l_transport.value()->config().m_namespace == "unit-registry");  // its path is its namespace
		cam::Environment l_env({.m_network = {.m_namespace = "unit-registry"}});
		REQUIRE(l_env.connect(l_transport.value()));
		CHECK(l_env.is_connected());
		REQUIRE(l_env.disconnect());
	}

	TEST_CASE("a scheme registered again is replaced, not listed twice") {
		register_scheme("unit-again", make_test_transport);
		register_scheme("unit-again", make_test_transport);
		CHECK(listed("unit-again") == 1);
	}

	TEST_CASE("schemes registered from several threads at once are each listed once") {
		std::vector<std::thread> l_threads;
		for (int l_thread = 0; l_thread < 8; l_thread++) {
			l_threads.emplace_back([l_thread] {
				for (int l_round = 0; l_round < 50; l_round++) {
					register_scheme("unit-shared", make_test_transport);
					register_scheme("unit-thread-" + std::to_string(l_thread), make_test_transport);
					(void) cam::transport::schemes();
				}
			});
		}
		for (auto& l_thread: l_threads) {
			l_thread.join();
		}
		CHECK(listed("unit-shared") == 1);
		for (int l_thread = 0; l_thread < 8; l_thread++) {
			CHECK(listed("unit-thread-" + std::to_string(l_thread)) == 1);
		}
	}
}
