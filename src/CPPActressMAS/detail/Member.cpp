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
#include <CPPActressMAS/detail/Member.h>

#include <algorithm>
#include <stdexcept>

#include <CPPActressMAS/detail/Admin.h>
#include <CPPActressMAS/detail/TestHooks.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/util/Clock.h>
#include <CPPActressMAS/util/Identifier.h>

namespace {

	using cam::ErrorCategory;
	using cam::ErrorCode;
	using cam::make_error;

	// The name of the sender of a message sent from outside the agents: unknown
	const std::string s_no_name;

	// The port of the meeting point of a network: its own, or the one of its protocol.
	std::string port_of(const cam::NetworkConfig& p_network) {
		if (p_network.m_port != 0) {
			return std::to_string(p_network.m_port);
		}
		switch (p_network.m_protocol) {
			case cam::Protocol::Zenoh: return "7447";
			case cam::Protocol::Mqtt: return "1883";
			case cam::Protocol::Mqtts: return "8883";
			case cam::Protocol::ActressMas: return "5000";
			case cam::Protocol::None:
			case cam::Protocol::Loopback:
			default: return {};
		}
	}

	// The counters of two endpoints of a member, added
	void add(cam::Statistics& p_total, const cam::Statistics& p_part) {
		static_assert(sizeof(cam::Statistics) == 16 * sizeof(std::uint64_t), "a counter is not added below");
		p_total.m_sent += p_part.m_sent;
		p_total.m_received += p_part.m_received;
		p_total.m_delivered += p_part.m_delivered;
		p_total.m_duplicates += p_part.m_duplicates;
		p_total.m_out_of_order += p_part.m_out_of_order;
		p_total.m_lost += p_part.m_lost;
		p_total.m_rejected += p_part.m_rejected;
		p_total.m_echo += p_part.m_echo;
		p_total.m_inbox_overflow += p_part.m_inbox_overflow;
		p_total.m_outbox_overflow += p_part.m_outbox_overflow;
		p_total.m_forwarded += p_part.m_forwarded;
		p_total.m_stale_control += p_part.m_stale_control;
		p_total.m_unknown_destination += p_part.m_unknown_destination;
		p_total.m_migrations_completed += p_part.m_migrations_completed;
		p_total.m_migrations_failed += p_part.m_migrations_failed;
		p_total.m_migrations_unconfirmed += p_part.m_migrations_unconfirmed;
	}

	// The wire name of a codec.
	std::string name_of(const cam::Codec p_codec) {
		switch (p_codec) {
			case cam::Codec::Compact: return "compact";
			case cam::Codec::Json: return "json";
			case cam::Codec::Protobuf:
			default: return "protobuf";
		}
	}

	// Why a container of ActressMAS in C# answers no request
	cam::Error only_messages() {
		return cam::make_error(cam::ErrorCategory::Routing, cam::ErrorCode::NotSupported,
							   "a container of ActressMAS only exchanges messages between agents");
	}

	// What a sender publishes through the loopback and the network alike: its presence, its directory, and its messages
	// of network scope (by name, by fragment, broadcast). A message by id and the steps of a migration take one path.
	bool sent_on_both_paths(const cam::transport::Envelope& p_envelope) {
		switch (p_envelope.m_kind) {
			case cam::transport::EnvelopeKind::Presence:
			case cam::transport::EnvelopeKind::Directory: return true;
			case cam::transport::EnvelopeKind::Message:
				return p_envelope.m_target_kind != cam::transport::TargetKind::Id;
			default: return false;
		}
	}
} // namespace

cam::Member::Member(MemberHost& p_host, std::shared_mutex& p_guard, NetworkConfig p_network,
					EndpointConfig p_endpoint_config, PresenceKind p_kind) :
		m_host(p_host),
		m_id(generate_uuid()),
		m_kind(p_kind),
		m_guard(p_guard),
		m_network(std::move(p_network)),
		m_connect_on_start(m_network.m_protocol != Protocol::None),
		m_endpoint_config(std::move(p_endpoint_config)) {
	if (!transport::is_valid_namespace(m_network.m_namespace)) {
		throw std::invalid_argument("invalid namespace \"" + m_network.m_namespace + "\": [a-z0-9-]{1,32}");
	}
}

//###############################################################
//	Joining the namespace
//###############################################################

cam::Result<void> cam::Member::connect() {
	if (m_network.m_protocol != Protocol::None) {
		return connect_network();
	}
	return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
					  "nothing to connect to: give a network protocol");
}

cam::Result<void> cam::Member::connect(std::shared_ptr<transport::Transport> p_transport, EndpointConfig p_config) {
	if (m_endpoint && !m_implicit_loopback) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "environment already connected");
	}
	// One namespace per environment: the one of its network
	if (p_transport && p_transport->config().m_namespace != m_network.m_namespace) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
						  "transport of namespace " + p_transport->config().m_namespace +
							  " for an environment of namespace " + m_network.m_namespace);
	}
	return attach_transport(std::move(p_transport), std::move(p_config));
}

cam::Result<void> cam::Member::set_network(NetworkConfig p_network) {
	if (!transport::is_valid_namespace(p_network.m_namespace)) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
						  "invalid namespace " + p_network.m_namespace);
	}
	// Joined, even if the connection is lost
	if (m_endpoint && !m_implicit_loopback) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "environment connected: disconnect first");
	}
	// On the loopback joined without configuration (no connect), a new namespace takes the environment there at once
	const bool l_moves = m_implicit_loopback && p_network.m_namespace != m_network.m_namespace;
	m_network = std::move(p_network);
	m_connect_on_start = m_network.m_protocol != Protocol::None;
	if (l_moves) {
		(void) detach_endpoint();
		join_loopback();
	}
	return {};
}

cam::Result<void> cam::Member::connect_network() {
	if (m_endpoint && !m_implicit_loopback) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "environment already connected");
	}
	auto l_transport = open_network();
	if (!l_transport) {
		return l_transport.error();
	}
	if (const auto l_result = attach_transport(std::move(l_transport.value()), m_endpoint_config); !l_result) {
		return l_result;
	}
	// A network transport keeps the environments of the process on the loopback of its namespace (not one given by a
	// factory of this environment, nor ActressMAS, whose server must see the traffic)
	const bool l_network = m_network.m_protocol == Protocol::Zenoh || m_network.m_protocol == Protocol::Mqtt ||
						   m_network.m_protocol == Protocol::Mqtts;
	if (l_network && !m_transport_factory) {
		join_loopback_beside(m_network.m_namespace, m_endpoint_config);
	}
	return {};
}

