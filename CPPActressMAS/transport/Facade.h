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

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Transport.h"

/**
 * CPPActressMAS transport layer: the URLs of the transports. Environment::connect() builds one from the network of the
 * environment (NetworkConfig) and opens it here; open() also gives a transport by hand, for connect(transport). The
 * transports compiled in are chosen by the scheme of a URL (selected at configuration time, no registry):
 *   loopback://[namespace]                               in-process transport, shared by the environments of the process that name it
 *   mqtt://host[:port][/namespace][?options]             MQTT broker (CAM_TRANSPORT_MQTT)
 *   mqtts://host[:port][/namespace][?options]            MQTT over TLS
 *   zenoh://[host:port][/namespace][?options]            Zenoh peer or router at host:port (CAM_TRANSPORT_ZENOH)
 * Common options: ns=, codec=protobuf|compact|json (protobuf by default). MQTT: mqtt=3.1.1, user=, password=, ca=,
 * cert=, key=, verify=0.
 * Zenoh: mode=peer|client, listen=tcp/host:port (repeatable, comma separated), scouting=multicast.
 * Without connect(), an environment stays offline; a Zenoh URL needs a host, a listen option or
 * multicast scouting.
 **/
namespace cam::transport {

	/**
	 * Schemes of the transports compiled in this build.
	 * @return The schemes ("loopback", "mqtt", "mqtts", "zenoh"...)
	 **/
	[[nodiscard]] std::vector<std::string> schemes();

	/**
	 * A transport URL taken apart: scheme, configuration, and the scheme-specific options of the query.
	 **/
	struct ParsedUrl {
		/**
		 * Scheme: "loopback", "mqtt", "mqtts" or "zenoh".
		 **/
		std::string m_scheme;

		/**
		 * Host, empty when the URL has none.
		 **/
		std::string m_host;

		/**
		 * Port; for MQTT and Zenoh, the default of the scheme when the URL has none.
		 **/
		std::string m_port;

		/**
		 * Configuration built from the URL and the defaults.
		 **/
		TransportConfig m_config;

		/**
		 * Pairs of the query that only the scheme interprets (mqtt=, mode=, listen=, connect=, scouting=).
		 **/
		std::vector<std::pair<std::string, std::string>> m_options;
	};

	/**
	 * Parse a transport URL into a configuration.
	 * @param p_url The URL
	 * @param p_config Defaults to complete (namespace when the URL has none, timeouts...)
	 * @return The parsed URL, or an error (unknown scheme, unknown option, invalid namespace)
	 **/
	[[nodiscard]] Result<ParsedUrl> parse_url(const std::string& p_url, TransportConfig p_config = {});

	/**
	 * Open a transport from a URL (one connection, one namespace), shared in the process: the URLs of the same
	 * scheme, namespace and meeting point (loopback: the namespace alone; Zenoh: the endpoints listened or connected
	 * to, so listening on a point and connecting to it are one transport; MQTT: the broker) and the same options
	 * (Zenoh mode and scouting, MQTT version) get the same instance while one holder keeps it. The first one sets
	 * the timeouts and limits; another codec, other credentials or other TLS settings are refused. ActressMAS is
	 * never shared: its container names the connection.
	 * @param p_url The URL
	 * @param p_config Defaults completed by the URL
	 * @return The open transport, or an error (unknown scheme: NotSupported; same key, another configuration:
	 * InvalidConfiguration)
	 **/
	[[nodiscard]] Result<std::shared_ptr<Transport>> open(const std::string& p_url, TransportConfig p_config = {});

	/**
	 * Open a transport of its own from a URL: never shared with the environments of the process, even for
	 * loopback (tests, benchmarks, two nodes in one process).
	 * @param p_url The URL
	 * @param p_config Defaults completed by the URL
	 * @return The open transport, or an error (unknown scheme: NotSupported)
	 **/
	[[nodiscard]] Result<std::shared_ptr<Transport>> open_unshared(const std::string& p_url, TransportConfig p_config = {});

} // namespace cam::transport
