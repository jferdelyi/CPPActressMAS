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

// The small types of the transports (Types.h, Envelope.h, Facade.h): each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <CPPActressMAS/transport/Envelope.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/util/Identifier.h>

using namespace cam;
using namespace cam::transport;

namespace {

	//! [result]
	// A function that may fail returns a Result: its value, or why there is none
	Result<int> read_port(const std::string& p_text) {
		if (p_text.empty() || p_text.size() > 5 || p_text.find_first_not_of("0123456789") != std::string::npos) {
			return make_error(ErrorCategory::Validation, ErrorCode::InvalidConfiguration, "not a port: " + p_text);
		}
		return std::stoi(p_text);
	}

	std::string told(const std::string& p_text) {
		const Result<int> l_port = read_port(p_text);
		if (!l_port) {  // or l_port.has_value()
			return std::string(to_string(l_port.error().m_code)) + ", " + l_port.error().m_message;
		}
		return "port " + std::to_string(l_port.value());
	}
	//! [result]

	//! [errors]
	// The two errors a transport returns the most, and a success without a value
	Result<void> check(const int p_native, const std::string& p_text) {
		if (p_native != 0) {
			return transport_failure("the socket is closed", p_native);  // the code of the system goes along
		}
		if (p_text.empty()) {
			return invalid_envelope("nothing to read");
		}
		return {};
	}
	//! [errors]

} // namespace

TEST_CASE("a value or an error") {
	CHECK(told("7447") == "port 7447");
	CHECK(told("abc").find("not a port: abc") != std::string::npos);
	CHECK(read_port("80").has_value());

	CHECK(check(0, "x").has_value());
	CHECK(check(9, "x").error().m_native == 9);
	CHECK(check(9, "x").error().m_code == ErrorCode::TransportFailure);
	CHECK(check(0, "").error().m_code == ErrorCode::InvalidEnvelope);
}

TEST_CASE("the address of an environment, as a key") {
	const std::string l_environment = cam::generate_uuid();
	//! [address]
	// Where the messages of an environment go; the key is the topic of MQTT, the key expression of Zenoh
	const Address l_address = {AddressKind::EnvIn, "my-simulation", l_environment};
	const std::string l_key = l_address.to_key();
	CHECK(l_key == "cam/v1/my-simulation/env/" + l_environment + "/in");

	CHECK(Address::parse(l_key) == l_address);
	CHECK_FALSE(Address::parse("somebody/else"));  // not a key of the library
	//! [address]
}

TEST_CASE("the texts that may be in a key") {
	//! [valid]
	CHECK(is_valid_namespace("my-simulation"));  // [a-z0-9-], 32 characters at most
	CHECK_FALSE(is_valid_namespace("My simulation"));

	CHECK(is_valid_identifier("sensor-1"));  // no slash, no space, no wildcard
	CHECK_FALSE(is_valid_identifier("sensor/#"));

	CHECK(is_canonical_uuid("123e4567-e89b-12d3-a456-426614174000"));  // the id of an environment
	CHECK_FALSE(is_canonical_uuid("sensor-1"));
	//! [valid]
}

TEST_CASE("the stream of an envelope and its address") {
	//! [stream]
	// An envelope says on which stream it left: the address it goes to follows from it, and back
	Envelope l_envelope;
	l_envelope.m_stream_kind = to_stream_kind(AddressKind::EnvAgent);
	CHECK(l_envelope.m_stream_kind == StreamKind::Agent);
	CHECK(to_address_kind(l_envelope.m_stream_kind) == AddressKind::EnvAgent);
	//! [stream]
}

TEST_CASE("who really sent an envelope") {
	//! [sender]
	// The agent moved: its former host forwards what still comes for it, in its own name
	Envelope l_envelope;
	l_envelope.m_sender_environment = "former-host";
	l_envelope.m_origin_environment = "sender";
	CHECK(l_envelope.effective_sender_environment() == "sender");
	//! [sender]
	l_envelope.m_origin_environment.clear();
	CHECK(l_envelope.effective_sender_environment() == "former-host");
}

TEST_CASE("a transport by its URL") {
	//! [url]
	// To check what a user typed, without opening anything
	const Result<ParsedUrl> l_url = parse_url("mqtt://broker/my-simulation?codec=json");
	REQUIRE(l_url);
	CHECK(l_url.value().m_scheme == "mqtt");
	CHECK(l_url.value().m_host == "broker");
	CHECK(l_url.value().m_port == "1883");  // the port of the scheme
	CHECK(l_url.value().m_config.m_namespace == "my-simulation");
	CHECK_FALSE(parse_url("mqtt://broker/my-simulation?colour=red"));
	//! [url]
	//! [shared]
	// The same URL gives the same transport, as long as somebody keeps it; open_unshared() gives one of its own
	const auto l_first = open("loopback://usages-shared");
	const auto l_second = open("loopback://usages-shared");
	const auto l_alone = open_unshared("loopback://usages-shared");
	CHECK(l_first.value() == l_second.value());
	CHECK(l_first.value() != l_alone.value());
	//! [shared]
}
