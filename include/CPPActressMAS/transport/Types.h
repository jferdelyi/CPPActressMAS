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

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <CPPActressMAS/Network.h>
#include <CPPActressMAS/Result.h>

/**
 * CPPActressMAS transport layer: basic types shared by the core, the codecs and the transports.
 * None of these types depends on a network library.
 **/
namespace cam::transport {

	/**
	 * Kind of destination of a publication (key scheme: `cam/v1/<namespace>/...`).
	 **/
	enum class AddressKind : std::uint8_t {
		EnvIn,        ///< `cam/v1/<ns>/env/<uuid>/in`: unicast, name or fragment aimed at one environment, replies
		EnvAgent,     ///< `cam/v1/<ns>/env/<uuid>/agent`: incoming migration
		EnvQuery,     ///< `cam/v1/<ns>/env/<uuid>/query`: requests (transports with request/reply)
		EnvPresence,  ///< `cam/v1/<ns>/env/<uuid>/presence`: presence of an environment and directory events
		AllIn,        ///< `cam/v1/<ns>/all/in`: explicit network scope (broadcast, name, fragment)
		NodePresence  ///< `cam/v1/<ns>/node/<uuid>/presence`: presence of a node (one transport instance)
	};

	/**
	 * Destination of a publication. The target is an environment id (EnvIn, EnvAgent, EnvQuery,
	 * EnvPresence), a node id (NodePresence) or empty (AllIn).
	 **/
	struct Address {
		/**
		 * Kind of destination.
		 **/
		AddressKind m_kind = AddressKind::EnvIn;

		/**
		 * Namespace of the key, the same for every environment of a simulation.
		 **/
		std::string m_namespace = "default";

		/**
		 * Environment id, node id, or empty for AllIn.
		 **/
		std::string m_target;

		/**
		 * Key of this address in the fixed-level scheme.
		 * @return The key, for example `cam/v1/default/env/<uuid>/in`
		 * @snippet usages/transport_types.cpp address
		 **/
		[[nodiscard]] std::string to_key() const;

		/**
		 * Parse a key of the fixed-level scheme.
		 * @param p_key The key
		 * @return The address, or nothing if the key does not follow the scheme
		 * @snippet usages/transport_types.cpp address
		 **/
		static std::optional<Address> parse(std::string_view p_key);

		/**
		 * Two addresses are equal when their kind, namespace and target are.
		 **/
		bool operator==(const Address&) const = default;
	};

	/**
	 * True if the text is an acceptable namespace: [a-z0-9-], 1 to 32 characters.
	 * @param p_namespace The text
	 * @return True if valid
	 * @snippet usages/transport_types.cpp valid
	 **/
	[[nodiscard]] bool is_valid_namespace(std::string_view p_namespace);

	/**
	 * True if the text is an acceptable identifier for the wire: 1 to 128 printable ASCII characters,
	 * without slash, whitespace, '+', '#' or '*'.
	 * @param p_identifier The text
	 * @return True if valid
	 * @snippet usages/transport_types.cpp valid
	 **/
	[[nodiscard]] bool is_valid_identifier(std::string_view p_identifier);

	/**
	 * True if the text is a canonical UUID (8-4-4-4-12 hexadecimal digits).
	 * @param p_text The text
	 * @return True if canonical
	 * @snippet usages/transport_types.cpp valid
	 **/
	[[nodiscard]] bool is_canonical_uuid(std::string_view p_text);

	/**
	 * What a transport can do; the core only requires pubsub.
	 **/
	struct Capabilities {
		/**
		 * Publish on keys and subscribe to them: the only capability the core requires.
		 **/
		bool m_pubsub = true;

		/**
		 * Queries answered by the other nodes (directory fallback).
		 **/
		bool m_request_reply = false;

		/**
		 * Presence of the nodes followed by the transport itself: the death of a process takes its environments offline.
		 **/
		bool m_liveliness = false;

		/**
		 * A newcomer receives the last presence of every attached environment.
		 **/
		bool m_retained_presence = false;

		/**
		 * The publications of one sender arrive in the order they were published.
		 **/
		bool m_ordered_per_sender = false;

