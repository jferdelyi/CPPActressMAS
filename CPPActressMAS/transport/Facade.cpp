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

#include "Facade.h"

#include <algorithm>
#include <map>
#include <mutex>

#include "codec/EnvelopeCodec.h"
#include "loopback/LoopbackTransport.h"
#if CAM_TRANSPORT_MQTT
#include "mqtt/MqttTransport.h"
#endif
#if CAM_TRANSPORT_ZENOH
#include "zenoh/ZenohTransport.h"
#endif

namespace cam::transport {

	namespace {

		Error invalid_url(const std::string& p_message) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, p_message);
		}

		// key=value pairs separated by '&'
		std::vector<std::pair<std::string, std::string>> parse_query(const std::string& p_query) {
			std::vector<std::pair<std::string, std::string>> l_pairs;
			std::size_t l_start = 0;
			while (l_start < p_query.size()) {
				const std::size_t l_amp = p_query.find('&', l_start);
				const std::string l_item = p_query.substr(l_start, l_amp == std::string::npos ? std::string::npos : l_amp - l_start);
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
				const std::string l_value = p_text.substr(l_start, l_comma == std::string::npos ? std::string::npos : l_comma - l_start);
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

		bool is_mqtt(const std::string& p_scheme) {
			return p_scheme == "mqtt" || p_scheme == "mqtts";
		}

		Result<std::shared_ptr<Transport>> make_loopback(ParsedUrl& p_url, std::shared_ptr<const EnvelopeCodec> p_codec) {
			LoopbackOptions l_options;
			l_options.m_machine = true;  // the environments of the other processes of the machine too
			return std::shared_ptr<Transport>(std::make_shared<LoopbackTransport>(std::move(p_url.m_config), std::move(l_options), std::move(p_codec)));
		}

#if CAM_TRANSPORT_MQTT
		Result<std::shared_ptr<Transport>> make_mqtt(ParsedUrl& p_url, std::shared_ptr<const EnvelopeCodec> p_codec) {
			MqttOptions l_options;
			for (const auto& [l_key, l_value]: p_url.m_options) {
				if (l_key == "mqtt") {
					l_options.m_mqtt5 = l_value != "3.1.1";
				}
			}
			return std::shared_ptr<Transport>(std::make_shared<MqttTransport>(std::move(p_url.m_config), l_options, std::move(p_codec)));
		}
#endif

#if CAM_TRANSPORT_ZENOH
		Result<std::shared_ptr<Transport>> make_zenoh(ParsedUrl& p_url, std::shared_ptr<const EnvelopeCodec> p_codec) {
			ZenohOptions l_options;
			if (!p_url.m_config.m_endpoint.empty()) {
				l_options.m_connect.push_back(p_url.m_config.m_endpoint);
			}
			for (const auto& [l_key, l_value]: p_url.m_options) {
				if (l_key == "mode") {
					l_options.m_mode = l_value;
				} else if (l_key == "scouting") {
					l_options.m_multicast_scouting = true;
				} else if (l_key == "listen") {
					for (auto& l_endpoint: split_list(l_value)) {
						l_options.m_listen.push_back(std::move(l_endpoint));
					}
				} else if (l_key == "connect") {
					for (auto& l_endpoint: split_list(l_value)) {
						l_options.m_connect.push_back(std::move(l_endpoint));
					}
				}
			}
			return std::shared_ptr<Transport>(std::make_shared<ZenohTransport>(std::move(p_url.m_config), std::move(l_options), std::move(p_codec)));
		}
#endif

		// The transports of the schemes: those compiled in the core, then those their library registers, in that order
		struct Registry {
			Registry() {
				add("loopback", make_loopback);
#if CAM_TRANSPORT_MQTT
				add("mqtt", make_mqtt);
				add("mqtts", make_mqtt);
#endif
#if CAM_TRANSPORT_ZENOH
				add("zenoh", make_zenoh);
#endif
			}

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
				return "this build has no MQTT transport (CAM_TRANSPORT_MQTT)";
			}
			if (p_scheme == "zenoh") {
				return "this build has no Zenoh transport (CAM_TRANSPORT_ZENOH)";
			}
			if (p_scheme == "actressmas") {
				return "no ActressMAS transport is enabled: call cam::transport::actressmas::enable()";
			}
			return "no transport is registered for the scheme " + p_scheme;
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
		const std::size_t l_separator = p_url.find("://");
		if (l_separator == std::string::npos || l_separator == 0) {
			return invalid_url("transport URL without scheme: " + p_url);
		}
		ParsedUrl l_parsed;
		l_parsed.m_scheme = p_url.substr(0, l_separator);
		std::string l_rest = p_url.substr(l_separator + 3);
		std::string l_query;
		if (const std::size_t l_question = l_rest.find('?'); l_question != std::string::npos) {
			l_query = l_rest.substr(l_question + 1);
			l_rest = l_rest.substr(0, l_question);
		}
		std::string l_path;
		if (const std::size_t l_slash = l_rest.find('/'); l_slash != std::string::npos) {
			l_path = l_rest.substr(l_slash + 1);
			l_rest = l_rest.substr(0, l_slash);
		}
		const std::string l_authority = l_rest;
		if (!l_authority.empty()) {
			l_parsed.m_host = l_authority;
			if (const std::size_t l_colon = l_authority.rfind(':'); l_colon != std::string::npos && l_authority.find(']') == std::string::npos) {
				l_parsed.m_host = l_authority.substr(0, l_colon);
				l_parsed.m_port = l_authority.substr(l_colon + 1);
			}
		}

		if (l_parsed.m_scheme == "loopback") {
			if (!l_authority.empty()) {
				p_config.m_namespace = l_authority;
			}
		} else if (is_mqtt(l_parsed.m_scheme)) {
			if (l_authority.empty()) {
				return invalid_url("mqtt URL without host: " + p_url);
			}
			if (l_parsed.m_port.empty()) {
				l_parsed.m_port = l_parsed.m_scheme == "mqtts" ? "8883" : "1883";
			}
			p_config.m_tls = l_parsed.m_scheme == "mqtts";
			p_config.m_endpoint = (p_config.m_tls ? "ssl://" : "tcp://") + l_parsed.m_host + ":" + l_parsed.m_port;
			if (!l_path.empty()) {
				p_config.m_namespace = l_path;
			}
		} else if (l_parsed.m_scheme == "zenoh") {
			if (!l_authority.empty()) {
				if (l_parsed.m_port.empty()) {
					l_parsed.m_port = "7447";
				}
				p_config.m_endpoint = "tcp/" + l_parsed.m_host + ":" + l_parsed.m_port;
			}
			if (!l_path.empty()) {
				p_config.m_namespace = l_path;
			}
		} else if (l_parsed.m_scheme == "actressmas") {
			// actressmas://host:port/<container>: the server of the C# (port 5000 as in its examples) and the name of
			// the container, the identity of the connection
			if (l_authority.empty()) {
				return invalid_url("actressmas URL without server: " + p_url);
			}
			if (l_path.empty()) {
				return invalid_url("actressmas URL without container name: " + p_url);
			}
			if (l_parsed.m_port.empty()) {
				l_parsed.m_port = "5000";
			}
			p_config.m_endpoint = l_parsed.m_host + ":" + l_parsed.m_port;
			l_parsed.m_options.emplace_back("container", l_path);
		} else if (maker_of(l_parsed.m_scheme)) {
			// A scheme its library registered: host:port is its endpoint, its path its namespace
			p_config.m_endpoint = l_authority;
			if (!l_path.empty()) {
				p_config.m_namespace = l_path;
			}
		} else {
			return make_error(ErrorCategory::State, ErrorCode::NotSupported, "unknown transport scheme: " + l_parsed.m_scheme);
		}

		for (const auto& [l_key, l_value]: parse_query(l_query)) {
			if (l_key == "ns" || l_key == "namespace") {
				p_config.m_namespace = l_value;
			} else if (l_key == "codec") {
				p_config.m_codec = l_value;
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "user") {
				p_config.m_username = l_value;
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "password") {
				p_config.m_password = l_value;
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "ca") {
				p_config.m_ca_file = l_value;
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "cert") {
				p_config.m_certificate_file = l_value;
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "key") {
				p_config.m_key_file = l_value;
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "verify") {
				p_config.m_verify_peer = l_value != "0" && l_value != "false";
			} else if (is_mqtt(l_parsed.m_scheme) && l_key == "mqtt") {
				if (l_value != "5" && l_value != "3.1.1") {
					return invalid_url("unknown MQTT version: " + l_value);
				}
				l_parsed.m_options.emplace_back(l_key, l_value);
			} else if (l_parsed.m_scheme == "zenoh" && (l_key == "mode" || l_key == "listen" || l_key == "connect" || l_key == "scouting")) {
				if (l_key == "mode" && l_value != "peer" && l_value != "client") {
					return invalid_url("unknown zenoh mode: " + l_value);
				}
				if (l_key == "scouting" && l_value != "multicast") {
					return invalid_url("unknown zenoh scouting: " + l_value);
				}
				l_parsed.m_options.emplace_back(l_key, l_value);
			} else {
				return invalid_url("unknown transport option: " + l_key);
			}
		}
		if (!is_valid_namespace(p_config.m_namespace)) {
			return invalid_url("invalid namespace: " + p_config.m_namespace);
		}
		if (!make_codec(p_config.m_codec)) {
			return make_error(ErrorCategory::State, ErrorCode::UnsupportedCodec, "unknown envelope codec: " + p_config.m_codec);
		}
		l_parsed.m_config = std::move(p_config);
		return l_parsed;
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
			std::vector<std::string> l_options;
			for (const auto& [l_key, l_value]: p_url.m_options) {
				if (l_key != "listen" && l_key != "connect") {
					l_options.push_back(l_key + "=" + l_value);
				}
			}
			const auto l_has = [&](const std::string& p_key) {
				return std::any_of(l_options.begin(), l_options.end(), [&](const std::string& p_option) { return p_option.starts_with(p_key + "="); });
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
				l_key += " " + l_option;
			}
			return l_key;
		}

		// What a configuration changes in the one of a shared transport (what this transport uses), or nothing
		std::string conflict(const std::string& p_scheme, const TransportConfig& p_shared, const TransportConfig& p_wanted) {
			if (p_shared.m_codec != p_wanted.m_codec) {
				return "the codec " + p_shared.m_codec;
			}
			if (!is_mqtt(p_scheme)) {
				return {};
			}
			if (p_shared.m_username != p_wanted.m_username || p_shared.m_password != p_wanted.m_password) {
				return "other credentials";
			}
			if (p_shared.m_ca_file != p_wanted.m_ca_file || p_shared.m_certificate_file != p_wanted.m_certificate_file ||
				p_shared.m_key_file != p_wanted.m_key_file || p_shared.m_verify_peer != p_wanted.m_verify_peer) {
				return "other TLS settings";
			}
			return {};
		}

	} // namespace

	Result<std::shared_ptr<Transport>> open(const std::string& p_url, TransportConfig p_config) {
		auto l_parsed = parse_url(p_url, std::move(p_config));
		if (!l_parsed) {
			return l_parsed.error();
		}
		ParsedUrl& l_url = l_parsed.value();
		if (l_url.m_scheme == "actressmas") {
			return open_parsed(l_url);  // the container names the connection: never shared
		}
		// The environments of one process that name the same namespace and meeting point share one transport: one node
		// per process, and on the loopback, what lets them see each other. A reused one is already open; an entry dies
		// with the last environment that holds its transport.
		static std::mutex s_mutex;
		static std::map<std::string, std::weak_ptr<Transport>> s_shared;
		const std::lock_guard<std::mutex> l_lock(s_mutex);
		std::erase_if(s_shared, [](const auto& p_entry) { return p_entry.second.expired(); });
		const std::string l_key = share_key(l_url);
		if (const auto l_found = s_shared.find(l_key); l_found != s_shared.end()) {
			if (auto l_shared = l_found->second.lock()) {
				if (const std::string l_conflict = conflict(l_url.m_scheme, l_shared->config(), l_url.m_config); !l_conflict.empty()) {
					return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
									  "the " + l_url.m_scheme + " transport of namespace " + l_url.m_config.m_namespace +
									  " is already open in this process with " + l_conflict);
				}
				return l_shared;
			}
		}
		auto l_transport = open_parsed(l_url);
		if (!l_transport) {
			return l_transport.error();
		}
		s_shared[l_key] = l_transport.value();
		return l_transport;
	}

	Result<std::shared_ptr<Transport>> open_unshared(const std::string& p_url, TransportConfig p_config) {
		auto l_parsed = parse_url(p_url, std::move(p_config));
		if (!l_parsed) {
			return l_parsed.error();
		}
		return open_parsed(l_parsed.value());
	}

} // namespace cam::transport
