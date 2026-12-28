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

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * Protocol of an environment: None keeps it in its process, where it meets the others at its first start(), without
	 * connect; Loopback also meets the other processes of this machine, and opens its namespace to them for the whole
	 * process; the others reach other machines.
	 * Mqtts makes SIGPIPE ignored for the process when its action is still the default, a handler of the application
	 * stays (transport::TransportConfig::m_tls).
	 **/
	enum class Protocol : std::uint8_t { None, Loopback, Zenoh, Mqtt, Mqtts, ActressMas };

	/**
	 * Read a protocol from its name, as a command line writes it: loopback, zenoh, mqtt, mqtts or actressmas, in lower
	 * case. None has no name: it is the absence of a protocol.
	 * @param p_name The name
	 * @return The protocol, or none for any other name
	 * @snippet 09-network/main.cpp network
	 **/
	[[nodiscard]] inline std::optional<Protocol> protocol_of(const std::string_view p_name) {
		constexpr std::array<std::pair<std::string_view, Protocol>, 5> NAMES = {{{"loopback", Protocol::Loopback},
																				 {"zenoh", Protocol::Zenoh},
																				 {"mqtt", Protocol::Mqtt},
																				 {"mqtts", Protocol::Mqtts},
																				 {"actressmas", Protocol::ActressMas}}};
		for (const auto& [l_name, l_protocol]: NAMES) {
			if (p_name == l_name) {
				return l_protocol;
			}
		}
		return std::nullopt;
	}

	/**
	 * Encoding of the envelopes on the wire, the same for every environment of a namespace.
	 **/
	enum class Codec : std::uint8_t { Protobuf, Compact, Json };

	/**
	 * Version of the MQTT protocol spoken to the broker.
	 **/
	enum class MqttVersion : std::uint8_t { V5, V3_1_1 };

	/**
	 * Network of an environment, written with designated initializers:
	 * cam::Environment l_environment({.m_network = {.m_protocol = cam::Protocol::Zenoh, .m_namespace = "my-simulation"}});
	 * m_host:m_port is the meeting point of every protocol: the MQTT broker, the ActressMAS server, and with Zenoh the
	 * peer that listens there (the first environment that can listen there does, the others connect to it).
	 * @snippet 09-network/main.cpp network
	 **/
	struct NetworkConfig {
		/**
		 * Protocol; None keeps the environment in its process.
		 **/
		Protocol m_protocol = Protocol::None;

		/**
		 * Host of the meeting point (an address or a name).
		 **/
		std::string m_host = "127.0.0.1";

		/**
		 * Port of the meeting point; 0 for the port of the protocol (Zenoh 7447, MQTT 1883, MQTTS 8883, ActressMAS 5000).
		 **/
		std::uint16_t m_port = 0;

		/**
		 * Namespace of the environment, in its process as on the network ([a-z0-9-]{1,32}): the
		 * environments of different namespaces never see each other.
		 * @snippet 10-admin/main.cpp site
		 **/
		std::string m_namespace = "default";

		/**
		 * Encoding of the envelopes on the wire.
		 **/
		Codec m_codec = Codec::Protobuf;

		/**
		 * MQTT: version of the protocol.
		 **/
		MqttVersion m_mqtt_version = MqttVersion::V5;

		/**
		 * MQTT: user name (empty: none).
		 **/
		std::string m_username{};

		/**
		 * MQTT: password (empty: none).
		 **/
		std::string m_password{};

		/**
		 * Certificate of the authority that signed the others.
		 * MQTTS: it signed the broker (empty: the system ones, the default ones of OpenSSL: SSL_CERT_FILE, SSL_CERT_DIR or
		 * its own store). A certificate of the client needs it.
		 * Zenoh: with the three files, all that travels is encrypted, and only a program whose certificate this authority
		 * signed may join. Use an authority made for your system: whoever holds a certificate of it is trusted. One or two
		 * files are refused.
		 * The other protocols refuse the three.
		 * @snippet usages/environment_network.cpp certificates
		 **/
		std::string m_ca_file{};

		/**
		 * MQTTS and Zenoh: certificate of this program (empty: none); only with m_ca_file.
		 **/
		std::string m_certificate_file{};

		/**
		 * MQTTS and Zenoh: private key of this program (empty: none).
		 **/
		std::string m_key_file{};

		/**
		 * MQTTS: check the certificate of the broker. Zenoh always checks: with certificates, false is refused.
		 **/
		bool m_verify_peer = true;

		/**
		 * ActressMAS: name of the container of this environment on the server.
		 **/
		std::string m_container{};
	};

} // namespace cam