cam::Result<std::shared_ptr<cam::transport::Transport>> cam::Member::open_network() const {
	const std::string l_meeting_point = m_network.m_host + ":" + port_of(m_network);
	// Certificates given to a protocol that does not use them: refused, rather than left in clear
	if (transport::detail::has_certificates(transport_config()) && m_network.m_protocol != Protocol::Zenoh &&
		m_network.m_protocol != Protocol::Mqtts) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
						  "only Protocol::Zenoh and Protocol::Mqtts take certificates");
	}
	switch (m_network.m_protocol) {
		case Protocol::Loopback: return open_transport("loopback://");
		case Protocol::Zenoh: return open_zenoh(l_meeting_point);
		case Protocol::Mqtt:
		case Protocol::Mqtts:
			return open_transport(std::string(m_network.m_protocol == Protocol::Mqtts ? "mqtts://" : "mqtt://") +
								  l_meeting_point +
								  (m_network.m_mqtt_version == MqttVersion::V3_1_1 ? "?mqtt=3.1.1" : ""));
		case Protocol::ActressMas:
			if (m_network.m_container.empty()) {
				return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
								  "an ActressMAS network needs the name of its container");
			}
			return open_transport("actressmas://" + l_meeting_point + "/" + m_network.m_container);
		case Protocol::None:
		default: break;
	}
	return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
					  "nothing to connect to: give a network protocol");
}

cam::Result<std::shared_ptr<cam::transport::Transport>>
cam::Member::open_zenoh(const std::string& p_meeting_point) const {
	// Listen on the meeting point when this environment can (the first one of the machine), connect there when the port
	// is taken; a transport of the process already there is shared at the first attempt
	const std::string l_scheme = transport::detail::has_certificates(transport_config()) ? "tls/" : "tcp/";
	auto l_transport = open_transport("zenoh://?listen=" + l_scheme + p_meeting_point);
	if (l_transport || l_transport.error().m_category != ErrorCategory::Transport) {
		return l_transport;
	}
	l_transport = open_transport("zenoh://" + p_meeting_point);
	if (!l_transport) {
		Error l_error = l_transport.error();
		l_error.m_message += " (listening on " + p_meeting_point + " failed too)";
		return l_error;
	}
	return l_transport;
}

cam::Result<std::shared_ptr<cam::transport::Transport>> cam::Member::open_transport(const std::string& p_url) const {
	transport::TransportConfig l_config = transport_config();
	return m_transport_factory ? m_transport_factory(p_url, std::move(l_config))
							   : transport::open(p_url, std::move(l_config));
}

cam::transport::TransportConfig cam::Member::transport_config() const {
	transport::TransportConfig l_config;
	l_config.m_namespace = m_network.m_namespace;
	l_config.m_codec = name_of(m_network.m_codec);
	l_config.m_username = m_network.m_username;
	l_config.m_password = m_network.m_password;
	l_config.m_ca_file = m_network.m_ca_file;
	l_config.m_certificate_file = m_network.m_certificate_file;
	l_config.m_key_file = m_network.m_key_file;
	l_config.m_verify_peer = m_network.m_verify_peer;
	return l_config;
}

cam::Result<void> cam::Member::attach_transport(std::shared_ptr<transport::Transport> p_transport,
												EndpointConfig p_config, const bool p_implicit) {
	if (m_endpoint && !m_implicit_loopback) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "environment already connected");
	}
	if (!p_transport) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "null transport");
	}
	// An explicit connection replaces the loopback joined without configuration, which comes back if it fails
	const bool l_was_implicit = m_implicit_loopback;
	if (l_was_implicit) {
		(void) detach_endpoint();
	}
	auto l_endpoint = std::make_unique<transport::Endpoint>(m_id, std::move(p_config));
	l_endpoint->set_wake([this] { wake(); });
	if (const auto l_result = l_endpoint->attach(std::move(p_transport)); !l_result) {
		if (l_was_implicit) {
			join_loopback();
		}
		return l_result;
	}
	{
		// Under the exclusive lock: a send from another thread reads the endpoint under the shared one
		const std::unique_lock<std::shared_mutex> l_lock(m_guard);
		m_endpoint = std::move(l_endpoint);
		m_implicit_loopback = p_implicit;
	}
	m_connect_on_start = false;
	announce_presence(*m_endpoint, true);
	flush_outbox();
	// Retained presences delivered by the transport at attach: known right away.
	for (auto& l_envelope: m_endpoint->drain()) {
		apply_incoming(std::move(l_envelope), *m_endpoint);
	}
	return {};
}

cam::Result<void> cam::Member::disconnect() {
	// Never reconnected by start() after an explicit disconnect, nor joined to the loopback of the process
	m_connect_on_start = false;
	m_join_loopback_on_start = false;
	if (!m_endpoint) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "environment not connected");
	}
	if (m_implicit_loopback) {
		(void) detach_endpoint();
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "environment not connected");
	}
	return detach_endpoint();
}

void cam::Member::join_loopback() {
	// Without a protocol the environments of the process reach each other through the loopback of their namespace; one
	// that cannot join (namespace taken with another codec) stays alone, as offline, and reports why
	transport::TransportConfig l_config;
	l_config.m_namespace = m_network.m_namespace;
	l_config.m_machine = false;
	auto l_transport = transport::open_loopback(std::move(l_config));
	if (!l_transport) {
		m_host.on_delivery_failure(l_transport.error());
		return;
	}
	const auto l_attached = attach_transport(std::move(l_transport.value()), m_endpoint_config, true);
	if (!l_attached) {
		m_host.on_delivery_failure(l_attached.error());
	}
}

void cam::Member::join_loopback_beside(const std::string& p_namespace, const EndpointConfig& p_config) {
	// With the codec of the network; a loopback of the namespace opened with another one refuses it, and the member
	// keeps its network transport alone, which it reports
	transport::TransportConfig l_config;
	l_config.m_namespace = p_namespace;
	l_config.m_codec = name_of(m_network.m_codec);
	auto l_transport = transport::open_loopback(std::move(l_config));
	if (!l_transport) {
		m_host.on_delivery_failure(l_transport.error());
		return;
	}
	auto l_endpoint = std::make_unique<transport::Endpoint>(m_id, p_config);
	l_endpoint->set_wake([this] { wake(); });
	if (const auto l_attached = l_endpoint->attach(std::move(l_transport.value())); !l_attached) {
		m_host.on_delivery_failure(l_attached.error());
		return;
	}
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_guard);
		m_loopback_endpoint = std::move(l_endpoint);
	}
	announce_presence(*m_loopback_endpoint, true);
	flush_outbox();
	for (auto& l_envelope: m_loopback_endpoint->drain()) {
		apply_incoming(std::move(l_envelope), *m_loopback_endpoint);
	}
}

