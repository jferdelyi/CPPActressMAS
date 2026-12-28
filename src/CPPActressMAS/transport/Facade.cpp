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

#include <CPPActressMAS/detail/Certificates.h>
#include <CPPActressMAS/transport/Facade.h>

#include <algorithm>
#include <map>
#include <mutex>

#include <CPPActressMAS/transport/codec/EnvelopeCodec.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>

namespace cam::transport {

	namespace {

		// The error of a URL that cannot be read
		Error invalid_url(const std::string& p_message) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, p_message);
		}

		// key=value pairs separated by '&'
		std::vector<std::pair<std::string, std::string>> parse_query(const std::string& p_query) {
			std::vector<std::pair<std::string, std::string>> l_pairs;
			std::size_t l_start = 0;
			while (l_start < p_query.size()) {
				const std::size_t l_amp = p_query.find('&', l_start);
				const std::string l_item =
					p_query.substr(l_start, l_amp == std::string::npos ? std::string::npos : l_amp - l_start);
				const std::size_t l_equal = l_item.find('=');
				if (l_equal == std::string::npos) {
					l_pairs.emplace_back(l_item, "");
				} else {
					l_pairs.emplace_back(l_item.substr(0, l_equal), l_item.substr(l_equal + 1));
				}
				if (l_amp == std::string::npos) {
					break;
				}
				l_start = l_amp + 1;
			}
			return l_pairs;
		}

		// values separated by ',' (only the Zenoh endpoints are lists)
		std::vector<std::string> split_list(const std::string& p_text) {
			std::vector<std::string> l_values;
			std::size_t l_start = 0;
			while (l_start <= p_text.size()) {
				const std::size_t l_comma = p_text.find(',', l_start);
				const std::string l_value =
					p_text.substr(l_start, l_comma == std::string::npos ? std::string::npos : l_comma - l_start);
				if (!l_value.empty()) {
					l_values.push_back(l_value);
				}
				if (l_comma == std::string::npos) {
					break;
				}
				l_start = l_comma + 1;
			}
			return l_values;
		}

		// True for the schemes of MQTT, with or without TLS
		bool is_mqtt(const std::string& p_scheme) {
			return p_scheme == "mqtt" || p_scheme == "mqtts";
		}

		// The loopback of a URL
		Result<std::shared_ptr<Transport>> make_loopback(ParsedUrl& p_url,
														 std::shared_ptr<const EnvelopeCodec> p_codec) {
			LoopbackOptions l_options;
			l_options.m_machine = p_url.m_config.m_machine;
			return std::shared_ptr<Transport>(std::make_shared<LoopbackTransport>(
				std::move(p_url.m_config), std::move(l_options), std::move(p_codec)));
		}

		// The transports of the schemes: the loopback of the core, then those their library registers, in that order
		struct Registry {
			Registry() { add("loopback", make_loopback); }

			// Under m_mutex once built
			void add(const std::string& p_scheme, TransportMaker p_make) {
				if (!m_makers.contains(p_scheme)) {
					m_order.push_back(p_scheme);
				}
				m_makers[p_scheme] = std::move(p_make);
			}

			std::mutex m_mutex;
			std::vector<std::string> m_order;
			std::map<std::string, TransportMaker> m_makers;
		};

		// The registry of the schemes of the program, built at its first use
		Registry& registry() {
			static Registry s_registry;
			return s_registry;
		}

		// What makes the transport of a scheme; empty when nobody registered it
		TransportMaker maker_of(const std::string& p_scheme) {
			Registry& l_registry = registry();
			const std::lock_guard<std::mutex> l_lock(l_registry.m_mutex);
			const auto l_found = l_registry.m_makers.find(p_scheme);
			return l_found == l_registry.m_makers.end() ? TransportMaker() : l_found->second;
		}

		// Why a scheme has no transport: the option or the call that brings it
		std::string missing_transport(const std::string& p_scheme) {
			if (is_mqtt(p_scheme)) {
				return "no MQTT transport is enabled: call cam::transport::mqtt::enable()";
			}
			if (p_scheme == "zenoh") {
				return "no Zenoh transport is enabled: call cam::transport::zenoh::enable()";
			}
			if (p_scheme == "actressmas") {
				return "no ActressMAS transport is enabled: call cam::transport::actressmas::enable()";
			}
			return "no transport is registered for the scheme " + p_scheme;
		}

		// A URL cut in its parts, <scheme>://<host>:<port>/<path>?<query>: empty when they are not there, but the scheme
		struct SplitUrl {
			ParsedUrl m_url;
			std::string m_authority;
			std::string m_path;
			std::string m_query;
		};

		Result<SplitUrl> split_url(const std::string& p_url) {
			const std::size_t l_separator = p_url.find("://");
			if (l_separator == std::string::npos || l_separator == 0) {
				return invalid_url("transport URL without scheme: " + p_url);
			}
			SplitUrl l_split;
			l_split.m_url.m_scheme = p_url.substr(0, l_separator);
			std::string l_rest = p_url.substr(l_separator + 3);
			if (const std::size_t l_question = l_rest.find('?'); l_question != std::string::npos) {
				l_split.m_query = l_rest.substr(l_question + 1);
				l_rest.resize(l_question);
			}
			if (const std::size_t l_slash = l_rest.find('/'); l_slash != std::string::npos) {
				l_split.m_path = l_rest.substr(l_slash + 1);
				l_rest.resize(l_slash);
			}
			l_split.m_url.m_host = l_rest;
			// The colons of an IPv6 address between brackets are not the one of a port
			if (const std::size_t l_colon = l_rest.rfind(':');
				l_colon != std::string::npos && l_rest.find(']') == std::string::npos) {
				l_split.m_url.m_host = l_rest.substr(0, l_colon);
				l_split.m_url.m_port = l_rest.substr(l_colon + 1);
			}
			l_split.m_authority = std::move(l_rest);
			return l_split;
		}

		// host:port of a URL, on the port of its scheme when it names none
		std::string address_of(ParsedUrl& p_url, const char* p_default_port) {
			if (p_url.m_port.empty()) {
				p_url.m_port = p_default_port;
			}
			return p_url.m_host + ":" + p_url.m_port;
		}

		// actressmas://host:port/<container>: the server of the C# (port 5000 as in its examples) and the name of the
		// container, the identity of the connection
		Result<void> place_actressmas(SplitUrl& p_split, const std::string& p_text) {
			if (p_split.m_url.m_host.empty()) {
				return invalid_url("actressmas URL without server: " + p_text);
			}
			if (p_split.m_path.empty()) {
				return invalid_url("actressmas URL without container name: " + p_text);
			}
			p_split.m_url.m_config.m_endpoint = address_of(p_split.m_url, "5000");
			p_split.m_url.m_options.emplace_back("container", p_split.m_path);
			return {};
		}

		// The endpoint and the namespace of a URL, as its scheme reads its address and its path
		Result<void> place(SplitUrl& p_split, const std::string& p_text) {
			ParsedUrl& l_url = p_split.m_url;
			TransportConfig& l_config = l_url.m_config;
			if (l_url.m_scheme == "loopback") {
				if (!p_split.m_authority.empty()) {
					l_config.m_namespace = p_split.m_authority;
				}
				return {};
			}
			if (l_url.m_scheme == "actressmas") {
				return place_actressmas(p_split, p_text);
			}
			if (is_mqtt(l_url.m_scheme)) {
				if (l_url.m_host.empty()) {
					return invalid_url("mqtt URL without host: " + p_text);
				}
				l_config.m_tls = l_url.m_scheme == "mqtts";
				l_config.m_endpoint =
					(l_config.m_tls ? "ssl://" : "tcp://") + address_of(l_url, l_config.m_tls ? "8883" : "1883");
			} else if (l_url.m_scheme == "zenoh") {
				// No address at all names no peer; a port alone is a peer without its host
				if (!p_split.m_authority.empty()) {
					if (l_url.m_host.empty()) {
						return invalid_url("zenoh URL without host: " + p_text);
					}
					l_config.m_endpoint = "tcp/" + address_of(l_url, "7447");
				}
			} else if (maker_of(l_url.m_scheme)) {
				// A scheme its library registered: host:port is its endpoint
				l_config.m_endpoint = p_split.m_authority;
			} else {
				return make_error(ErrorCategory::State, ErrorCode::NotSupported,
								  "unknown transport scheme: " + l_url.m_scheme);
			}
			if (!p_split.m_path.empty()) {
				l_config.m_namespace = p_split.m_path;
			}
			return {};
		}

		Error unknown_option(const std::string& p_key) {
			return invalid_url("unknown transport option: " + p_key);
		}

		// The files of the certificates, named in the query of an mqtt or a zenoh URL; false for another option
		bool set_certificate_option(TransportConfig& p_config, const std::string& p_key, const std::string& p_value) {
			if (p_key == "ca") {
				p_config.m_ca_file = p_value;
			} else if (p_key == "cert") {
				p_config.m_certificate_file = p_value;
			} else if (p_key == "key") {
				p_config.m_key_file = p_value;
			} else {
				return false;
			}
			return true;
		}

		// An option of the query of an mqtt URL
		Result<void> set_mqtt_option(ParsedUrl& p_url, const std::string& p_key, const std::string& p_value) {
			TransportConfig& l_config = p_url.m_config;
			if (set_certificate_option(l_config, p_key, p_value)) {
				return {};
			}
			if (p_key == "user") {
				l_config.m_username = p_value;
			} else if (p_key == "password") {
				l_config.m_password = p_value;
			} else if (p_key == "verify") {
				l_config.m_verify_peer = p_value != "0" && p_value != "false";
			} else if (p_key == "mqtt") {
				if (p_value != "5" && p_value != "3.1.1") {
					return invalid_url("unknown MQTT version: " + p_value);
				}
				p_url.m_options.emplace_back(p_key, p_value);
			} else {
				return unknown_option(p_key);
			}
			return {};
		}

		// An option of the query of a zenoh URL, read by its transport
		Result<void> set_zenoh_option(ParsedUrl& p_url, const std::string& p_key, const std::string& p_value) {
			if (set_certificate_option(p_url.m_config, p_key, p_value)) {
				return {};
			}
			if (p_key != "mode" && p_key != "listen" && p_key != "connect" && p_key != "scouting") {
				return unknown_option(p_key);
			}
			if (p_key == "mode" && p_value != "peer" && p_value != "client") {
				return invalid_url("unknown zenoh mode: " + p_value);
			}
			if (p_key == "scouting" && p_value != "multicast") {
				return invalid_url("unknown zenoh scouting: " + p_value);
			}
			p_url.m_options.emplace_back(p_key, p_value);
			return {};
		}

		// An option of the query: of every URL, or of its scheme
		Result<void> set_option(ParsedUrl& p_url, const std::string& p_key, const std::string& p_value) {
			if (p_key == "ns" || p_key == "namespace") {
				p_url.m_config.m_namespace = p_value;
				return {};
			}
			if (p_key == "codec") {
				p_url.m_config.m_codec = p_value;
				return {};
			}
			if (is_mqtt(p_url.m_scheme)) {
				return set_mqtt_option(p_url, p_key, p_value);
			}
			return p_url.m_scheme == "zenoh" ? set_zenoh_option(p_url, p_key, p_value)
											 : Result<void>(unknown_option(p_key));
		}

	} // namespace

	std::vector<std::string> schemes() {
		Registry& l_registry = registry();
		const std::lock_guard<std::mutex> l_lock(l_registry.m_mutex);
		return l_registry.m_order;
	}

	void register_scheme(const std::string& p_scheme, TransportMaker p_make) {
		Registry& l_registry = registry();
		const std::lock_guard<std::mutex> l_lock(l_registry.m_mutex);
		l_registry.add(p_scheme, std::move(p_make));
	}

	Result<ParsedUrl> parse_url(const std::string& p_url, TransportConfig p_config) {
		auto l_split = split_url(p_url);
		if (!l_split) {
			return l_split.error();
		}
		ParsedUrl& l_parsed = l_split.value().m_url;
		TransportConfig& l_config = l_parsed.m_config = std::move(p_config);
		if (const auto l_placed = place(l_split.value(), p_url); !l_placed) {
			return l_placed.error();
		}
		for (const auto& [l_key, l_value]: parse_query(l_split.value().m_query)) {
			if (const auto l_set = set_option(l_parsed, l_key, l_value); !l_set) {
				return l_set.error();
			}
		}
		// With certificates, the address of a zenoh URL is the encrypted one
		if (constexpr std::string_view l_clear = "tcp/"; l_parsed.m_scheme == "zenoh" &&
														 detail::has_certificates(l_config) &&
														 l_config.m_endpoint.starts_with(l_clear)) {
			l_config.m_endpoint.replace(0, l_clear.size(), "tls/");
		}
		if (l_parsed.m_scheme == "mqtt" && detail::has_certificates(l_config)) {
			return invalid_url("mqtt:// is in clear and uses no certificate: mqtts://");
		}
		if (!is_valid_namespace(l_config.m_namespace)) {
			return invalid_url("invalid namespace: " + l_config.m_namespace);
		}
		if (!make_codec(l_config.m_codec)) {
			return make_error(ErrorCategory::State, ErrorCode::UnsupportedCodec,
							  "unknown envelope codec: " + l_config.m_codec);
		}
		return std::move(l_parsed);
	}


	namespace {

		// The transport of a parsed URL, not open yet; the URL gives up its configuration
		Result<std::shared_ptr<Transport>> make_transport(ParsedUrl& p_url) {
			const TransportMaker l_make = maker_of(p_url.m_scheme);
			if (!l_make) {
				return make_error(ErrorCategory::State, ErrorCode::NotSupported, missing_transport(p_url.m_scheme));
			}
			return l_make(p_url, make_codec(p_url.m_config.m_codec));  // one codec per transport, so per namespace
		}

		// The transport of a parsed URL, open
		Result<std::shared_ptr<Transport>> open_parsed(ParsedUrl& p_url) {
			auto l_transport = make_transport(p_url);
			if (!l_transport) {
				return l_transport.error();
			}
			if (const auto l_result = l_transport.value()->open(); !l_result) {
				return l_result.error();
			}
			return l_transport;
		}

	} // namespace

	namespace {

		// Where the transport of a parsed URL meets the others: its endpoints (listened to or connected to), sorted, so
		// that the URL that listens on a point and the one that connects to it name the same point
		std::string meeting_point(const ParsedUrl& p_url) {
			std::vector<std::string> l_points;
			if (!p_url.m_config.m_endpoint.empty()) {
				l_points.push_back(p_url.m_config.m_endpoint);
			}
			for (const auto& [l_key, l_value]: p_url.m_options) {
				if (l_key == "listen" || l_key == "connect") {
					for (auto& l_point: split_list(l_value)) {
						l_points.push_back(std::move(l_point));
					}
				}
			}
			std::sort(l_points.begin(), l_points.end());
			l_points.erase(std::unique(l_points.begin(), l_points.end()), l_points.end());
			std::string l_text;
			for (const auto& l_point: l_points) {
				l_text += (l_text.empty() ? "" : ",") + l_point;
			}
			return l_text;
		}

		// The key a transport is shared by in the process: scheme, namespace, meeting point, then the options that change
		// the session, with their defaults
		std::string share_key(const ParsedUrl& p_url) {
			if (p_url.m_scheme == "loopback") {
				return "loopback " + p_url.m_config.m_namespace;  // no meeting point nor options
			}
			std::vector<std::string> l_options;
			for (const auto& [l_key, l_value]: p_url.m_options) {
				if (l_key != "listen" && l_key != "connect") {
					std::string& l_option = l_options.emplace_back(l_key);
					l_option.append("=").append(l_value);
				}
			}
			const auto l_has = [&](const std::string& p_key) {
				return std::any_of(l_options.begin(), l_options.end(),
								   [&](const std::string& p_option) { return p_option.starts_with(p_key + "="); });
			};
			if (is_mqtt(p_url.m_scheme) && !l_has("mqtt")) {
				l_options.emplace_back("mqtt=5");
			}
			if (p_url.m_scheme == "zenoh" && !l_has("mode")) {
				l_options.emplace_back("mode=peer");
			}
			std::sort(l_options.begin(), l_options.end());
			l_options.erase(std::unique(l_options.begin(), l_options.end()), l_options.end());
			std::string l_key = p_url.m_scheme + " " + p_url.m_config.m_namespace + " " + meeting_point(p_url);
			for (const auto& l_option: l_options) {
				l_key.append(" ").append(l_option);
			}
			return l_key;
		}

		// What a configuration changes in the one of a shared transport (what this transport uses), or nothing
		std::string conflict(const std::string& p_scheme, const TransportConfig& p_shared,
							 const TransportConfig& p_wanted) {
			if (p_shared.m_codec != p_wanted.m_codec) {
				return "the codec " + p_shared.m_codec;
			}
			if (!is_mqtt(p_scheme) && p_scheme != "zenoh") {
				return {};
			}
			if (is_mqtt(p_scheme) &&
				(p_shared.m_username != p_wanted.m_username || p_shared.m_password != p_wanted.m_password)) {
				return "other credentials";
			}
			if (p_shared.m_ca_file != p_wanted.m_ca_file ||
				p_shared.m_certificate_file != p_wanted.m_certificate_file ||
				p_shared.m_key_file != p_wanted.m_key_file || p_shared.m_verify_peer != p_wanted.m_verify_peer) {
				return "other TLS settings";
			}
			return {};
		}

		// The transport of a parsed URL that the process shares, opened by the first one that names it
		Result<std::shared_ptr<Transport>> open_shared(ParsedUrl& p_url) {
			// The environments of one process that name the same namespace and meeting point share one transport: one node
			// per process, and on the loopback, what lets them see each other. A reused one is already open; an entry dies
			// with the last environment that holds its transport.
			static std::mutex s_mutex;
			static std::map<std::string, std::weak_ptr<Transport>> s_shared;
			const std::lock_guard<std::mutex> l_lock(s_mutex);
			std::erase_if(s_shared, [](const auto& p_entry) { return p_entry.second.expired(); });
			const std::string l_key = share_key(p_url);
			if (const auto l_found = s_shared.find(l_key); l_found != s_shared.end()) {
				if (auto l_shared = l_found->second.lock()) {
					if (const std::string l_conflict = conflict(p_url.m_scheme, l_shared->config(), p_url.m_config);
						!l_conflict.empty()) {
						return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
										  "the " + p_url.m_scheme + " transport of namespace " +
											  p_url.m_config.m_namespace + " is already open in this process with " +
											  l_conflict);
					}
					if (const auto l_loopback = std::dynamic_pointer_cast<LoopbackTransport>(l_shared);
						l_loopback && p_url.m_config.m_machine) {
						l_loopback->join_machine();
					}
					return l_shared;
				}
			}
			auto l_transport = open_parsed(p_url);
			if (!l_transport) {
				return l_transport.error();
			}
			s_shared[l_key] = l_transport.value();
			return l_transport;
		}

	} // namespace

	Result<std::shared_ptr<Transport>> open(const std::string& p_url, TransportConfig p_config) {
		auto l_parsed = parse_url(p_url, std::move(p_config));
		if (!l_parsed) {
			return l_parsed.error();
		}
		// The container of ActressMAS names the connection: never shared
		return l_parsed.value().m_scheme == "actressmas" ? open_parsed(l_parsed.value())
														 : open_shared(l_parsed.value());
	}

	Result<std::shared_ptr<Transport>> open_loopback(TransportConfig p_config) {
		ParsedUrl l_url;
		l_url.m_scheme = "loopback";
		l_url.m_config = std::move(p_config);
		return open_shared(l_url);
	}

	Result<std::shared_ptr<Transport>> open_unshared(const std::string& p_url, TransportConfig p_config) {
		auto l_parsed = parse_url(p_url, std::move(p_config));
		if (!l_parsed) {
			return l_parsed.error();
		}
		return open_parsed(l_parsed.value());
	}

} // namespace cam::transport