		/**
		 * No publication is lost.
		 **/
		bool m_at_least_once = false;

		/**
		 * publish() may be called from several threads at once.
		 **/
		bool m_thread_safe_publish = false;

		/**
		 * Never leaves this machine (the loopback): what arrives comes from this process or from a process of the same
		 * user on this machine, which the administration channel trusts more than a network (AdminRights).
		 **/
		bool m_machine_only = false;

		/**
		 * The members it reaches are environments of this library: they answer requests and take agents. False for the
		 * containers of ActressMAS in C#, which only exchange messages.
		 **/
		bool m_full_environments = true;
	};

	/**
	 * Configuration of a transport instance (one node: one connection, one namespace, one codec).
	 **/
	struct TransportConfig {
		/**
		 * Namespace of the keys ([a-z0-9-], 1 to 32 characters): the environments of one simulation share it.
		 **/
		std::string m_namespace = "default";

		/**
		 * Broker or peer to connect to ("tcp://host:port" or "ssl://host:port" for MQTT, "tcp/host:port" for Zenoh).
		 **/
		std::string m_endpoint{};

		/**
		 * Time open() waits for the connection.
		 **/
		std::chrono::milliseconds m_connect_timeout{5000};

		/**
		 * Loopback: also reach the other processes of the machine. False keeps the transport to this process, until
		 * someone opens it with true.
		 **/
		bool m_machine = true;

		/**
		 * How long a reader of local sockets keeps polling after a message before it sleeps (0: it always sleeps). Waking
		 * a sleeping thread costs tens of microseconds per message (about 40 on macOS); polling a little avoids it during
		 * an exchange and costs nothing when the link is quiet. Used by the machine scope of the loopback.
		 **/
		std::chrono::microseconds m_active_read{200};

		/**
		 * Time the MQTT broker keeps the session of a disconnected client.
		 **/
		std::chrono::seconds m_session_expiry{300};

		/**
		 * Envelope codec: "protobuf" (default), "compact" or "json".
		 **/
		std::string m_codec = "protobuf";

		/**
		 * Largest envelope sent or accepted; a larger one is refused.
		 **/
		std::size_t m_max_envelope_bytes = 1u << 20;

		/**
		 * TLS connection (mqtts). It makes SIGPIPE ignored for the process when its action is still the default, a
		 * handler of the application stays: OpenSSL writes the end of a connection on a socket shut for writing.
		 **/
		bool m_tls = false;

		/**
		 * File of the certificate authority that signed the certificate of the broker, or with Zenoh those of every program
		 * (TLS). Empty with MQTT: the system ones, the default ones of OpenSSL (SSL_CERT_FILE, SSL_CERT_DIR or its own
		 * store).
		 **/
		std::string m_ca_file{};

		/**
		 * File of the certificate of this program (TLS), only with m_ca_file.
		 **/
		std::string m_certificate_file{};

		/**
		 * File of the private key of this program (TLS).
		 **/
		std::string m_key_file{};

		/**
		 * Verify the certificate of the broker (TLS); Zenoh always verifies.
		 **/
		bool m_verify_peer = true;

		/**
		 * User name given to the MQTT broker.
		 **/
		std::string m_username{};

		/**
		 * Password given to the MQTT broker.
		 **/
		std::string m_password{};
	};

	/**
	 * Build the error of an envelope that cannot be encoded or decoded (Validation, InvalidEnvelope).
	 * @param p_message The message
	 * @return The error
	 * @snippet usages/transport_types.cpp errors
	 **/
	inline Error invalid_envelope(std::string p_message) {
		return make_error(ErrorCategory::Validation, ErrorCode::InvalidEnvelope, std::move(p_message));
	}

	/**
	 * Build the error of a transport that failed (Transport, TransportFailure).
	 * @param p_message The message
	 * @param p_native The native code, if any
	 * @return The error
	 * @snippet usages/transport_types.cpp errors
	 **/
	inline Error transport_failure(std::string p_message, const int p_native = 0) {
		return make_error(ErrorCategory::Transport, ErrorCode::TransportFailure, std::move(p_message), p_native);
	}

} // namespace cam::transport