cam::Result<void> cam::Member::detach_endpoint() {
	// What cannot survive the transport ends first (the migrations of an environment)
	m_host.before_detach();
	announce_presence(false);
	flush_outbox();
	if (m_loopback_endpoint) {
		(void) m_loopback_endpoint->detach();
	}
	const auto l_result = m_endpoint->detach();
	// Taken under the exclusive lock (a send from another thread reads them under the shared one), destroyed after it
	std::unique_ptr<transport::Endpoint> l_loopback_gone;
	std::unique_ptr<transport::Endpoint> l_gone;
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_guard);
		l_loopback_gone = std::move(m_loopback_endpoint);
		l_gone = std::move(m_endpoint);
		m_implicit_loopback = false;
	}
	return l_result;
}

bool cam::Member::is_connected() const {
	// Under the shared lock: start() may connect on another thread, changing the endpoint under the exclusive one
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	return m_endpoint != nullptr && !m_implicit_loopback && m_endpoint->transport() &&
		   m_endpoint->transport()->is_connected();
}

std::vector<cam::EnvironmentInfo> cam::Member::environments() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	if (!m_endpoint) {
		return {};
	}
	// The environments of the process first, then those of the network that are not among them
	auto l_environments = m_loopback_endpoint ? m_loopback_endpoint->environments() : m_endpoint->environments();
	if (m_loopback_endpoint) {
		for (auto& l_remote: m_endpoint->environments()) {
			const bool l_local =
				std::any_of(l_environments.begin(), l_environments.end(),
							[&l_remote](const EnvironmentInfo& p_info) { return p_info.m_id == l_remote.m_id; });
			if (!l_local) {
				l_environments.push_back(std::move(l_remote));
			}
		}
	}
	// A client is reached by the replies and its adapters, never listed: it has no agent, no turn, no channel
	std::erase_if(l_environments, [](const EnvironmentInfo& p_info) { return p_info.m_kind == PresenceKind::Client; });
	return l_environments;
}

std::optional<std::string> cam::Member::find_environment(const std::string& p_name) const {
	for (auto& l_environment: environments()) {
		if (l_environment.m_online && l_environment.m_name == p_name) {
			return std::move(l_environment.m_id);
		}
	}
	return std::nullopt;
}

std::optional<std::string> cam::Member::wait_for_environment(const std::string& p_name,
															 const std::chrono::milliseconds p_timeout) const {
	const auto l_deadline = std::chrono::steady_clock::now() + p_timeout;
	while (true) {
		// Counted before the search: who comes in meanwhile is searched again
		std::uint64_t l_joins = 0;
		{
			const std::lock_guard<std::mutex> l_lock(m_joins_mutex);
			l_joins = m_joins;
		}
		if (auto l_found = find_environment(p_name)) {
			return l_found;
		}
		std::unique_lock<std::mutex> l_lock(m_joins_mutex);
		if (!m_joins_condition.wait_until(l_lock, l_deadline, [this, l_joins] { return m_joins != l_joins; })) {
			return std::nullopt;
		}
	}
}

cam::Statistics cam::Member::statistics() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	if (!m_endpoint || m_implicit_loopback) {
		return {};
	}
	Statistics l_statistics = m_endpoint->statistics();
	if (m_loopback_endpoint) {
		add(l_statistics, m_loopback_endpoint->statistics());
	}
	return l_statistics;
}

bool cam::Member::announces_agents() const {
	return m_endpoint && (!m_implicit_loopback || !m_endpoint->is_alone());
}

bool cam::Member::is_offline() const {
	return !m_endpoint || (m_implicit_loopback && m_endpoint->is_alone());
}

void cam::Member::flush_outbox() {
	if (m_loopback_endpoint) {
		for (const auto& l_error: m_loopback_endpoint->flush_outbox()) {
			m_host.on_delivery_failure(l_error);
		}
	}
	for (const auto& l_error: m_endpoint->flush_outbox()) {
		m_host.on_delivery_failure(l_error);
	}
}

cam::transport::Endpoint& cam::Member::endpoint_for(const std::string& p_environment_id) const {
	if (m_loopback_endpoint && m_loopback_endpoint->knows_environment(p_environment_id)) {
		return *m_loopback_endpoint;
	}
	return *m_endpoint;
}

bool cam::Member::is_full_environment(const std::string& p_environment_id) const {
	const std::shared_ptr<transport::Transport>& l_transport = endpoint_for(p_environment_id).transport();
	return !l_transport || l_transport->capabilities().m_full_environments;
}

bool cam::Member::knows_environment(const std::string& p_environment_id) const {
	return (m_loopback_endpoint && m_loopback_endpoint->knows_environment(p_environment_id)) ||
		   (m_endpoint && m_endpoint->knows_environment(p_environment_id));
}

bool cam::Member::is_client(const std::string& p_member_id) const {
	for (const transport::Endpoint* l_endpoint: {m_loopback_endpoint.get(), m_endpoint.get()}) {
		if (const auto l_kind = l_endpoint ? l_endpoint->kind_of(p_member_id) : std::nullopt; l_kind) {
			return *l_kind == PresenceKind::Client;
		}
	}
	return false;
}

void cam::Member::announce_presence(const bool p_online) {
	if (m_loopback_endpoint) {
		announce_presence(*m_loopback_endpoint, p_online);
	}
	announce_presence(*m_endpoint, p_online);
}

void cam::Member::announce_presence(transport::Endpoint& p_endpoint, const bool p_online) {
	transport::Presence l_presence;
	l_presence.m_node_id = p_endpoint.transport()->node_id();
	l_presence.m_environment_id = m_id;
	l_presence.m_environment_name = p_endpoint.name();
	l_presence.m_namespace = p_endpoint.ns();
	l_presence.m_online = p_online;
	l_presence.m_timestamp_ms = now_ms();
	l_presence.m_kind = m_kind;
	if (p_online) {
		m_host.list_present_agents(l_presence.m_agents);
		// The adapters, reachable as agents
		const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_slot: m_adapters) {
			l_presence.m_agents.emplace_back(l_slot->m_id.str(), l_slot->m_name);
		}
	}
	transport::Envelope l_envelope = p_endpoint.make_envelope(transport::EnvelopeKind::Presence);
	l_envelope.m_payload = std::move(l_presence);
	const auto l_presence_address = p_endpoint.address(transport::AddressKind::EnvPresence, m_id);
	if (const auto l_result = p_endpoint.enqueue(l_presence_address, std::move(l_envelope)); !l_result) {
		m_host.on_delivery_failure(l_result.error());
	}
}

void cam::Member::announce_agent(const transport::DirectoryEventKind p_event, const AgentId& p_agent_id,
								 const std::string& p_agent_name) {
	transport::DirectoryEvent l_event;
	l_event.m_event = p_event;
	l_event.m_agent_id = p_agent_id.str();
	l_event.m_agent_name = p_agent_name;
	l_event.m_environment_id = m_id;
	publish_directory(l_event);
}

