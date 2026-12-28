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

// The opening of the Zenoh transport itself, without the facade, which refuses a part of this before: what it refuses,
// in which order and in which words, before a session opens; and what a failed opening leaves. Two sessions at most, on
// 127.0.0.1.

#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <utility>

#include <transport/zenoh/ZenohTransport.h>

namespace {

	using cam::ErrorCode;
	using cam::transport::TransportConfig;
	using cam::transport::ZenohOptions;
	using cam::transport::ZenohTransport;

	// Options that would open, listening on this port
	ZenohOptions listening(const std::string& p_port) {
		ZenohOptions l_options;
		l_options.m_listen = {"tcp/127.0.0.1:" + p_port};
		return l_options;
	}

	TransportConfig config() {
		TransportConfig l_config;
		l_config.m_namespace = "cam-test-open";
		l_config.m_connect_timeout = std::chrono::milliseconds(400);
		return l_config;
	}

	// Why the transport does not open: its message; its code is checked here
	std::string refusal(TransportConfig p_config, ZenohOptions p_options) {
		ZenohTransport l_transport(std::move(p_config), std::move(p_options));
		const auto l_opened = l_transport.open();
		REQUIRE_FALSE(l_opened);
		CHECK(l_opened.error().m_code == ErrorCode::InvalidConfiguration);
		CHECK(l_transport.session_id().empty());
		return l_opened.error().m_message;
	}

}  // namespace

TEST_CASE("each setting that cannot open is refused with its reason") {
	TransportConfig l_config = config();
	l_config.m_namespace = "a/b";
	CHECK(refusal(l_config, listening("17488")) == "invalid namespace");

	ZenohOptions l_router = listening("17488");
	l_router.m_mode = "router";
	CHECK(refusal(config(), l_router) == "zenoh mode must be peer or client");

	CHECK(refusal(config(), {}) ==
		  "zenoh needs an endpoint: zenoh://host:port, ?listen=tcp/host:port or ?scouting=multicast");

	TransportConfig l_authority = config();
	l_authority.m_ca_file = "no-such-authority.crt";
	CHECK(refusal(l_authority, listening("17488")) == "cannot read no-such-authority.crt");

	ZenohOptions l_encrypted;
	l_encrypted.m_connect = {"tcp/127.0.0.1:17488", "tls/127.0.0.1:17488"};
	CHECK(refusal(config(), l_encrypted) == "a tls/ endpoint needs certificates: tls/127.0.0.1:17488");
}

TEST_CASE("of several faults, the first one checked is told: namespace, mode, endpoint, certificates, then addresses") {
	TransportConfig l_config = config();
	l_config.m_namespace = "a/b";
	l_config.m_ca_file = "no-such-authority.crt";
	ZenohOptions l_options;
	l_options.m_mode = "router";
	CHECK(refusal(l_config, l_options) == "invalid namespace");
	l_config.m_namespace = "cam-test-open";
	CHECK(refusal(l_config, l_options) == "zenoh mode must be peer or client");
	l_options.m_mode = "client";
	CHECK(refusal(l_config, l_options).starts_with("zenoh needs an endpoint"));
	l_options.m_connect = {"tcp/127.0.0.1:17488"};
	CHECK(refusal(l_config, l_options) == "cannot read no-such-authority.crt");
}

TEST_CASE("a peer that nobody answers fails after its delay, and the same transport opens once somebody does") {
	ZenohOptions l_options;
	l_options.m_connect = {"tcp/127.0.0.1:17489"};
	ZenohTransport l_transport(config(), l_options);
	const auto l_begin = std::chrono::steady_clock::now();
	const auto l_alone = l_transport.open();
	REQUIRE_FALSE(l_alone);
	CHECK(l_alone.error().m_code == ErrorCode::Timeout);
	CHECK(l_alone.error().m_message == "no zenoh peer reached at [\"tcp/127.0.0.1:17489\"]");
	CHECK(std::chrono::steady_clock::now() - l_begin >= std::chrono::milliseconds(400));
	CHECK(l_transport.session_id().empty());
	CHECK(l_transport.close(std::chrono::milliseconds(0)).error().m_code == ErrorCode::NotConnected);

	ZenohTransport l_other(config(), listening("17489"));
	REQUIRE(l_other.open());
	TransportConfig l_patient = config();
	l_patient.m_connect_timeout = std::chrono::seconds(10);
	ZenohTransport l_second(l_patient, l_options);
	REQUIRE(l_second.open());
	CHECK(l_second.close(std::chrono::milliseconds(0)));
	// The one that failed: the peer is there now
	bool l_opened = false;
	for (int i = 0; i < 20 && !l_opened; i++) {
		l_opened = l_transport.open().has_value();
	}
	REQUIRE(l_opened);
	CHECK_FALSE(l_transport.session_id().empty());
	CHECK(l_transport.close(std::chrono::milliseconds(0)));
	CHECK(l_other.close(std::chrono::milliseconds(0)));
}

TEST_CASE("a transport opens once, and again after its close") {
	ZenohTransport l_transport(config(), listening("17490"));
	REQUIRE(l_transport.open());
	const auto l_twice = l_transport.open();
	REQUIRE_FALSE(l_twice);
	CHECK(l_twice.error().m_code == ErrorCode::AlreadyConnected);
	CHECK(l_twice.error().m_message == "zenoh transport already open");
	CHECK_FALSE(l_transport.session_id().empty());
	REQUIRE(l_transport.close(std::chrono::milliseconds(0)));
	REQUIRE(l_transport.open());
	CHECK(l_transport.close(std::chrono::milliseconds(0)));
}
