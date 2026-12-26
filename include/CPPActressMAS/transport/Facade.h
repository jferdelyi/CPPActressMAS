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

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/transport/Transport.h>

/**
 * CPPActressMAS transport layer: the URLs of the transports. Environment::connect() builds one from the network of the
 * environment (NetworkConfig) and opens it here; open() also gives a transport by hand, for connect(transport). A
 * transport is chosen by the scheme of a URL, among the schemes registered (register_scheme): loopback always, the others
 * when their library registers them (transports::enable_all(), all/Transports.h, registers every one of this build):
 *   loopback://[namespace]                               in-process transport, shared by the environments of the process that name it
 *   mqtt://host[:port][/namespace][?options]             MQTT broker (CPPActressMAS_mqtt, mqtt::enable())
 *   mqtts://host[:port][/namespace][?options]            MQTT over TLS
 *   zenoh://[host:port][/namespace][?options]            Zenoh peer or router at host:port (CPPActressMAS_zenoh, zenoh::enable())
 *   actressmas://host[:port]/container                   ActressMAS v3.1 server (CPPActressMAS_actressmas, enable())
 * Common options: ns=, codec=protobuf|compact|json (protobuf by default). MQTT: mqtt=3.1.1, user=, password=, ca=,
 * cert=, key=, verify=0.
 * Zenoh: mode=peer|client, listen=tcp/host:port (repeatable, comma separated), scouting=multicast.
 * Without connect(), an environment stays offline; a Zenoh URL needs a host, a listen option or
 * multicast scouting.
 **/
namespace cam::transport {

	/**
	 * Schemes of the transports registered in this process.
	 * @return The schemes, "loopback" first ("loopback", "mqtt", "mqtts", "zenoh", "actressmas"...)
	 * @snippet usages/transport.cpp register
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
	 * @snippet usages/transport_types.cpp url
	 **/
	[[nodiscard]] Result<ParsedUrl> parse_url(const std::string& p_url, TransportConfig p_config = {});

	/**
	 * What makes the transport of a scheme from its parsed URL: the transport, not open yet, or an error.
	 **/
	using TransportMaker = std::function<Result<std::shared_ptr<Transport>>(
		ParsedUrl& p_url, std::shared_ptr<const EnvelopeCodec> p_codec)>;

	/**
	 * Register the transport of a scheme, from any thread; a scheme registered again is replaced, so registering twice
	 * is harmless. A URL of a scheme nobody registered is refused (NotSupported). A scheme other than the known ones
	 * (loopback, mqtt, mqtts, zenoh, actressmas) takes host:port as its endpoint and its path as its namespace.
	 * @param p_scheme The scheme, as written before "://"
	 * @param p_make What makes its transport
	 * @snippet usages/transport.cpp register
	 **/
	void register_scheme(const std::string& p_scheme, TransportMaker p_make);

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
	 * @snippet usages/transport_types.cpp shared
	 **/
	[[nodiscard]] Result<std::shared_ptr<Transport>> open(const std::string& p_url, TransportConfig p_config = {});

	/**
	 * Open the loopback of a namespace, the one open() gives for "loopback://", without a URL to read.
	 * @param p_config Its configuration; its namespace is a valid one
	 * @return The open transport, or an error (same namespace, another codec: InvalidConfiguration)
	 * @machinery
	 **/
	[[nodiscard]] Result<std::shared_ptr<Transport>> open_loopback(TransportConfig p_config);

	/**
	 * Open a transport of its own from a URL: never shared with the environments of the process, even for
	 * loopback (tests, benchmarks, two nodes in one process).
	 * @param p_url The URL
	 * @param p_config Defaults completed by the URL
	 * @return The open transport, or an error (unknown scheme: NotSupported)
	 * @snippet usages/transport_types.cpp shared
	 **/
	[[nodiscard]] Result<std::shared_ptr<Transport>> open_unshared(const std::string& p_url,
																   TransportConfig p_config = {});

} // namespace cam::transport