void cam::Member::publish_directory(const transport::DirectoryEvent& p_event) {
	for (transport::Endpoint* l_endpoint: {m_loopback_endpoint.get(), m_endpoint.get()}) {
		if (!l_endpoint) {
			continue;
		}
		transport::Envelope l_envelope = l_endpoint->make_envelope(transport::EnvelopeKind::Directory);
		l_envelope.m_payload = p_event;
		const auto l_presence_address = l_endpoint->address(transport::AddressKind::EnvPresence, m_id);
		if (const auto l_result = l_endpoint->enqueue(l_presence_address, std::move(l_envelope)); !l_result) {
			m_host.on_delivery_failure(l_result.error());
		}
	}
}

void cam::Member::apply_incoming() {
	for (const auto l_event: m_endpoint->take_events()) {
		if (l_event == TransportEvent::Reconnected) {
			// The broker may have lost the retained presences: announce this member again.
			announce_presence(*m_endpoint, true);
		}
		m_host.on_transport_event(l_event);
	}
	// The loopback beside a network transport first: an environment of the process known there sends nothing through
	// the network that it did not already deliver in memory, so its network copies are dropped
	if (m_loopback_endpoint) {
		(void) m_loopback_endpoint->take_events();  // the events of the network transport only reach the hook
		for (auto& l_envelope: m_loopback_endpoint->drain()) {
			apply_incoming(std::move(l_envelope), *m_loopback_endpoint);
		}
	}
	for (auto& l_envelope: m_endpoint->drain()) {
		// A sender known on the loopback also sent there its presence, its directory and its messages of network scope
		// (name, fragment, broadcast): their network copies are dropped. A message by id and a migration take one path,
		// the one their sender knew: between two processes of a machine, it may know the receiver only through the
		// network while the receiver knows it through the loopback, so they are kept whichever path brings them.
		if (m_loopback_endpoint && sent_on_both_paths(l_envelope) &&
			m_loopback_endpoint->knows_environment(l_envelope.m_sender_environment)) {
			continue;
		}
		apply_incoming(std::move(l_envelope), *m_endpoint);
	}
}

void cam::Member::apply_presence(const transport::Presence& p_presence, transport::Endpoint& p_from) {
	// The hooks follow the environment, not one path to it: it joins when a first path knows it and leaves when
	// no path knows it any more (the loopback of the machine and a network may both reach another process)
	if (p_presence.m_environment_id == p_presence.m_node_id) {
		// Presence of a node (a transport instance): its death takes every environment it hosted.
		if (!p_presence.m_online) {
			for (const auto& l_lost: p_from.purge_node(p_presence.m_node_id)) {
				if (!knows_environment(l_lost.m_id) && l_lost.m_kind == PresenceKind::Environment) {
					m_host.on_environment_left(l_lost);
				}
			}
		}
		return;
	}
	const bool l_known_here = p_from.knows_environment(p_presence.m_environment_id);
	const bool l_known = knows_environment(p_presence.m_environment_id);
	p_from.update_environment(p_presence);
	const bool l_known_now = knows_environment(p_presence.m_environment_id);
	if (l_known_now) {
		{
			const std::lock_guard<std::mutex> l_lock(m_joins_mutex);
			m_joins++;
		}
		m_joins_condition.notify_all();
	}
	if (p_presence.m_online && !l_known_here) {
		// A newcomer on this path may hold a stale picture of this member: answer with a fresh presence.
		announce_presence(p_from, true);
	}
	// The hooks follow the environments only: a client joins and leaves without them
	if (l_known_now && !l_known && p_presence.m_kind == PresenceKind::Environment) {
		EnvironmentInfo l_info;
		l_info.m_id = p_presence.m_environment_id;
		l_info.m_name = p_presence.m_environment_name;
		l_info.m_node = p_presence.m_node_id;
		l_info.m_online = true;
		l_info.m_last_seen = std::chrono::steady_clock::now();
		m_host.on_environment_joined(l_info);
	} else if (l_known && !l_known_now) {
		// What the endpoint knows of it: an offline presence made by a transport carries no name nor kind
		for (const auto& l_info: p_from.environments()) {
			if (l_info.m_id == p_presence.m_environment_id) {
				if (l_info.m_kind == PresenceKind::Environment) {
					m_host.on_environment_left(l_info);
				}
				break;
			}
		}
	}
}

void cam::Member::apply_directory(const transport::DirectoryEvent& p_event, transport::Endpoint& p_from) {
	switch (p_event.m_event) {
		case transport::DirectoryEventKind::AgentAdded:
		case transport::DirectoryEventKind::AgentMoved:
			p_from.set_agent_location(p_event.m_agent_id, p_event.m_environment_id);
			break;
		case transport::DirectoryEventKind::AgentRemoved:
		default:
			if (const auto l_host = p_from.locate_agent(p_event.m_agent_id);
				l_host && *l_host == p_event.m_environment_id) {
				p_from.remove_agent(p_event.m_agent_id);
			}
			break;
	}
}

void cam::Member::apply_incoming(transport::Envelope&& p_envelope, transport::Endpoint& p_from) {
	using transport::EnvelopeKind;

	switch (p_envelope.m_kind) {
		case EnvelopeKind::Presence: {
			const auto* l_presence = std::get_if<transport::Presence>(&p_envelope.m_payload);
			if (!l_presence) {
				m_endpoint->count_rejected();
				break;
			}
			apply_presence(*l_presence, p_from);
			break;
		}
		case EnvelopeKind::Directory: {
			const auto* l_event = std::get_if<transport::DirectoryEvent>(&p_envelope.m_payload);
			if (!l_event) {
				m_endpoint->count_rejected();
				break;
			}
			apply_directory(*l_event, p_from);
			break;
		}
		case EnvelopeKind::Message:
		case EnvelopeKind::AgentOffer:
		case EnvelopeKind::AgentAccept:
		case EnvelopeKind::AgentReject:
		case EnvelopeKind::AgentCommit:
		case EnvelopeKind::AgentAbort:
		case EnvelopeKind::AgentCommitted: m_host.apply_envelope(std::move(p_envelope), p_from); break;
		default:
			// Queries and replies belong to transports with request/reply.
			m_endpoint->count_rejected();
			break;
	}
}

//###############################################################
//	Sends and requests
//###############################################################

cam::Result<void> cam::Member::send(const AgentId& p_sender_id, const std::string& p_sender_name,
									const AgentId& p_receiver_id, MessageContent& p_content,
									const SendOptions& p_options) const {
	// An adapter of this member takes it at the turn boundary
	if (deliver_to_adapter(p_sender_id, p_sender_name, p_receiver_id, p_content, origin_of(p_options))) {
		return {};
	}
	// A reply to a request from outside the agents made here (ask)
	if (reply_to_ask(p_sender_id, p_sender_name, p_receiver_id, p_content, origin_of(p_options))) {
		return {};
	}
	if (!m_endpoint) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "unknown agent " + p_receiver_id.str());
	}
	// An agent of another environment of the process is reached through the loopback, the others through the network
	if (m_loopback_endpoint) {
		if (const auto l_local_host = m_loopback_endpoint->locate_agent(p_receiver_id.str()); l_local_host) {
			if (is_client(*l_local_host)) {
				m_correspondents.note(p_sender_id, detail::Correspondents::By::Id, p_receiver_id.str());
			}
			return enqueue_content(*m_loopback_endpoint,
								   m_loopback_endpoint->address(transport::AddressKind::EnvIn, *l_local_host),
								   transport::TargetKind::Id, p_receiver_id.str(), {}, false, p_sender_id.str(),
								   p_sender_name, p_content, p_options);
		}
	}
	const auto l_host = m_endpoint->locate_agent(p_receiver_id.str());
	if (!l_host) {
		// Not an agent of the directory: the reply address of a request from outside, reached where it came from
		if (const auto l_route = reply_route(p_receiver_id); l_route) {
			transport::Endpoint& l_endpoint = endpoint_for(l_route->m_environment);
			// Who made a request learns nothing of the agent that answers, nor does a client whose request an agent that
			// moved here brought with it; an agent of another environment that asked a question reads who answers it
			const bool l_signed =
				(l_route->m_is_request || is_client(l_route->m_environment)) && is_hidden(p_sender_id);
			return enqueue_content(l_endpoint,
								   l_endpoint.address(transport::AddressKind::EnvIn, l_route->m_environment),
								   transport::TargetKind::Id, p_receiver_id.str(), {}, false,
								   l_signed ? ENVIRONMENT_SENDER : p_sender_id.str(),
								   l_signed ? environment_name({}) : p_sender_name, p_content, p_options);
		}
		m_endpoint->count_unknown_destination();
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "no environment hosts agent " + p_receiver_id.str());
	}
	if (is_client(*l_host)) {
		m_correspondents.note(p_sender_id, detail::Correspondents::By::Id, p_receiver_id.str());
	}
	// An agent in C# replies to the name it reads: the address of a question is written there, in place of the name of the
	// agent that asks, for the reply to find it
	const bool l_by_address = !is_full_environment(*l_host) && m_host.is_question(p_sender_id);
	return enqueue_content(*m_endpoint, m_endpoint->address(transport::AddressKind::EnvIn, *l_host),
						   transport::TargetKind::Id, p_receiver_id.str(), {}, false, p_sender_id.str(),
						   l_by_address ? s_no_name : p_sender_name, p_content, p_options);
}

cam::Result<void> cam::Member::send_to_network(const transport::TargetKind p_target_kind,
											   const std::string& p_receiver_name, const bool p_first_only,
											   const AgentId& p_sender_id, const std::string& p_sender_name,
											   const MessageContent& p_content, const SendOptions& p_options) const {
	if (is_offline()) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "network scope asked while offline");
	}
	// An adapter of a client may be among the receivers: it may then write back
	if (p_target_kind == transport::TargetKind::Name) {
		m_correspondents.note(p_sender_id, detail::Correspondents::By::Name, p_receiver_name);
	} else if (p_target_kind == transport::TargetKind::Fragment) {
		m_correspondents.note(p_sender_id, detail::Correspondents::By::Fragment, p_receiver_name);
	}
	// The environments of the process through the loopback, the others through the network
	if (m_loopback_endpoint) {
		if (const auto l_result = enqueue_content(
				*m_loopback_endpoint, m_loopback_endpoint->address(transport::AddressKind::AllIn), p_target_kind, {},
				p_receiver_name, p_first_only, p_sender_id.str(), p_sender_name, p_content, p_options);
			!l_result) {
			return l_result;
		}
	}
	return enqueue_content(*m_endpoint, m_endpoint->address(transport::AddressKind::AllIn), p_target_kind, {},
						   p_receiver_name, p_first_only, p_sender_id.str(), p_sender_name, p_content, p_options);
}

cam::FutureReply cam::Member::ask_environment(const std::string& p_environment_id, json p_request,
											  const std::chrono::milliseconds p_timeout,
											  const SendOptions& p_options) const {
	auto [l_address, l_reply] = open_ask(p_timeout);
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	if (p_environment_id == m_id) {
		fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget,
									   "this environment: read it through its own functions"));
		return std::move(l_reply);
	}
	// A client has no channel: asked as an unknown environment
	if (!m_endpoint || !knows_environment(p_environment_id) || is_client(p_environment_id)) {
		fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
									   "unknown environment " + p_environment_id));
		return std::move(l_reply);
	}
	if (!is_full_environment(p_environment_id)) {
		fail_ask(l_address, only_messages());
		return std::move(l_reply);
	}
	transport::Endpoint& l_endpoint = endpoint_for(p_environment_id);
	const MessageContent l_request(std::make_shared<const json>(std::move(p_request)));
	if (auto l_sent = enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, p_environment_id),
									  transport::TargetKind::Environment, p_environment_id, {}, false, l_address.str(),
									  s_no_name, l_request, p_options);
		!l_sent) {
		fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

cam::FutureReply cam::Member::ask_request(const std::string& p_environment, const std::string& p_request,
										  const MessageContent& p_content,
										  const std::chrono::milliseconds p_timeout) const {
	auto [l_address, l_reply] = open_ask(p_timeout);
	if (auto l_sent = send_request(l_address, s_no_name, p_environment, p_request, p_content, true); !l_sent) {
		fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

cam::Result<void> cam::Member::send_request(const AgentId& p_sender_id, const std::string& p_sender_name,
											const std::string& p_environment, const std::string& p_request,
											const MessageContent& p_content, const bool p_is_answered) const {
	// The administration service has its own way, with its rights
	if (p_request.empty() || p_request == Admin::NAME) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "not a request of an environment: \"" + p_request + "\"");
	}
	// By its id first, which is unique; then by its name
	const std::string l_named =
		p_environment.empty() ? std::string() : find_environment(p_environment).value_or(std::string());
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	const std::string& l_target = knows_environment(p_environment) ? p_environment : l_named;
	// A client answers no request: asked as an unknown environment
	if (!m_endpoint || l_target.empty() || is_client(l_target)) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "unknown environment " + p_environment);
	}
	if (!is_full_environment(l_target)) {
		return only_messages();
	}
	if (p_is_answered) {
		const std::lock_guard<std::mutex> l_asks_lock(m_asks_mutex);
		if (const auto l_ask = m_asks.find(p_sender_id); l_ask != m_asks.end()) {
			l_ask->second.m_environment = l_target;
		}
	}
	transport::Endpoint& l_endpoint = endpoint_for(l_target);
	return enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, l_target),
						   transport::TargetKind::Environment, l_target, p_request, !p_is_answered, p_sender_id.str(),
						   p_sender_name, p_content, {});
}

void cam::Member::refuse_request(const AgentId& p_address, const std::string& p_member_id,
								 const ErrorCode p_code) const {
	if (!knows_environment(p_member_id)) {
		return;
	}
	transport::Endpoint& l_endpoint = endpoint_for(p_member_id);
	const MessageContent l_code{std::string(to_string(p_code))};
	(void) enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, p_member_id),
						   transport::TargetKind::Id, p_address.str(), REFUSED, false, ENVIRONMENT_SENDER, s_no_name,
						   l_code, {});
}

bool cam::Member::take_refusal(const transport::Envelope& p_envelope) const {
	if (p_envelope.m_target_kind != transport::TargetKind::Id || p_envelope.m_target_name != REFUSED) {
		return false;
	}
	const auto l_address = AgentId::parse(p_envelope.m_target_id);
	const auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding);
	if (!l_address || !l_content) {
		return true;
	}
	const auto* const l_text = std::get_if<std::string>(&l_content.value());
	const auto l_is = [&](const ErrorCode p_code) { return l_text && *l_text == to_string(p_code); };
	if (l_is(ErrorCode::UnknownDestination)) {
		fail_ask(*l_address, make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
										"the environment does not answer this request"));
	} else if (l_is(ErrorCode::TooLarge)) {
		fail_ask(*l_address,
				 make_error(ErrorCategory::Transport, ErrorCode::TooLarge, "the answer is too large for one message"));
	} else {
		fail_ask(*l_address, make_error(ErrorCategory::State, ErrorCode::Cancelled,
										"the environment could not answer this request"));
	}
	return true;
}

bool cam::Member::is_uninvited(const transport::Envelope& p_envelope) const {
	// The member that published it: another environment vouches for what it forwards
	if (!is_client(p_envelope.m_sender_environment)) {
		return false;
	}
	if (p_envelope.m_target_kind != transport::TargetKind::Id) {
		return true;
	}
	const auto l_agent = AgentId::parse(p_envelope.m_target_id);
	return !l_agent || (!m_host.is_public(*l_agent) &&
						!m_correspondents.wrote_to(*l_agent, p_envelope.m_sender_agent, p_envelope.m_sender_name));
}

std::pair<cam::AgentId, cam::FutureReply> cam::Member::open_ask(const std::chrono::milliseconds p_timeout) const {
	const AgentId l_address = AgentId::generate();
	PendingAsk l_ask;
	l_ask.m_deadline = std::chrono::steady_clock::now() + p_timeout;
	auto l_reply = l_ask.m_promise.get_future();
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		m_asks.emplace(l_address, std::move(l_ask));
		m_ask_count.fetch_add(1);
	}
	return {l_address, std::move(l_reply)};
}

bool cam::Member::is_hidden(const AgentId& p_sender_id) const {
	static const AgentId s_environment(ENVIRONMENT_SENDER);
	static const AgentId s_admin(Admin::NAME);
	return p_sender_id != s_environment && p_sender_id != s_admin && !m_host.is_public(p_sender_id);
}

std::string cam::Member::environment_name(const std::string& p_environment_id) const {
	if (p_environment_id.empty() || p_environment_id == m_id) {
		return m_endpoint ? m_endpoint->name() : m_endpoint_config.m_name;
	}
	for (auto& l_environment: endpoint_for(p_environment_id).environments()) {
		if (l_environment.m_id == p_environment_id) {
			return std::move(l_environment.m_name);
		}
	}
	return {};
}

bool cam::Member::reply_to_ask(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_address,
							   MessageContent& p_content, Message::Origin p_origin) const {
	if (m_ask_count.load() == 0) {
		return false;
	}
	std::promise<Result<MessagePointer>> l_promise;
	std::string l_asked;
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		const auto l_it = m_asks.find(p_address);
		if (l_it == m_asks.end()) {
			return false;
		}
		l_promise = std::move(l_it->second.m_promise);
		l_asked = std::move(l_it->second.m_environment);
		m_asks.erase(l_it);
		m_ask_count.fetch_sub(1);
	}
	// Another environment signed its answer; an agent of this one, there still or moved away with the request, did not
	static const AgentId s_environment(ENVIRONMENT_SENDER);
	const std::string l_from = p_origin.m_environment ? *p_origin.m_environment : std::string();
	const bool l_signed = (l_from.empty() || l_from != l_asked) && is_hidden(p_sender_id);
	// Resolved outside the lock: the caller may wake up and ask again at once
	l_promise.set_value(make_message(l_signed ? s_environment : p_sender_id,
									 l_signed ? environment_name(l_from) : p_sender_name, p_address,
									 std::move(p_content), p_origin));
	return true;
}

void cam::Member::fail_ask(const AgentId& p_address, Error p_error) const {
	std::promise<Result<MessagePointer>> l_promise;
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		const auto l_it = m_asks.find(p_address);
		if (l_it == m_asks.end()) {
			return;
		}
		l_promise = std::move(l_it->second.m_promise);
		m_asks.erase(l_it);
		m_ask_count.fetch_sub(1);
	}
	l_promise.set_value(std::move(p_error));
}

void cam::Member::expire_asks() const {
	if (m_ask_count.load() == 0) {
		return;
	}
	std::vector<std::promise<Result<MessagePointer>>> l_expired;
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		const auto l_now = std::chrono::steady_clock::now();
		for (auto l_it = m_asks.begin(); l_it != m_asks.end();) {
			if (l_it->second.m_deadline <= l_now) {
				l_expired.push_back(std::move(l_it->second.m_promise));
				l_it = m_asks.erase(l_it);
			} else {
				++l_it;
			}
		}
		m_ask_count.fetch_sub(l_expired.size());
	}
	for (auto& l_promise: l_expired) {
		l_promise.set_value(make_error(ErrorCategory::Transport, ErrorCode::Timeout, "no reply before the deadline"));
	}
}

void cam::Member::cancel_asks() const {
	std::unordered_map<AgentId, PendingAsk> l_left;
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		l_left.swap(m_asks);
		m_ask_count.store(0);
	}
	for (auto& [l_address, l_ask]: l_left) {
		l_ask.m_promise.set_value(
			make_error(ErrorCategory::State, ErrorCode::Cancelled, "the environment ended before the reply"));
	}
}

void cam::Member::learn_reply_route(const AgentId& p_sender, const std::string& p_environment_id,
									const bool p_is_request) {
	if (p_environment_id.empty() || p_environment_id == m_id) {
		return;
	}
	// An agent of the directory is reached through it
	if ((m_loopback_endpoint && m_loopback_endpoint->locate_agent(p_sender.str())) ||
		(m_endpoint && m_endpoint->locate_agent(p_sender.str()))) {
		return;
	}
	const std::lock_guard<std::mutex> l_lock(m_reply_routes_mutex);
	if (const auto l_known = m_reply_routes.find(p_sender); l_known != m_reply_routes.end()) {
		l_known->second = {p_environment_id, p_is_request};
		return;
	}
	if (m_reply_routes.size() >= REPLY_ROUTES) {
		m_reply_routes.erase(m_reply_route_order.front());
		m_reply_route_order.pop_front();
	}
	m_reply_routes.emplace(p_sender, ReplyRoute{p_environment_id, p_is_request});
	m_reply_route_order.push_back(p_sender);
}

std::optional<cam::Member::ReplyRoute> cam::Member::reply_route(const AgentId& p_receiver_id) const {
	const std::lock_guard<std::mutex> l_lock(m_reply_routes_mutex);
	if (const auto l_route = m_reply_routes.find(p_receiver_id); l_route != m_reply_routes.end()) {
		return l_route->second;
	}
	return {};
}

cam::Result<void> cam::Member::enqueue_message(transport::Endpoint& p_endpoint, const transport::Address& p_address,
											   const transport::TargetKind p_target_kind,
											   const std::string& p_target_id, const std::string& p_target_name,
											   const bool p_first_only, const std::string& p_sender_id,
											   const std::string& p_sender_name, std::vector<std::uint8_t> p_content,
											   const ContentEncoding p_content_encoding, const SendOptions& p_options,
											   const std::string& p_origin_environment,
											   const std::uint32_t p_priority) const {
	transport::Envelope l_envelope = p_endpoint.make_envelope(transport::EnvelopeKind::Message);
	l_envelope.m_origin_environment = p_origin_environment == m_id ? std::string() : p_origin_environment;
	l_envelope.m_sender_agent = p_sender_id;
	l_envelope.m_sender_name = p_sender_name;
	l_envelope.m_target_kind = p_target_kind;
	l_envelope.m_target_id = p_target_id;
	l_envelope.m_target_name = p_target_name;
	l_envelope.m_first_only = p_first_only;
	l_envelope.m_conversation_id = p_options.m_conversation_id;
	l_envelope.m_scope = p_options.m_scope;
	l_envelope.m_priority = p_priority;
	l_envelope.m_content_encoding = p_content_encoding;
	l_envelope.m_content = std::move(p_content);
	auto l_queued = p_endpoint.enqueue(p_address, std::move(l_envelope));
	wake();  // a member at rest (an environment with no agent, a client) sends what is queued when it wakes
	return l_queued;
}

cam::Result<void> cam::Member::enqueue_content(transport::Endpoint& p_endpoint, const transport::Address& p_address,
											   const transport::TargetKind p_target_kind,
											   const std::string& p_target_id, const std::string& p_target_name,
											   const bool p_first_only, const std::string& p_sender_id,
											   const std::string& p_sender_name, const MessageContent& p_content,
											   const SendOptions& p_options,
											   const std::string& p_origin_environment) const {
	// The content is encoded once here, when it leaves the node.
	const auto l_encoding = transport::wire_encoding(p_content, p_options);
	if (!l_encoding) {
		return l_encoding.error();
	}
	auto l_bytes = transport::encode_content(p_content, l_encoding.value());
	if (!l_bytes) {
		return l_bytes.error();
	}
	return enqueue_message(p_endpoint, p_address, p_target_kind, p_target_id, p_target_name, p_first_only, p_sender_id,
						   p_sender_name, std::move(l_bytes.value()), l_encoding.value(), p_options,
						   p_origin_environment);
}

//###############################################################
//	Adapters
//###############################################################

cam::Member::AdapterSlot::AdapterSlot(Member& p_member, std::shared_ptr<Adapter> p_adapter, const AgentId& p_id) :
		m_member(p_member),
		m_adapter(std::move(p_adapter)),
		m_id(p_id),
		m_name(m_adapter->name()) {}

const cam::AgentId& cam::Member::AdapterSlot::id() const {
	return m_id;
}

const std::string& cam::Member::AdapterSlot::name() const {
	return m_name;
}

cam::Result<void> cam::Member::AdapterSlot::send(const AgentId& p_receiver_id, Content p_content) {
	return m_member.m_host.adapter_send(m_id, m_name, p_receiver_id, std::move(p_content).take());
}

cam::Result<void> cam::Member::AdapterSlot::tell(const std::string& p_request, Content p_content,
												 const std::string& p_environment) {
	if (p_environment.empty() || p_environment == m_member.m_id) {
		return m_member.m_host.adapter_tell(m_id, m_name, m_admin_role, p_request, std::move(p_content).take());
	}
	return m_member.send_request(m_id, m_name, p_environment, p_request, std::move(p_content).take(), false);
}

cam::FutureReply cam::Member::AdapterSlot::ask(const std::string& p_request, Content p_content,
											   const std::chrono::milliseconds p_timeout,
											   const std::string& p_environment) {
	if (p_environment.empty() || p_environment == m_member.m_id) {
		return m_member.m_host.adapter_ask(m_admin_role, p_request, std::move(p_content).take(), p_timeout);
	}
	return m_member.ask_request(p_environment, p_request, std::move(p_content).take(), p_timeout);
}

cam::Result<cam::AgentId> cam::Member::attach(std::shared_ptr<Adapter> p_adapter, const AdminRole p_role) {
	if (!p_adapter) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "null adapter");
	}
	auto l_slot = std::make_shared<AdapterSlot>(*this, std::move(p_adapter), AgentId::generate());
	l_slot->m_admin_role = p_role;
	if (l_slot->m_name == Admin::NAME) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyExists,
						  std::string("the name ") + Admin::NAME + " is the administration service");
	}
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_other: m_adapters) {
			if (l_other->m_name == l_slot->m_name) {
				return make_error(ErrorCategory::State, ErrorCode::AlreadyExists,
								  "an adapter named " + l_slot->m_name + " is attached");
			}
		}
		m_adapters.push_back(l_slot);
		m_adapter_count.fetch_add(1);
	}
	// In the table before it opens: what it sends from open() on is routed, and the replies to it come back
	if (auto l_opened = l_slot->m_adapter->open(*l_slot); !l_opened) {
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		m_adapters.erase(std::remove(m_adapters.begin(), m_adapters.end(), l_slot), m_adapters.end());
		m_adapter_count.fetch_sub(1);
		return l_opened.error();
	}
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		m_adapter_events.emplace_back(transport::DirectoryEventKind::AgentAdded, l_slot->m_id, l_slot->m_name);
		m_adapter_events_pending = true;
	}
	wake();
	return l_slot->m_id;
}

cam::Result<void> cam::Member::detach(const std::string& p_name) {
	std::shared_ptr<AdapterSlot> l_slot;
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		const auto l_it = std::find_if(m_adapters.begin(), m_adapters.end(),
									   [&p_name](const auto& p_slot) { return p_slot->m_name == p_name; });
		if (l_it == m_adapters.end()) {
			return make_error(ErrorCategory::State, ErrorCode::NotAttached, "no adapter named " + p_name);
		}
		l_slot = *l_it;
		m_adapters.erase(l_it);
		m_adapter_count.fetch_sub(1);
		m_adapter_events.emplace_back(transport::DirectoryEventKind::AgentRemoved, l_slot->m_id, l_slot->m_name);
		m_adapter_events_pending = true;
	}
	{
		// Never during a receive
		const std::lock_guard<std::mutex> l_serving(l_slot->m_serve_mutex);
		l_slot->m_closed = true;
		l_slot->m_adapter->close();
	}
	wake();
	return {};
}

bool cam::Member::deliver_to_adapter(const AgentId& p_sender_id, const std::string& p_sender_name,
									 const AgentId& p_receiver_id, MessageContent& p_content,
									 Message::Origin p_origin) const {
	if (m_adapter_count.load() == 0) {
		return false;
	}
	std::shared_ptr<AdapterSlot> l_slot;
	{
		const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_candidate: m_adapters) {
			if (l_candidate->m_id == p_receiver_id) {
				l_slot = l_candidate;
				break;
			}
		}
	}
	if (!l_slot) {
		return false;
	}
	{
		const std::lock_guard<std::mutex> l_lock(l_slot->m_inbox_mutex);
		l_slot->m_inbox.push_back(
			make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_origin));
	}
	wake();  // a member at rest (an environment with no agent, a client) serves its adapters when it wakes
	return true;
}

bool cam::Member::deliver_to_adapters_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
											  const std::string& p_receiver_name, const MessageContent& p_content,
											  const bool p_is_fragment, const bool p_first_only,
											  Message::Origin p_origin) const {
	if (m_adapter_count.load() == 0) {
		return false;
	}
	std::vector<std::shared_ptr<AdapterSlot>> l_receivers;
	{
		const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_slot: m_adapters) {
			if (p_is_fragment ? l_slot->m_name.find(p_receiver_name) != std::string::npos
							  : l_slot->m_name == p_receiver_name) {
				l_receivers.push_back(l_slot);
				if (p_first_only) {
					break;
				}
			}
		}
	}
	for (const auto& l_slot: l_receivers) {
		const std::lock_guard<std::mutex> l_lock(l_slot->m_inbox_mutex);
		l_slot->m_inbox.push_back(
			make_message(p_sender_id, p_sender_name, l_slot->m_id, MessageContent(p_content), p_origin));
	}
	if (l_receivers.empty()) {
		return false;
	}
	wake();
	return true;
}

bool cam::Member::has_named_adapter(const std::string& p_name) const {
	if (m_adapter_count.load() == 0) {
		return false;
	}
	const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
	return std::any_of(m_adapters.begin(), m_adapters.end(),
					   [&](const auto& p_slot) { return p_slot->m_name == p_name; });
}

std::optional<cam::AdminRole> cam::Member::adapter_role(const AgentId& p_id) const {
	if (m_adapter_count.load() != 0) {
		const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_slot: m_adapters) {
			if (l_slot->m_id == p_id) {
				return l_slot->m_admin_role;
			}
		}
	}
	return {};
}

void cam::Member::serve_adapters() {
	if (m_adapter_count.load() == 0 && !m_adapter_events_pending.load()) {
		return;
	}
	std::vector<std::tuple<transport::DirectoryEventKind, AgentId, std::string>> l_events;
	std::vector<std::shared_ptr<AdapterSlot>> l_slots;
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		l_events.swap(m_adapter_events);
		m_adapter_events_pending = false;
		l_slots = m_adapters;
	}
	// Announced as agents added or removed; the presence of a newcomer lists them anyway
	if (announces_agents()) {
		for (const auto& [l_event, l_id, l_name]: l_events) {
			announce_agent(l_event, l_id, l_name);
		}
	}
	for (const auto& l_slot: l_slots) {
		std::vector<MessagePointer> l_messages;
		{
			const std::lock_guard<std::mutex> l_lock(l_slot->m_inbox_mutex);
			l_messages.swap(l_slot->m_inbox);
		}
		if (l_messages.empty()) {
			continue;
		}
		if (const test_hooks::AdapterHook l_hook = test_hooks::before_serve()) {
			l_hook(l_slot->m_name);  // a test detaches the adapter here
		}
		const std::lock_guard<std::mutex> l_serving(l_slot->m_serve_mutex);
		if (l_slot->m_closed) {
			continue;  // detached since
		}
		for (const auto& l_message: l_messages) {
			l_slot->m_adapter->receive(l_message);
		}
	}
}

void cam::Member::close_adapters() {
	std::vector<std::shared_ptr<AdapterSlot>> l_slots;
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		l_slots.swap(m_adapters);
		m_adapter_count = 0;
	}
	for (const auto& l_slot: l_slots) {
		const std::lock_guard<std::mutex> l_serving(l_slot->m_serve_mutex);
		if (!l_slot->m_closed) {
			l_slot->m_closed = true;
			l_slot->m_adapter->close();
		}
	}
}

//###############################################################
//	Waiting
//###############################################################

void cam::Member::wait(const std::optional<std::chrono::steady_clock::time_point> p_deadline,
					   const std::atomic<bool>& p_stop) const {
	std::unique_lock<std::mutex> l_lock(m_idle_mutex);
	const auto l_woken = [this, &p_stop] { return m_wake_pending || p_stop.load(); };
	if (p_deadline) {
		m_idle_condition.wait_until(l_lock, *p_deadline, l_woken);
	} else {
		m_idle_condition.wait(l_lock, l_woken);
	}
	m_wake_pending = false;
}

std::optional<std::chrono::steady_clock::time_point> cam::Member::next_deadline() const {
	// What the last flush left leaves at once: nothing else may come to wake who waits
	if ((m_endpoint && m_endpoint->has_outgoing()) || (m_loopback_endpoint && m_loopback_endpoint->has_outgoing())) {
		return std::chrono::steady_clock::now();
	}
	std::optional<std::chrono::steady_clock::time_point> l_next;
	const auto l_keep = [&l_next](const std::chrono::steady_clock::time_point p_deadline) {
		if (!l_next || p_deadline < *l_next) {
			l_next = p_deadline;
		}
	};
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		for (const auto& [l_address, l_ask]: m_asks) {
			l_keep(l_ask.m_deadline);
		}
	}
	// Without drains, envelopes held behind a missing sequence would wait until something else arrives
	if ((m_endpoint && m_endpoint->has_gap()) || (m_loopback_endpoint && m_loopback_endpoint->has_gap())) {
		l_keep(std::chrono::steady_clock::now() + IDLE_DRAIN_PERIOD);
	}
	return l_next;
}
