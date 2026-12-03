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

#include "Environment.h"

#include <algorithm>
#include <limits>
#include <random>
#include <shared_mutex>
#include <stdexcept>
#include <thread>

#include "Agent.h"
#include "detail/Admin.h"
#include "detail/RecyclingAllocator.hpp"
#include "transport/codec/ContentCodec.h"
#include "transport/Facade.h"
#include "util/Identifier.h"

namespace {

	// Bytes given by pointer and length become a bytes content (empty when the pointer is null).
	cam::MessageContent make_content(const uint8_t* p_message, const size_t& p_length) {
		return p_message ? std::vector<std::uint8_t>(p_message, p_message + p_length) : std::vector<std::uint8_t>();
	}

	// The name of the sender of a message sent from outside the agents: unknown
	const std::string s_no_name;

} // namespace

namespace {

	using cam::transport::ErrorCategory;
	using cam::transport::ErrorCode;
	using cam::transport::make_error;

	std::uint64_t now_ms() {
		return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::system_clock::now().time_since_epoch()).count());
	}

	// The port of the meeting point of a network: its own, or the one of its protocol.
	std::string port_of(const cam::NetworkConfig& p_network) {
		if (p_network.m_port != 0) {
			return std::to_string(p_network.m_port);
		}
		switch (p_network.m_protocol) {
			case cam::Protocol::Zenoh:
				return "7447";
			case cam::Protocol::Mqtt:
				return "1883";
			case cam::Protocol::Mqtts:
				return "8883";
			case cam::Protocol::ActressMas:
				return "5000";
			case cam::Protocol::None:
			case cam::Protocol::Loopback:
			default:
				return {};
		}
	}

	// The wire name of a codec.
	std::string name_of(const cam::Codec p_codec) {
		switch (p_codec) {
			case cam::Codec::Compact:
				return "compact";
			case cam::Codec::Json:
				return "json";
			case cam::Codec::Protobuf:
			default:
				return "protobuf";
		}
	}

	// What a sender publishes through the loopback and the network alike: its presence, its directory, and its messages
	// of network scope (by name, by fragment, broadcast). A message by id and the steps of a migration take one path.
	bool sent_on_both_paths(const cam::transport::Envelope& p_envelope) {
		switch (p_envelope.m_kind) {
			case cam::transport::EnvelopeKind::Presence:
			case cam::transport::EnvelopeKind::Directory:
				return true;
			case cam::transport::EnvelopeKind::Message:
				return p_envelope.m_target_kind != cam::transport::TargetKind::Id;
			default:
				return false;
		}
	}
} // namespace

cam::Environment::Environment(const int p_no_turns, const EnvironmentMasMode& p_mode,
							  const int p_delay_after_turn, const unsigned int p_seed) :
		Environment(EnvironmentConfig{.m_turns = p_no_turns, .m_mode = p_mode, .m_delay_after_turn = p_delay_after_turn, .m_seed = p_seed}) {
}

cam::Environment::Environment(const EnvironmentConfig& p_config) :
		m_id(generate_uuid()),
		m_no_turns(p_config.m_turns),
		m_delay_after_turn(p_config.m_delay_after_turn),
		m_agent_collection(p_config.m_mode, p_config.m_seed.value_or(std::random_device()()), p_config.m_random,
						   p_config.m_run_setup_separately),
		m_network(p_config.m_network),
		m_connect_on_start(p_config.m_network.m_protocol != Protocol::None),
		m_endpoint_config(p_config.m_endpoint),
		m_accepted_agent_types(p_config.m_accepted_agent_types),
		m_boundary(0),
		m_stop_if_empty(p_config.m_stop_if_empty),
		m_admin(p_config.m_admin),
		m_admin_rights(p_config.m_admin_rights) {
	if (!transport::is_valid_namespace(m_network.m_namespace)) {
		throw std::invalid_argument("invalid namespace \"" + m_network.m_namespace + "\": [a-z0-9-]{1,32}");
	}
}

cam::Environment::~Environment() {
	close_adapters();
	cancel_asks();
	if (m_endpoint) {
		disconnect();
	}
}

cam::AgentId cam::Environment::add(AgentPointer p_agent) {
	refuse_reserved_name(p_agent->get_name());
	p_agent->set_environment(this);
	m_agent_collection.add(p_agent);
	wake();
	return p_agent->get_id();
}

cam::AgentPointer cam::Environment::get(const AgentId& p_id) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	AgentPointer l_agent = m_agent_collection.get(p_id);
	return l_agent ? l_agent : m_agent_collection.get_pending(p_id);
}

void cam::Environment::continue_simulation(const int p_no_turns) {
	run_turns(p_no_turns);
}

bool cam::Environment::is_agent_type_registered(const std::string& p_type_name) const {
	const bool l_accepted = !m_accepted_agent_types || std::find(m_accepted_agent_types->begin(), m_accepted_agent_types->end(), p_type_name) !=
															 m_accepted_agent_types->end();
	return l_accepted && static_cast<bool>(AgentTypes::factory_of(p_type_name));
}

std::optional<cam::AgentId> cam::Environment::random_agent() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return m_agent_collection.random_agent();
}

void cam::Environment::remove(const AgentPointer& p_agent) {
	if (!p_agent) {
		return;  // unknown
	}
	const AgentId l_id = p_agent->get_id();
	// An agent added and not inserted yet leaves at once, as the immediate Remove of the C#; an inserted agent has left the
	// table of the added agents before it was marked inserted, so the table is searched for the others only
	const bool l_inserted = (p_agent->m_state.load(std::memory_order_relaxed) & Agent::INSERTED) != 0;
	if (!l_inserted && m_agent_collection.take_pending(l_id)) {
		return;
	}
	// During a simulation the collections change at turn boundaries only: the agent is marked, the boundary erases and
	// announces it; outside a simulation it is erased at once, under the exclusive lock, whatever the thread
	if (m_agent_collection.is_simulation_running() || !m_agent_collection.remove_unless_running(l_id)) {
		retire(*p_agent);
		return;
	}
	if (announces_agents()) {
		announce_agent(transport::DirectoryEventKind::AgentRemoved, l_id, p_agent->get_name());
	}
}

void cam::Environment::retire(Agent& p_agent) {
	// Counted once, and only while the agent is in the collection (an agent not yet inserted is counted at insertion)
	if (const std::uint8_t l_old = p_agent.m_state.fetch_or(Agent::DEAD, std::memory_order_relaxed);
		(l_old & Agent::DEAD) == 0 && (l_old & Agent::INSERTED) != 0) {
		m_agent_collection.m_retired.fetch_add(1, std::memory_order_relaxed);
		wake();  // a paused environment applies the removal at once, and ends if it was the last agent
	}
}

void cam::Environment::remove(const AgentId& p_agent_id) {
	AgentPointer l_agent;
	AgentPointer l_taken;  // not inserted yet: destroyed here, after the lock, if this is its last holder
	{
		// Under the shared lock no boundary inserts: an agent added and not inserted yet is still in the table, and leaves
		// it in the search that finds it
		const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
		l_agent = m_agent_collection.get(p_agent_id);
		if (!l_agent) {
			l_taken = m_agent_collection.take_pending(p_agent_id);
		}
	}
	if (l_agent) {
		remove(l_agent);
	}
}

cam::transport::Result<void>
cam::Environment::send_content(const AgentId& p_sender_id, const AgentId& p_receiver_id, MessageContent p_content,
							   const transport::SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return send_content(p_sender_id, s_no_name, p_receiver_id, std::move(p_content), p_options);
}

cam::transport::Result<void>
cam::Environment::send_content(const AgentId& p_sender_id, const std::string& p_sender_name,
							   const AgentId& p_receiver_id, MessageContent p_content, const transport::SendOptions& p_options) const {
	// A local receiver takes the content without a copy; the transport needs it otherwise
	if (Agent* const l_agent = m_agent_collection.find(p_receiver_id)) {
		if (!l_agent->is_dead()) {
			l_agent->receive(make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), {}));
		}
		return {};
	}
	// An agent added and not inserted yet takes its messages at once, as with the immediate Add of the C#
	if (const AgentPointer l_pending = m_agent_collection.get_pending(p_receiver_id)) {
		if (!l_pending->is_dead()) {
			l_pending->receive(make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), {}));
		}
		return {};
	}
	// An adapter of this environment takes it at the turn boundary
	if (deliver_to_adapter(p_sender_id, p_sender_name, p_receiver_id, p_content)) {
		return {};
	}
	// A reply to a request from outside the agents made here (ask)
	if (reply_to_ask(p_sender_id, p_sender_name, p_receiver_id, p_content, {})) {
		return {};
	}
	if (!m_endpoint) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, "unknown agent " + p_receiver_id.str());
	}
	// An agent of another environment of the process is reached through the loopback, the others through the network
	if (m_loopback_endpoint) {
		if (const auto l_local_host = m_loopback_endpoint->locate_agent(p_receiver_id.str()); l_local_host) {
			return enqueue_content(*m_loopback_endpoint, m_loopback_endpoint->address(transport::AddressKind::EnvIn, *l_local_host),
								   transport::TargetKind::Id, p_receiver_id.str(), {}, false, p_sender_id.str(), p_sender_name, p_content,
								   p_options);
		}
	}
	const auto l_host = m_endpoint->locate_agent(p_receiver_id.str());
	if (!l_host) {
		// Not an agent of the directory: the reply address of a request from outside, reached where it came from
		if (const auto l_route = reply_route(p_receiver_id); l_route) {
			transport::Endpoint& l_endpoint = endpoint_for(*l_route);
			return enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, *l_route), transport::TargetKind::Id,
								   p_receiver_id.str(), {}, false, p_sender_id.str(), p_sender_name, p_content, p_options);
		}
		m_endpoint->count_unknown_destination();
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, "no environment hosts agent " + p_receiver_id.str());
	}
	return enqueue_content(*m_endpoint, m_endpoint->address(transport::AddressKind::EnvIn, *l_host), transport::TargetKind::Id,
						   p_receiver_id.str(), {}, false, p_sender_id.str(), p_sender_name, p_content, p_options);
}

cam::transport::Result<void>
cam::Environment::send(const AgentId& p_sender_id, const AgentId& p_receiver_id, const uint8_t* p_message,
					   const size_t& p_length, const transport::SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return send_content(p_sender_id, s_no_name, p_receiver_id, make_content(p_message, p_length), p_options);
}

cam::MessagePointer cam::Environment::make_message(const AgentId& p_sender_id, const std::string& p_sender_name,
												   const AgentId& p_receiver_id, MessageContent&& p_content,
												   const std::string& p_sender_environment) {
	// The message carries its counter, and its block is recycled by the thread that drops the last pointer
	return MessagePointer(new Message(Message::Key(), p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_sender_environment));
}

bool cam::Environment::deliver_local(const AgentId& p_sender_id, const std::string& p_sender_name,
									 const AgentId& p_receiver_id, MessageContent p_content, const std::string& p_sender_environment) const {
	Agent* l_agent = m_agent_collection.find(p_receiver_id);
	const AgentPointer l_pending = l_agent ? nullptr : m_agent_collection.get_pending(p_receiver_id);
	if (l_pending) {
		l_agent = l_pending.get();
	}
	if (!l_agent) {
		return false;
	}
	if (!l_agent->is_dead()) {
		l_agent->receive(make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_sender_environment));
	}
	return true;
}

void cam::Environment::deliver_broadcast(const AgentId& p_sender_id, const std::string& p_sender_name,
										 MessageContent p_content, const bool p_include_sender,
										 const std::string& p_sender_environment) const {
	// Each receiver is served once the next one is known: the last one takes the content without a copy; the agents added
	// and not inserted yet come last, as in the order of addition of the C#
	const std::vector<AgentPointer> l_pending = m_agent_collection.pending_agents();
	const AgentId* l_last_id = nullptr;
	const AgentPointer* l_last_agent = nullptr;
	const auto l_visit = [&](const AgentId& p_id, const AgentPointer& p_agent) {
		if ((p_include_sender || p_id != p_sender_id) && !p_agent->is_dead()) {
			if (l_last_agent) {
				(*l_last_agent)->receive(make_message(p_sender_id, p_sender_name, *l_last_id, MessageContent(p_content), p_sender_environment));
			}
			l_last_id = &p_id;
			l_last_agent = &p_agent;
		}
	};
	for (auto& [l_id, l_agent]: m_agent_collection.m_agents) {
		l_visit(l_id, l_agent);
	}
	for (const auto& l_agent: l_pending) {
		l_visit(l_agent->get_id(), l_agent);
	}
	if (l_last_agent) {
		(*l_last_agent)->receive(make_message(p_sender_id, p_sender_name, *l_last_id, std::move(p_content), p_sender_environment));
	}
}

bool cam::Environment::deliver_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
									   const std::string& p_receiver_name, MessageContent p_content, const bool p_is_fragment,
									   const bool p_first_only, const std::string& p_sender_environment) const {
	// The administration service by its exact name, reserved: from this environment only (an agent or an adapter), the
	// network asks it by the id of the environment; an envelope that names this environment as its origin is not one of
	// its own, which never come back through the transport
	if (!p_is_fragment && p_receiver_name == Admin::NAME) {
		if (!p_sender_environment.empty()) {
			return false;
		}
		deliver_to_admin(p_sender_id, std::move(p_content), admin_role_of(p_sender_id));
		return true;
	}
	// The first agent is the one a search finds first, whatever the order of the name index
	if (p_first_only) {
		AgentPointer l_hold;
		Agent* const l_first = find_first_agent(p_receiver_name, p_is_fragment, l_hold);
		if (!l_first) {
			// No agent of that name: the first adapter of that name
			return deliver_to_adapters_by_name(p_sender_id, p_sender_name, p_receiver_name, p_content, p_is_fragment, true, p_sender_environment);
		}
		l_first->receive(make_message(p_sender_id, p_sender_name, l_first->get_id(), std::move(p_content), p_sender_environment));
		return true;
	}
	// The adapters of that name take a copy; then every matching agent: each receiver is served once the next one is known,
	// the last one takes the content without a copy; the agents added and not inserted yet come last, as in the order of
	// addition of the C#
	const bool l_adapters = deliver_to_adapters_by_name(p_sender_id, p_sender_name, p_receiver_name, p_content, p_is_fragment, false,
														p_sender_environment);
	const AgentId* l_last_id = nullptr;
	Agent* l_last_agent = nullptr;
	const auto l_visit = [&](const AgentId& p_id, Agent* p_agent) {
		if (!p_agent || p_agent->is_dead()) {
			return;
		}
		if (l_last_agent) {
			l_last_agent->receive(make_message(p_sender_id, p_sender_name, *l_last_id, MessageContent(p_content), p_sender_environment));
		}
		l_last_id = &p_id;
		l_last_agent = p_agent;
	};
	if (p_is_fragment) {
		for (const auto& [l_name, l_id]: m_agent_collection.m_agents_by_name) {
			if (l_name.find(p_receiver_name) != std::string::npos) {
				l_visit(l_id, m_agent_collection.find(l_id));
			}
		}
	} else {
		// A name is a key of the index: no scan of every agent
		const auto [l_begin, l_end] = m_agent_collection.m_agents_by_name.equal_range(p_receiver_name);
		for (auto l_it = l_begin; l_it != l_end; ++l_it) {
			l_visit(l_it->second, m_agent_collection.find(l_it->second));
		}
	}
	// A name takes the agents of that name only; a fragment, every agent added and not inserted yet
	const std::vector<AgentPointer> l_pending = p_is_fragment ? m_agent_collection.pending_agents()
															  : m_agent_collection.pending_named(p_receiver_name);
	for (const AgentPointer& l_agent: l_pending) {
		if (!p_is_fragment || l_agent->get_name().find(p_receiver_name) != std::string::npos) {
			l_visit(l_agent->get_id(), l_agent.get());
		}
	}
	if (!l_last_agent) {
		return l_adapters;
	}
	l_last_agent->receive(make_message(p_sender_id, p_sender_name, *l_last_id, std::move(p_content), p_sender_environment));
	return true;
}

cam::transport::Result<void>
cam::Environment::send_content_by_name(const AgentId& p_sender_id, const std::string& p_receiver_name,
									   MessageContent p_content, const bool p_is_fragment, const bool p_first_only,
									   const transport::SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return send_content_by_name(p_sender_id, s_no_name, p_receiver_name, std::move(p_content), p_is_fragment, p_first_only, p_options);
}

cam::transport::Result<void>
cam::Environment::send_content_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
									   const std::string& p_receiver_name, MessageContent p_content, const bool p_is_fragment,
									   const bool p_first_only, const transport::SendOptions& p_options) const {
	if (p_options.m_scope != transport::Scope::Network) {
		deliver_by_name(p_sender_id, p_sender_name, p_receiver_name, std::move(p_content), p_is_fragment, p_first_only);
		return {};
	}
	deliver_by_name(p_sender_id, p_sender_name, p_receiver_name, p_content, p_is_fragment, p_first_only);
	if (is_offline()) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "network scope asked while offline");
	}
	// The environments of the process through the loopback, the others through the network
	const auto l_kind = p_is_fragment ? transport::TargetKind::Fragment : transport::TargetKind::Name;
	if (m_loopback_endpoint) {
		if (const auto l_result = enqueue_content(*m_loopback_endpoint, m_loopback_endpoint->address(transport::AddressKind::AllIn), l_kind,
												  {}, p_receiver_name, p_first_only, p_sender_id.str(), p_sender_name, p_content, p_options);
			!l_result) {
			return l_result;
		}
	}
	return enqueue_content(*m_endpoint, m_endpoint->address(transport::AddressKind::AllIn), l_kind,
						   {}, p_receiver_name, p_first_only, p_sender_id.str(), p_sender_name, p_content, p_options);
}

cam::transport::Result<void>
cam::Environment::send_by_name(const AgentId& p_sender_id, const std::string& p_receiver_name,
							   const uint8_t* p_message, const size_t& p_length, const bool p_is_fragment,
							   const bool p_first_only, const transport::SendOptions& p_options) const {
	return send_content_by_name(p_sender_id, p_receiver_name, make_content(p_message, p_length), p_is_fragment, p_first_only, p_options);
}

cam::transport::Result<void>
cam::Environment::broadcast_content(const AgentId& p_sender_id, MessageContent p_content,
									const transport::SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return broadcast_content(p_sender_id, s_no_name, std::move(p_content), p_options);
}

cam::transport::Result<void>
cam::Environment::broadcast_content(const AgentId& p_sender_id, const std::string& p_sender_name,
									MessageContent p_content, const transport::SendOptions& p_options) const {
	if (p_options.m_scope != transport::Scope::Network) {
		deliver_broadcast(p_sender_id, p_sender_name, std::move(p_content), p_options.m_include_sender);
		return {};
	}
	deliver_broadcast(p_sender_id, p_sender_name, p_content, p_options.m_include_sender);
	if (is_offline()) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "network scope asked while offline");
	}
	// The environments of the process through the loopback, the others through the network
	if (m_loopback_endpoint) {
		if (const auto l_result = enqueue_content(*m_loopback_endpoint, m_loopback_endpoint->address(transport::AddressKind::AllIn),
												  transport::TargetKind::Broadcast, {}, {}, false, p_sender_id.str(), p_sender_name, p_content,
												  p_options);
			!l_result) {
			return l_result;
		}
	}
	return enqueue_content(*m_endpoint, m_endpoint->address(transport::AddressKind::AllIn), transport::TargetKind::Broadcast,
						   {}, {}, false, p_sender_id.str(), p_sender_name, p_content, p_options);
}

cam::transport::Result<void>
cam::Environment::broadcast(const AgentId& p_sender_id, const uint8_t* p_message, const size_t& p_length,
							const transport::SendOptions& p_options) const {
	return broadcast_content(p_sender_id, make_content(p_message, p_length), p_options);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::ask(const AgentId& p_receiver_id, MessageContent p_content, const std::chrono::milliseconds p_timeout,
					  const transport::SendOptions& p_options) const {
	// Registered before the send: a local agent may answer from its turn before this call returns
	auto [l_address, l_reply] = open_ask(p_timeout);
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	if (auto l_sent = send_content(l_address, s_no_name, p_receiver_id, std::move(p_content), p_options); !l_sent) {
		fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::ask_by_name(const std::string& p_receiver_name, MessageContent p_content, const std::chrono::milliseconds p_timeout,
							  const transport::SendOptions& p_options) const {
	auto [l_address, l_reply] = open_ask(p_timeout);
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	// With the local scope, no agent, adapter nor service of that name means no reply: said at once rather than at the
	// deadline
	if (p_options.m_scope == transport::Scope::Local && find_agents(p_receiver_name, false, true).empty() && !has_named_adapter(p_receiver_name)) {
		fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, "no agent named " + p_receiver_name));
		return std::move(l_reply);
	}
	if (auto l_sent = send_content_by_name(l_address, s_no_name, p_receiver_name, std::move(p_content), false, true, p_options); !l_sent) {
		fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::ask_environment(const std::string& p_environment_id, json p_request, const std::chrono::milliseconds p_timeout,
								  const transport::SendOptions& p_options) const {
	auto [l_address, l_reply] = open_ask(p_timeout);
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	if (p_environment_id == m_id) {
		fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget, "this environment: read it through its own functions"));
		return std::move(l_reply);
	}
	if (!m_endpoint || !knows_environment(p_environment_id)) {
		fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, "unknown environment " + p_environment_id));
		return std::move(l_reply);
	}
	transport::Endpoint& l_endpoint = endpoint_for(p_environment_id);
	const MessageContent l_request(std::make_shared<const json>(std::move(p_request)));
	if (auto l_sent = enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, p_environment_id),
									  transport::TargetKind::Environment, p_environment_id, {}, false, l_address.str(), s_no_name, l_request,
									  p_options);
		!l_sent) {
		fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::pair<cam::AgentId, std::future<cam::transport::Result<cam::MessagePointer>>>
cam::Environment::open_ask(const std::chrono::milliseconds p_timeout) const {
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

bool cam::Environment::reply_to_ask(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_address,
									MessageContent& p_content, const std::string& p_sender_environment) const {
	if (m_ask_count.load() == 0) {
		return false;
	}
	std::promise<transport::Result<MessagePointer>> l_promise;
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		const auto l_it = m_asks.find(p_address);
		if (l_it == m_asks.end()) {
			return false;
		}
		l_promise = std::move(l_it->second.m_promise);
		m_asks.erase(l_it);
		m_ask_count.fetch_sub(1);
	}
	// Resolved outside the lock: the caller may wake up and ask again at once
	l_promise.set_value(make_message(p_sender_id, p_sender_name, p_address, std::move(p_content), p_sender_environment));
	return true;
}

void cam::Environment::fail_ask(const AgentId& p_address, transport::Error p_error) const {
	std::promise<transport::Result<MessagePointer>> l_promise;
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

void cam::Environment::expire_asks() const {
	if (m_ask_count.load() == 0) {
		return;
	}
	std::vector<std::promise<transport::Result<MessagePointer>>> l_expired;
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

void cam::Environment::cancel_asks() const {
	std::unordered_map<AgentId, PendingAsk> l_left;
	{
		const std::lock_guard<std::mutex> l_lock(m_asks_mutex);
		l_left.swap(m_asks);
		m_ask_count.store(0);
	}
	for (auto& [l_address, l_ask]: l_left) {
		l_ask.m_promise.set_value(make_error(ErrorCategory::State, ErrorCode::Cancelled, "the environment ended before the reply"));
	}
}

void cam::Environment::answer_admin(const AgentId& p_reply_to, const transport::Envelope& p_request, const AdminRole p_role) {
	// The request: a JSON value in any JSON encoding, or a JSON text
	json l_answer;
	if (auto l_content = transport::decode_content(p_request.m_content, p_request.m_content_encoding); !l_content) {
		l_answer = Admin::error({}, "unreadable content: " + l_content.error().m_message);
	} else {
		l_answer = admin_answer(l_content.value(), p_role);
	}
	// The answer takes the encoding of the request: a text for a text, the same JSON encoding otherwise
	static const AgentId s_admin(Admin::NAME);
	transport::SendOptions l_options;
	MessageContent l_content;
	if (p_request.m_content_encoding == ContentEncoding::Text) {
		l_content = l_answer.dump();
	} else {
		l_content = std::make_shared<const json>(l_answer);
		if (p_request.m_content_encoding != ContentEncoding::Raw) {
			l_options.m_encoding = p_request.m_content_encoding;
		}
	}
	const std::string& l_name = m_endpoint ? m_endpoint->name() : m_endpoint_config.m_name;
	if (const auto l_sent = send_content(s_admin, l_name, p_reply_to, std::move(l_content), l_options);
		!l_sent && l_sent.error().m_code == ErrorCode::TooLarge) {
		// Too large for one envelope (many agents, a large state): said in a short answer
		const json l_short = Admin::error(l_answer.value("op", std::string()), "too large");
		MessageContent l_small = p_request.m_content_encoding == ContentEncoding::Text ? MessageContent(l_short.dump())
																					   : MessageContent(std::make_shared<const json>(l_short));
		(void) send_content(s_admin, l_name, p_reply_to, std::move(l_small), l_options);
	}
}

json cam::Environment::admin_answer(const MessageContent& p_content, const AdminRole p_role) {
	json l_answer;
	std::optional<json> l_request;
	if (const auto* l_value = std::get_if<std::shared_ptr<const json>>(&p_content); l_value && *l_value) {
		l_request = **l_value;
	} else if (const auto* l_text = std::get_if<std::string>(&p_content)) {
		if (json l_parsed = json::parse(*l_text, nullptr, false); !l_parsed.is_discarded()) {
			l_request = std::move(l_parsed);
		} else {
			l_answer = Admin::error({}, "the text of the request is not JSON");
		}
	} else {
		l_answer = Admin::error({}, "a request is a JSON value or a JSON text");
	}
	if (l_request) {
		if (const auto l_invalid = Admin::check(*l_request); l_invalid) {
			l_answer = *l_invalid;
		} else if (!m_admin) {
			l_answer = Admin::error(Admin::operation(*l_request), "administration off");
		} else if (const std::string l_operation = Admin::operation(*l_request); !Admin::allows(p_role, l_operation)) {
			l_answer = Admin::refused(l_operation, p_role);
		} else {
			l_answer = admin_operation(l_operation, *l_request, p_role);
		}
	}
	return l_answer;
}

json cam::Environment::admin_operation(const std::string& p_operation, const json& p_request, const AdminRole p_role) {
	if (p_operation == "environment") {
		AdminEnvironment l_facts;
		l_facts.m_id = m_id;
		l_facts.m_name = m_endpoint ? m_endpoint->name() : m_endpoint_config.m_name;
		l_facts.m_namespace = m_network.m_namespace;
		l_facts.m_node = m_endpoint && m_endpoint->transport() ? m_endpoint->transport()->node_id() : std::string();
		switch (m_agent_collection.m_environment_mas_mode) {
			case EnvironmentMasMode::Parallel: l_facts.m_mode = "parallel"; break;
			case EnvironmentMasMode::Sequential: l_facts.m_mode = "sequential"; break;
			case EnvironmentMasMode::SequentialRandom: l_facts.m_mode = "sequential_random"; break;
		}
		l_facts.m_boundaries = m_boundary;
		l_facts.m_agents = agents_count();
		l_facts.m_statistics = statistics();
		l_facts.m_paused = is_paused();
		l_facts.m_role = p_role;
		return Admin::environment(l_facts);
	}
	if (p_operation == "agents") {
		std::vector<AgentPointer> l_agents;
		for (const AgentId& l_id: all_agents()) {
			if (AgentPointer l_agent = get(l_id)) {
				l_agents.push_back(std::move(l_agent));
			}
		}
		return Admin::agents(l_agents);
	}
	if (p_operation == "agent") {
		const auto l_id = AgentId::parse(p_request["id"].get<std::string>());
		const AgentPointer l_agent = l_id ? get(*l_id) : nullptr;
		return l_agent ? Admin::agent(*l_agent) : Admin::error(p_operation, "unknown agent");
	}
	if (p_operation == "types") {
		std::vector<std::string> l_types = AgentTypes::names();
		std::erase_if(l_types, [this](const std::string& p_type) { return !is_agent_type_registered(p_type); });
		return Admin::types(l_types);
	}
	if (p_operation == "pause") {
		pause();
		return Admin::paused(p_operation, is_paused());
	}
	if (p_operation == "resume") {
		resume();
		return Admin::paused(p_operation, is_paused());
	}
	if (p_operation == "step") {
		const int l_turns = Admin::turns(p_request);
		step(l_turns);
		return Admin::paused(p_operation, is_paused(), l_turns);
	}
	if (p_operation == "add") {
		// A type of the catalogue accepted here, built from its name as an agent arriving by migration, then its state
		const std::string l_type = p_request["type"].get<std::string>();
		if (!is_agent_type_registered(l_type)) {
			return Admin::error(p_operation, "unknown agent type");
		}
		AgentPointer l_agent;
		try {
			l_agent = AgentTypes::factory_of(l_type)(p_request["name"].get<std::string>());
		} catch (const std::exception& p_exception) {
			return Admin::error(p_operation, std::string("the agent could not be built: ") + p_exception.what());
		}
		if (p_request.contains("saved_state")) {
			try {
				l_agent->load_state(p_request["saved_state"]);
			} catch (const std::exception& p_exception) {
				return Admin::error(p_operation, std::string("load_state failed: ") + p_exception.what());
			}
		}
		try {
			add(l_agent);
		} catch (const std::invalid_argument& p_exception) {
			return Admin::error(p_operation, p_exception.what());
		}
		return Admin::added(*l_agent);
	}
	// "remove" and "move": an agent named by "id"; unknown, or already removed, it is not there
	const auto l_id = AgentId::parse(p_request["id"].get<std::string>());
	const AgentPointer l_agent = l_id ? get(*l_id) : nullptr;
	if (!l_agent || l_agent->is_dead()) {
		return Admin::error(p_operation, "unknown agent");
	}
	if (p_operation == "remove") {
		remove(l_agent->get_id());
		return Admin::done(p_operation, p_request);
	}
	// "move": the migration of the agent, started now, even while the simulation holds
	if (const auto l_started = l_agent->move(p_request["to"].get<std::string>()); !l_started) {
		switch (l_started.error().m_code) {
			case ErrorCode::NotConnected: return Admin::error(p_operation, "not connected");
			case ErrorCode::InTransit: return Admin::error(p_operation, "in transit");
			case ErrorCode::InvalidTarget: return Admin::error(p_operation, "already in this environment");
			case ErrorCode::UnknownDestination: return Admin::error(p_operation, "unknown destination");
			case ErrorCode::UnknownAgentType: return Admin::error(p_operation, "unknown agent type");
			default: return Admin::error(p_operation, l_started.error().m_message);
		}
	}
	process_move_requests();
	return Admin::done(p_operation, p_request);
}

void cam::Environment::learn_reply_route(const AgentId& p_sender, const std::string& p_environment_id) {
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
		l_known->second = p_environment_id;
		return;
	}
	if (m_reply_routes.size() >= REPLY_ROUTES) {
		m_reply_routes.erase(m_reply_route_order.front());
		m_reply_route_order.pop_front();
	}
	m_reply_routes.emplace(p_sender, p_environment_id);
	m_reply_route_order.push_back(p_sender);
}

std::optional<std::string> cam::Environment::reply_route(const AgentId& p_receiver_id) const {
	const std::lock_guard<std::mutex> l_lock(m_reply_routes_mutex);
	if (const auto l_route = m_reply_routes.find(p_receiver_id); l_route != m_reply_routes.end()) {
		return l_route->second;
	}
	return {};
}

cam::transport::Result<void>
cam::Environment::enqueue_message(transport::Endpoint& p_endpoint, const transport::Address& p_address,
								  const transport::TargetKind p_target_kind, const std::string& p_target_id,
								  const std::string& p_target_name, const bool p_first_only, const std::string& p_sender_id,
								  const std::string& p_sender_name, std::vector<std::uint8_t> p_content,
								  const ContentEncoding p_content_encoding, const transport::SendOptions& p_options,
								  const std::string& p_origin_environment) const {
	transport::Envelope l_envelope = p_endpoint.make_envelope(transport::EnvelopeKind::Message);
	l_envelope.m_origin_environment = p_origin_environment == m_id ? std::string() : p_origin_environment;
	l_envelope.m_sender_agent = p_sender_id;
	l_envelope.m_sender_name = p_sender_name;
	l_envelope.m_target_kind = p_target_kind;
	l_envelope.m_target_id = p_target_id;
	l_envelope.m_target_name = p_target_name;
	l_envelope.m_first_only = p_first_only;
	l_envelope.m_scope = p_options.m_scope;
	l_envelope.m_priority = p_options.m_priority;
	l_envelope.m_content_encoding = p_content_encoding;
	l_envelope.m_content = std::move(p_content);
	auto l_queued = p_endpoint.enqueue(p_address, std::move(l_envelope));
	wake();  // an environment with no agent sends what is queued when it wakes, not at the end of a turn
	return l_queued;
}

cam::transport::Result<void>
cam::Environment::enqueue_content(transport::Endpoint& p_endpoint, const transport::Address& p_address,
								  const transport::TargetKind p_target_kind, const std::string& p_target_id,
								  const std::string& p_target_name, const bool p_first_only, const std::string& p_sender_id,
								  const std::string& p_sender_name, const MessageContent& p_content,
								  const transport::SendOptions& p_options, const std::string& p_origin_environment) const {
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
						   p_sender_name, std::move(l_bytes.value()), l_encoding.value(), p_options, p_origin_environment);
}

void cam::Environment::start() {
	// The network of the configuration connects at the first start(), before any turn, in place of the
	// loopback joined without configuration; a failure is retried at the next one. Without configuration, the loopback
	// of the process
	if (m_connect_on_start && (!m_endpoint || m_implicit_loopback)) {
		if (const auto l_result = connect(); !l_result) {
			throw transport::TransportError(l_result.error());
		}
	} else if (m_join_loopback_on_start && !m_endpoint) {
		join_loopback();
	}
	run_turns(m_no_turns);
}

void cam::Environment::run_turns(const int p_no_turns) {
	// Marked under the exclusive lock: a removal from another thread sees it before it erases anything
	m_agent_collection.set_simulation_running(true);
	// A turn boundary before every turn, for start() and continue_simulation() alike: the agents added or stopped since
	// the previous turn are applied first
	try {
		int l_turn = 0;
		process_buffers();
		while (!m_stop_requested.load()) {
			// With no agent (EnvironmentConfig::m_stop_if_empty) or paused: no turn, the environment waits for what arrives
			if (held()) {
				idle();
				continue;
			}
			if (!take_turn()) {
				// Paused since held() looked: it holds at the top of the loop; paused and empty, it ends as an empty one
				if (m_agent_collection.count() == 0) {
					break;
				}
				continue;
			}
			run_turn(l_turn++);
			if (p_no_turns != 0 && l_turn >= p_no_turns) {
				break;
			}
			process_buffers();
			if (m_stop_if_empty && m_agent_collection.count() == 0) {
				break;
			}
		}
	} catch (...) {
		// The exceptions of the agents leave the simulation, as in the C#: raw in the Sequential modes, together in an
		// AggregateException in Parallel mode
		m_stop_requested = false;
		m_agent_collection.set_simulation_running(false);
		throw;
	}
	m_stop_requested = false;
	m_agent_collection.set_simulation_running(false);
	simulation_finished();
}

void cam::Environment::stop() {
	m_stop_requested = true;
	wake();
}

void cam::Environment::pause() {
	{
		const std::lock_guard<std::mutex> l_lock(m_pause_mutex);
		m_paused = true;
	}
	wake();
}

void cam::Environment::resume() {
	{
		const std::lock_guard<std::mutex> l_lock(m_pause_mutex);
		m_paused = false;
		m_steps = 0;
	}
	wake();
}

void cam::Environment::step(const int p_turns) {
	if (p_turns < 1) {
		throw std::invalid_argument("step() runs one turn at least, not " + std::to_string(p_turns));
	}
	{
		const std::lock_guard<std::mutex> l_lock(m_pause_mutex);
		m_paused = true;
		m_steps = p_turns > std::numeric_limits<int>::max() - m_steps ? std::numeric_limits<int>::max() : m_steps + p_turns;
	}
	wake();
}

bool cam::Environment::is_paused() const {
	return m_paused.load();
}

bool cam::Environment::held() const {
	if (m_agent_collection.count() == 0) {
		return !m_stop_if_empty;
	}
	if (!m_paused.load()) {
		return false;
	}
	const std::lock_guard<std::mutex> l_lock(m_pause_mutex);
	return m_paused && m_steps == 0;
}

bool cam::Environment::take_turn() {
	if (!m_paused.load()) {
		return true;  // a pause asked meanwhile holds at the next boundary
	}
	const std::lock_guard<std::mutex> l_lock(m_pause_mutex);
	if (!m_paused) {
		return true;
	}
	if (m_steps == 0) {
		return false;
	}
	--m_steps;
	return true;
}

void cam::Environment::idle() {
	m_idle = true;
	while (!m_stop_requested.load()) {
		// What arrived before the flag was raised, or since the last wake; what was queued from outside leaves now
		process_buffers();
		if (m_endpoint) {
			flush_outbox();
		}
		if (!held()) {
			break;
		}
		std::unique_lock<std::mutex> l_lock(m_idle_mutex);
		const auto l_woken = [this] { return m_wake_pending || m_stop_requested.load(); };
		if (const auto l_deadline = next_deadline(); l_deadline) {
			m_idle_condition.wait_until(l_lock, *l_deadline, l_woken);
		} else {
			m_idle_condition.wait(l_lock, l_woken);
		}
		m_wake_pending = false;
	}
	m_idle = false;
}

void cam::Environment::wake() const {
	if (!m_idle.load()) {
		return;
	}
	{
		const std::lock_guard<std::mutex> l_lock(m_idle_mutex);
		m_wake_pending = true;
	}
	m_idle_condition.notify_one();
}

std::optional<std::chrono::steady_clock::time_point> cam::Environment::next_deadline() const {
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
	for (const auto& [l_transfer, l_transit]: m_transits) {
		l_keep(l_transit.m_deadline);
	}
	for (const auto& [l_transfer, l_arrival]: m_arrivals) {
		l_keep(l_arrival.m_deadline);
	}
	// Without drains, envelopes held behind a missing sequence would wait until something else arrives
	if ((m_endpoint && m_endpoint->has_gap()) || (m_loopback_endpoint && m_loopback_endpoint->has_gap())) {
		l_keep(std::chrono::steady_clock::now() + IDLE_DRAIN_PERIOD);
	}
	return l_next;
}

size_t cam::Environment::agents_count() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return m_agent_collection.count();
}

std::vector<cam::AgentId>
cam::Environment::get_agents_by_name(const std::string& p_name, const bool p_first_only) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return find_agents(p_name, false, p_first_only);
}

std::vector<cam::AgentId> cam::Environment::all_agents() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return list_agents();
}

std::vector<cam::AgentId> cam::Environment::list_agents() const {
	std::vector<AgentId> l_agents;
	l_agents.reserve(m_agent_collection.m_agents.size());
	for (const auto& [l_id, l_agent]: m_agent_collection.m_agents) {
		if (!l_agent->is_dead()) {
			l_agents.push_back(l_id);
		}
	}
	for (const auto& l_agent: m_agent_collection.pending_agents()) {
		if (!l_agent->is_dead()) {
			l_agents.push_back(l_agent->get_id());
		}
	}
	return l_agents;
}

std::optional<cam::AgentId> cam::Environment::get_first_agent_by_name(const std::string& p_name) const {
	const auto& l_agents = get_agents_by_name(p_name, true);
	if (l_agents.empty()) {
		return {};
	}
	return l_agents[0];
}

json cam::Environment::get_global_data() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_environment_data_mutex);
	return m_environment_data;
}

std::optional<json> cam::Environment::get_global_data(const std::string& p_key) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_environment_data_mutex);
	if (const auto l_it = m_environment_data.find(p_key); l_it != m_environment_data.end()) {
		return *l_it;
	}
	return std::nullopt;
}

void cam::Environment::set_global_data(const std::string& p_key, const json& p_value) {
	const std::unique_lock<std::shared_mutex> l_lock(m_environment_data_mutex);
	m_environment_data[p_key] = p_value;
}

void cam::Environment::remove_global_data(const std::string& p_key) {
	const std::unique_lock<std::shared_mutex> l_lock(m_environment_data_mutex);
	m_environment_data.erase(p_key);
}

std::optional<std::string> cam::Environment::get_agent_name(const AgentId& p_id) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return find_agent_name(p_id);
}

std::vector<cam::AgentId>
cam::Environment::get_filtered_agents(const std::string& p_fragment_name, const bool p_first_only) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return find_agents(p_fragment_name, true, p_first_only);
}

std::vector<cam::AgentId> cam::Environment::find_agents(const std::string& p_name, const bool p_is_fragment, const bool p_first_only) const {
	if (p_first_only) {
		AgentPointer l_hold;
		const Agent* const l_first = find_first_agent(p_name, p_is_fragment, l_hold);
		return l_first ? std::vector<AgentId>{l_first->get_id()} : std::vector<AgentId>{};
	}
	// The living agents whose name matches, in their order; the agents added and not inserted yet come last
	std::vector<AgentId> l_found;
	const auto l_matches = [&](const Agent& p_agent) {
		const std::string& l_name = p_agent.get_name();
		return !p_agent.is_dead() && (p_is_fragment ? l_name.find(p_name) != std::string::npos : l_name == p_name);
	};
	for (const auto& [l_id, l_agent]: m_agent_collection.m_agents) {
		if (l_matches(*l_agent)) {
			l_found.push_back(l_id);
		}
	}
	for (const auto& l_agent: p_is_fragment ? m_agent_collection.pending_agents() : m_agent_collection.pending_named(p_name)) {
		if (l_matches(*l_agent)) {
			l_found.push_back(l_agent->get_id());
		}
	}
	return l_found;
}

cam::Agent* cam::Environment::find_first_agent(const std::string& p_name, const bool p_is_fragment, AgentPointer& p_hold) const {
	// The collection holds its agents under the lock of the caller: a raw pointer, without a count of references
	const auto& l_agents = m_agent_collection.m_agents;
	if (p_is_fragment) {
		for (const auto& [l_id, l_agent]: l_agents) {
			if (!l_agent->is_dead() && l_agent->get_name().find(p_name) != std::string::npos) {
				return l_agent.get();
			}
		}
	} else {
		// The index gives the agents of the name without a scan; the first one has the smallest position in the collection
		auto l_first = l_agents.end();
		const auto [l_begin, l_end] = m_agent_collection.m_agents_by_name.equal_range(p_name);
		for (auto l_it = l_begin; l_it != l_end; ++l_it) {
			const auto l_agent = l_agents.find(l_it->second);
			if (l_agent != l_agents.end() && !l_agent->second->is_dead() && (l_first == l_agents.end() || l_agent < l_first)) {
				l_first = l_agent;
			}
		}
		if (l_first != l_agents.end()) {
			return l_first->second.get();
		}
	}
	// The agents added and not inserted yet come from a copy of their list: p_hold keeps the one found alive
	for (const auto& l_agent: p_is_fragment ? m_agent_collection.pending_agents() : m_agent_collection.pending_named(p_name)) {
		if (!l_agent->is_dead() && (!p_is_fragment || l_agent->get_name().find(p_name) != std::string::npos)) {
			p_hold = l_agent;
			return p_hold.get();
		}
	}
	return nullptr;
}

std::optional<std::string> cam::Environment::find_agent_name(const AgentId& p_id) const {
	if (const Agent* const l_agent = m_agent_collection.find(p_id)) {
		return l_agent->get_name();
	}
	if (const AgentPointer l_pending = m_agent_collection.get_pending(p_id)) {
		return l_pending->get_name();
	}
	return {};
}

std::vector<cam::ObservablesPointer>
cam::Environment::get_list_of_observable_agents(const Agent* p_perceiving_agent) const {
	std::vector<cam::ObservablesPointer> l_observable_agent_list;

	// The filter and see() take the same published copy, never the table its owner writes; the agents added and not
	// inserted yet are observable, as in the C#, and come last
	const auto l_visit = [&](const Agent& p_agent) {
		if (p_agent.is_dead() || p_agent.get_id() == p_perceiving_agent->get_id()) {
			return;
		}
		if (ObservablesPointer l_observables = p_agent.published_observables();
			l_observables && p_perceiving_agent->perception_filter(l_observables)) {
			l_observable_agent_list.push_back(std::move(l_observables));
		}
	};
	for (const auto& [l_id, l_agent]: m_agent_collection.m_agents) {
		l_visit(*l_agent);
	}
	for (const auto& l_agent: m_agent_collection.pending_agents()) {
		l_visit(*l_agent);
	}
	return l_observable_agent_list;
}


void cam::Environment::run_turn(const int p_turn) {
	m_agent_collection.run_turn();
	process_move_requests();
	if (m_endpoint) {
		flush_outbox();
	}
	if (m_delay_after_turn) {
		std::this_thread::sleep_for(std::chrono::milliseconds(m_delay_after_turn));
	}
	turn_finished(p_turn);
}

void cam::Environment::process_buffers() {
	++m_boundary;
	expire_asks();
	if (!m_endpoint) {
		// Offline (disconnected, or the loopback could not be joined): the service and the adapters are served all the same
		m_agent_collection.process_buffers();
		serve_admin();
		serve_adapters();
		return;
	}
	for (const auto l_event: m_endpoint->take_events()) {
		if (l_event == transport::TransportEvent::Reconnected) {
			// The broker may have lost the retained presences: announce this environment again.
			announce_presence(*m_endpoint, true);
		}
		on_transport_event(l_event);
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
		if (m_loopback_endpoint && sent_on_both_paths(l_envelope) && m_loopback_endpoint->knows_environment(l_envelope.m_sender_environment)) {
			continue;
		}
		apply_incoming(std::move(l_envelope), *m_endpoint);
	}
	expire_migrations();
	const auto l_changes = m_agent_collection.process_buffers(announces_agents());
	for (const auto& [l_id, l_name]: l_changes.m_removed) {
		announce_agent(transport::DirectoryEventKind::AgentRemoved, l_id, l_name);
	}
	for (const auto& [l_id, l_name]: l_changes.m_added) {
		announce_agent(transport::DirectoryEventKind::AgentAdded, l_id, l_name);
	}
	serve_admin();
	serve_adapters();
}

//###############################################################
//	Transport
//###############################################################

cam::transport::Result<void> cam::Environment::connect() {
	if (m_network.m_protocol != Protocol::None) {
		return connect_network();
	}
	return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "nothing to connect to: give a network protocol");
}

cam::transport::Result<void>
cam::Environment::connect(std::shared_ptr<transport::Transport> p_transport, transport::EndpointConfig p_config) {
	if (m_endpoint && !m_implicit_loopback) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "environment already connected");
	}
	// One namespace per environment: the one of its network
	if (p_transport && p_transport->config().m_namespace != m_network.m_namespace) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
						  "transport of namespace " + p_transport->config().m_namespace + " for an environment of namespace " +
						  m_network.m_namespace);
	}
	return attach_transport(std::move(p_transport), std::move(p_config));
}

cam::transport::Result<void> cam::Environment::set_network(NetworkConfig p_network) {
	if (!transport::is_valid_namespace(p_network.m_namespace)) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "invalid namespace " + p_network.m_namespace);
	}
	if (is_connected()) {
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

cam::transport::Result<void> cam::Environment::connect_network() {
	if (m_endpoint && !m_implicit_loopback) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "environment already connected");
	}
	const std::string l_meeting_point = m_network.m_host + ":" + port_of(m_network);
	transport::Result<std::shared_ptr<transport::Transport>> l_transport = make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
																					  "nothing to connect to: give a network protocol");
	switch (m_network.m_protocol) {
		case Protocol::Loopback:
			l_transport = open_transport("loopback://");
			break;
		case Protocol::Zenoh:
			// Listen on the meeting point when this environment can (the first one of the machine), connect there when
			// the port is taken; a transport of the process already there is shared at the first attempt
			l_transport = open_transport("zenoh://?listen=tcp/" + l_meeting_point);
			if (!l_transport && l_transport.error().m_category == ErrorCategory::Transport) {
				l_transport = open_transport("zenoh://" + l_meeting_point);
				if (!l_transport) {
					transport::Error l_error = l_transport.error();
					l_error.m_message += " (listening on " + l_meeting_point + " failed too)";
					return l_error;
				}
			}
			break;
		case Protocol::Mqtt:
		case Protocol::Mqtts:
			l_transport = open_transport(std::string(m_network.m_protocol == Protocol::Mqtts ? "mqtts://" : "mqtt://") + l_meeting_point +
										 (m_network.m_mqtt_version == MqttVersion::V3_1_1 ? "?mqtt=3.1.1" : ""));
			break;
		case Protocol::ActressMas:
			if (m_network.m_container.empty()) {
				return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "an ActressMAS network needs the name of its container");
			}
			l_transport = open_transport("actressmas://" + l_meeting_point + "/" + m_network.m_container);
			break;
		case Protocol::None:
		default:
			break;
	}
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

cam::transport::Result<std::shared_ptr<cam::transport::Transport>> cam::Environment::open_transport(const std::string& p_url) const {
	transport::TransportConfig l_config = transport_config();
	return m_transport_factory ? m_transport_factory(p_url, std::move(l_config)) : transport::open(p_url, std::move(l_config));
}

cam::transport::TransportConfig cam::Environment::transport_config() const {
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

cam::transport::Result<void>
cam::Environment::attach_transport(std::shared_ptr<transport::Transport> p_transport, transport::EndpointConfig p_config,
								   const bool p_implicit) {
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
		const std::unique_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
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

cam::transport::Result<void> cam::Environment::disconnect() {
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

void cam::Environment::join_loopback() {
	// Without configuration the environments of the process reach each other through the loopback of their namespace,
	// as with loopback://; one that cannot join (namespace taken with another codec) stays alone, as offline
	transport::TransportConfig l_config;
	l_config.m_namespace = m_network.m_namespace;
	auto l_transport = transport::open("loopback://", std::move(l_config));
	if (!l_transport) {
		return;
	}
	(void) attach_transport(std::move(l_transport.value()), m_endpoint_config, true);
}

void cam::Environment::join_loopback_beside(const std::string& p_namespace, const transport::EndpointConfig& p_config) {
	transport::TransportConfig l_config;
	l_config.m_namespace = p_namespace;
	auto l_transport = transport::open("loopback://", std::move(l_config));
	if (!l_transport) {
		return;  // the network transport alone, as before
	}
	auto l_endpoint = std::make_unique<transport::Endpoint>(m_id, p_config);
	l_endpoint->set_wake([this] { wake(); });
	if (!l_endpoint->attach(std::move(l_transport.value()))) {
		return;
	}
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
		m_loopback_endpoint = std::move(l_endpoint);
	}
	announce_presence(*m_loopback_endpoint, true);
	flush_outbox();
	for (auto& l_envelope: m_loopback_endpoint->drain()) {
		apply_incoming(std::move(l_envelope), *m_loopback_endpoint);
	}
}

cam::transport::Result<void> cam::Environment::detach_endpoint() {
	// Migrations cannot survive the transport: agents leaving resume here, agents arriving are dropped.
	{
		const std::lock_guard<std::mutex> l_lock(m_move_mutex);
		for (const auto& l_request: m_move_requests) {
			if (const AgentPointer l_agent = m_agent_collection.get(l_request.m_agent_id); l_agent) {
				l_agent->m_in_transit = false;
			}
		}
		m_move_requests.clear();
	}
	for (const auto& [l_transfer_id, l_transit]: m_transits) {
		restore_agent(l_transit, make_error(ErrorCategory::State, ErrorCode::NotConnected, "disconnected during the move"));
	}
	m_transits.clear();
	for (std::size_t i = 0; i < m_arrivals.size(); i++) {
		m_endpoint->count_migration_failed();
	}
	m_arrivals.clear();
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
		const std::unique_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
		l_loopback_gone = std::move(m_loopback_endpoint);
		l_gone = std::move(m_endpoint);
		m_implicit_loopback = false;
	}
	return l_result;
}

bool cam::Environment::is_connected() const {
	// Under the shared lock: start() may connect on another thread, changing the endpoint under the exclusive one
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return m_endpoint != nullptr && !m_implicit_loopback;
}

std::vector<cam::transport::EnvironmentInfo> cam::Environment::environments() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	if (!m_endpoint) {
		return {};
	}
	if (!m_loopback_endpoint) {
		return m_endpoint->environments();
	}
	// The environments of the process first, then those of the network that are not among them
	auto l_environments = m_loopback_endpoint->environments();
	for (auto& l_remote: m_endpoint->environments()) {
		const bool l_local = std::any_of(l_environments.begin(), l_environments.end(),
										 [&l_remote](const transport::EnvironmentInfo& p_info) { return p_info.m_id == l_remote.m_id; });
		if (!l_local) {
			l_environments.push_back(std::move(l_remote));
		}
	}
	return l_environments;
}

cam::transport::Statistics cam::Environment::statistics() const {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	if (!m_endpoint || m_implicit_loopback) {
		return {};
	}
	return m_endpoint->statistics();
}

bool cam::Environment::announces_agents() const {
	return m_endpoint && (!m_implicit_loopback || !m_endpoint->environments().empty());
}

bool cam::Environment::is_offline() const {
	return !m_endpoint || (m_implicit_loopback && m_endpoint->environments().empty());
}

void cam::Environment::flush_outbox() {
	if (m_loopback_endpoint) {
		for (const auto& l_error: m_loopback_endpoint->flush_outbox()) {
			on_delivery_failure(l_error);
		}
	}
	for (const auto& l_error: m_endpoint->flush_outbox()) {
		on_delivery_failure(l_error);
	}
}

cam::transport::Endpoint& cam::Environment::endpoint_for(const std::string& p_environment_id) const {
	if (m_loopback_endpoint && m_loopback_endpoint->knows_environment(p_environment_id)) {
		return *m_loopback_endpoint;
	}
	return *m_endpoint;
}

bool cam::Environment::knows_environment(const std::string& p_environment_id) const {
	return (m_loopback_endpoint && m_loopback_endpoint->knows_environment(p_environment_id)) ||
		   (m_endpoint && m_endpoint->knows_environment(p_environment_id));
}

void cam::Environment::announce_presence(const bool p_online) {
	if (m_loopback_endpoint) {
		announce_presence(*m_loopback_endpoint, p_online);
	}
	announce_presence(*m_endpoint, p_online);
}

void cam::Environment::announce_presence(transport::Endpoint& p_endpoint, const bool p_online) {
	transport::Presence l_presence;
	l_presence.m_node_id = p_endpoint.transport()->node_id();
	l_presence.m_environment_id = m_id;
	l_presence.m_environment_name = p_endpoint.name();
	l_presence.m_namespace = p_endpoint.ns();
	l_presence.m_online = p_online;
	l_presence.m_timestamp_ms = now_ms();
	if (p_online) {
		l_presence.m_agents.reserve(m_agent_collection.m_agents.size());
		for (const auto& [l_id, l_agent]: m_agent_collection.m_agents) {
			if (!l_agent->is_dead()) {
				l_presence.m_agents.emplace_back(l_id.str(), l_agent->get_name());
			}
		}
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
		on_delivery_failure(l_result.error());
	}
}

void cam::Environment::announce_agent(const transport::DirectoryEventKind p_event, const AgentId& p_agent_id,
									  const std::string& p_agent_name) {
	transport::DirectoryEvent l_event;
	l_event.m_event = p_event;
	l_event.m_agent_id = p_agent_id.str();
	l_event.m_agent_name = p_agent_name;
	l_event.m_environment_id = m_id;
	publish_directory(l_event);
}

void cam::Environment::publish_directory(const transport::DirectoryEvent& p_event) {
	for (transport::Endpoint* l_endpoint: {m_loopback_endpoint.get(), m_endpoint.get()}) {
		if (!l_endpoint) {
			continue;
		}
		transport::Envelope l_envelope = l_endpoint->make_envelope(transport::EnvelopeKind::Directory);
		l_envelope.m_payload = p_event;
		const auto l_presence_address = l_endpoint->address(transport::AddressKind::EnvPresence, m_id);
		if (const auto l_result = l_endpoint->enqueue(l_presence_address, std::move(l_envelope)); !l_result) {
			on_delivery_failure(l_result.error());
		}
	}
}

void cam::Environment::apply_incoming(transport::Envelope&& p_envelope, transport::Endpoint& p_from) {
	using transport::EnvelopeKind;
	using transport::TargetKind;

	switch (p_envelope.m_kind) {
		case EnvelopeKind::Message: {
			const std::string& l_origin = p_envelope.effective_sender_environment();
			// No agent identifier here is longer than AgentId::CAPACITY: such a message is refused and counted
			const auto l_sender = AgentId::parse(p_envelope.m_sender_agent);
			if (l_sender && p_envelope.m_target_kind == TargetKind::Environment) {
				// A request of the administration channel, answered here at the turn boundary while no agent runs; its
				// target is the id of an environment, not of an agent
				learn_reply_route(*l_sender, l_origin);
				if (p_envelope.m_target_id == m_id) {
					// The machine or the network, by the transport it came through
					const bool l_machine = p_from.transport() && p_from.transport()->capabilities().m_machine_only;
					answer_admin(*l_sender, p_envelope, l_machine ? m_admin_rights.m_machine : m_admin_rights.m_network);
				} else {
					m_endpoint->count_rejected();
				}
				break;
			}
			const auto l_target = AgentId::parse(p_envelope.m_target_id);
			if (!l_sender || !l_target) {
				m_endpoint->count_rejected();
				break;
			}
			// A sender the directory does not know (the reply address of a request from outside): its replies go back
			// to the environment its message came from
			learn_reply_route(*l_sender, l_origin);
			if (p_envelope.m_target_kind == TargetKind::Id && !m_agent_collection.contains(*l_target)) {
				// The reply to a request from outside made here
				if (m_ask_count.load() != 0) {
					if (auto l_reply = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding); l_reply) {
						if (reply_to_ask(*l_sender, p_envelope.m_sender_name, *l_target, l_reply.value(), l_origin)) {
							break;
						}
					}
				}
				// An adapter of this environment
				if (m_adapter_count.load() != 0) {
					if (auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding); l_content) {
						if (deliver_to_adapter(*l_sender, p_envelope.m_sender_name, *l_target, l_content.value(), l_origin)) {
							break;
						}
					}
				}
				if (const auto l_moved = m_moved_agents.find(*l_target); l_moved != m_moved_agents.end()) {
					// The agent left recently and the sender's directory lags behind: forward the bytes as they
					// came to its new host.
					transport::SendOptions l_options;
					l_options.m_priority = p_envelope.m_priority;
					transport::Endpoint& l_endpoint = endpoint_for(l_moved->second.m_host);
					if (enqueue_message(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, l_moved->second.m_host), TargetKind::Id,
										p_envelope.m_target_id, {}, false, p_envelope.m_sender_agent, p_envelope.m_sender_name,
										std::move(p_envelope.m_content), p_envelope.m_content_encoding, l_options, l_origin)) {
						m_endpoint->count_forwarded();
					}
				} else {
					m_endpoint->count_unknown_destination();
				}
				break;
			}
			// The content is decoded once here, at the turn boundary, for every local receiver.
			auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding);
			if (!l_content) {
				m_endpoint->count_rejected();
				on_delivery_failure(l_content.error());
				break;
			}
			const std::string& l_sender_name = p_envelope.m_sender_name;
			switch (p_envelope.m_target_kind) {
				case TargetKind::Id:
					deliver_local(*l_sender, l_sender_name, *l_target, std::move(l_content.value()), l_origin);
					break;
				case TargetKind::Name:
				case TargetKind::Fragment:
					deliver_by_name(*l_sender, l_sender_name, p_envelope.m_target_name, std::move(l_content.value()),
									p_envelope.m_target_kind == TargetKind::Fragment, p_envelope.m_first_only, l_origin);
					break;
				case TargetKind::Broadcast:
					deliver_broadcast(*l_sender, l_sender_name, std::move(l_content.value()), false, l_origin);
					break;
				case TargetKind::Environment:
				default:
					m_endpoint->count_rejected();
					break;
			}
			break;
		}
		case EnvelopeKind::Presence: {
			const auto* l_presence = std::get_if<transport::Presence>(&p_envelope.m_payload);
			if (!l_presence) {
				m_endpoint->count_rejected();
				break;
			}
			// The hooks follow the environment, not one path to it: it joins when a first path knows it and leaves when
			// no path knows it any more (the loopback of the machine and a network may both reach another process)
			if (l_presence->m_environment_id == l_presence->m_node_id) {
				// Presence of a node (a transport instance): its death takes every environment it hosted.
				if (!l_presence->m_online) {
					for (const auto& l_lost: p_from.purge_node(l_presence->m_node_id)) {
						if (!knows_environment(l_lost.m_id)) {
							on_environment_left(l_lost);
						}
					}
				}
				break;
			}
			const bool l_known_here = p_from.knows_environment(l_presence->m_environment_id);
			const bool l_known = knows_environment(l_presence->m_environment_id);
			p_from.update_environment(*l_presence);
			const bool l_known_now = knows_environment(l_presence->m_environment_id);
			if (l_presence->m_online && !l_known_here) {
				// A newcomer on this path may hold a stale picture of this environment: answer with a fresh presence.
				announce_presence(p_from, true);
			}
			if (l_known_now && !l_known) {
				transport::EnvironmentInfo l_info;
				l_info.m_id = l_presence->m_environment_id;
				l_info.m_name = l_presence->m_environment_name;
				l_info.m_node = l_presence->m_node_id;
				l_info.m_online = true;
				l_info.m_last_seen = std::chrono::steady_clock::now();
				on_environment_joined(l_info);
			} else if (l_known && !l_known_now) {
				// What the endpoint knows of it: an offline presence made by a transport carries no name
				for (const auto& l_info: p_from.environments()) {
					if (l_info.m_id == l_presence->m_environment_id) {
						on_environment_left(l_info);
						break;
					}
				}
			}
			break;
		}
		case EnvelopeKind::Directory: {
			const auto* l_event = std::get_if<transport::DirectoryEvent>(&p_envelope.m_payload);
			if (!l_event) {
				m_endpoint->count_rejected();
				break;
			}
			switch (l_event->m_event) {
				case transport::DirectoryEventKind::AgentAdded:
				case transport::DirectoryEventKind::AgentMoved:
					p_from.set_agent_location(l_event->m_agent_id, l_event->m_environment_id);
					break;
				case transport::DirectoryEventKind::AgentRemoved:
				default:
					if (const auto l_host = p_from.locate_agent(l_event->m_agent_id); l_host && *l_host == l_event->m_environment_id) {
						p_from.remove_agent(l_event->m_agent_id);
					}
					break;
			}
			break;
		}
		case EnvelopeKind::AgentOffer:
			apply_agent_offer(p_envelope);
			break;
		case EnvelopeKind::AgentAccept:
		case EnvelopeKind::AgentReject:
		case EnvelopeKind::AgentCommit:
		case EnvelopeKind::AgentAbort:
			apply_agent_control(p_envelope);
			break;
		default:
			// Queries and replies belong to transports with request/reply.
			m_endpoint->count_rejected();
			break;
	}
}

//###############################################################
//	Adapters
//###############################################################

cam::Environment::AdapterSlot::AdapterSlot(Environment& p_environment, std::shared_ptr<Adapter> p_adapter, AgentId p_id) :
		m_environment(p_environment), m_adapter(std::move(p_adapter)), m_id(std::move(p_id)), m_name(m_adapter->name()) {
}

const cam::AgentId& cam::Environment::AdapterSlot::id() const {
	return m_id;
}

const std::string& cam::Environment::AdapterSlot::name() const {
	return m_name;
}

cam::transport::Result<void> cam::Environment::AdapterSlot::send(const AgentId& p_receiver_id, MessageContent p_content) {
	const std::shared_lock<std::shared_mutex> l_lock(m_environment.m_agent_collection.m_agents_mutex);
	return m_environment.send_content(m_id, m_name, p_receiver_id, std::move(p_content), {});
}

cam::transport::Result<void> cam::Environment::AdapterSlot::send_by_name(const std::string& p_receiver_name, MessageContent p_content) {
	const std::shared_lock<std::shared_mutex> l_lock(m_environment.m_agent_collection.m_agents_mutex);
	// Here and, once connected, in the other environments: the adapter of a client has no agent of its own
	transport::SendOptions l_options;
	l_options.m_scope = m_environment.is_offline() ? transport::Scope::Local : transport::Scope::Network;
	return m_environment.send_content_by_name(m_id, m_name, p_receiver_name, std::move(p_content), false, true, l_options);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::AdapterSlot::ask(const AgentId& p_receiver_id, MessageContent p_content, const std::chrono::milliseconds p_timeout) {
	return m_environment.ask(p_receiver_id, std::move(p_content), p_timeout);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::AdapterSlot::ask_by_name(const std::string& p_receiver_name, MessageContent p_content, const std::chrono::milliseconds p_timeout) {
	// The reply address of an ask is not the id of the adapter: the administration service is given its role here
	if (p_receiver_name == Admin::NAME) {
		auto [l_address, l_reply] = m_environment.open_ask(p_timeout);
		m_environment.deliver_to_admin(l_address, std::move(p_content), m_admin_role);
		return std::move(l_reply);
	}
	transport::SendOptions l_options;
	{
		const std::shared_lock<std::shared_mutex> l_lock(m_environment.m_agent_collection.m_agents_mutex);
		l_options.m_scope = m_environment.is_offline() ? transport::Scope::Local : transport::Scope::Network;
	}
	return m_environment.ask_by_name(p_receiver_name, std::move(p_content), p_timeout, l_options);
}

cam::transport::Result<cam::AgentId> cam::Environment::attach(std::shared_ptr<Adapter> p_adapter, const AdminRole p_role) {
	if (!p_adapter) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "null adapter");
	}
	auto l_slot = std::make_shared<AdapterSlot>(*this, std::move(p_adapter), AgentId::generate());
	l_slot->m_admin_role = p_role;
	if (l_slot->m_name == Admin::NAME) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyExists, std::string("the name ") + Admin::NAME + " is the administration service");
	}
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_other: m_adapters) {
			if (l_other->m_name == l_slot->m_name) {
				return make_error(ErrorCategory::State, ErrorCode::AlreadyExists, "an adapter named " + l_slot->m_name + " is attached");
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

cam::transport::Result<void> cam::Environment::detach(const std::string& p_name) {
	std::shared_ptr<AdapterSlot> l_slot;
	{
		const std::unique_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		const auto l_it = std::find_if(m_adapters.begin(), m_adapters.end(), [&p_name](const auto& p_slot) { return p_slot->m_name == p_name; });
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

bool cam::Environment::deliver_to_adapter(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_receiver_id,
										  MessageContent& p_content, const std::string& p_sender_environment) const {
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
		l_slot->m_inbox.push_back(make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_sender_environment));
	}
	wake();  // an environment with no agent serves its adapters when it wakes
	return true;
}

bool cam::Environment::deliver_to_adapters_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
												   const std::string& p_receiver_name, const MessageContent& p_content, const bool p_is_fragment,
												   const bool p_first_only, const std::string& p_sender_environment) const {
	if (m_adapter_count.load() == 0) {
		return false;
	}
	std::vector<std::shared_ptr<AdapterSlot>> l_receivers;
	{
		const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_slot: m_adapters) {
			if (p_is_fragment ? l_slot->m_name.find(p_receiver_name) != std::string::npos : l_slot->m_name == p_receiver_name) {
				l_receivers.push_back(l_slot);
				if (p_first_only) {
					break;
				}
			}
		}
	}
	for (const auto& l_slot: l_receivers) {
		const std::lock_guard<std::mutex> l_lock(l_slot->m_inbox_mutex);
		l_slot->m_inbox.push_back(make_message(p_sender_id, p_sender_name, l_slot->m_id, MessageContent(p_content), p_sender_environment));
	}
	if (l_receivers.empty()) {
		return false;
	}
	wake();
	return true;
}

bool cam::Environment::has_named_adapter(const std::string& p_name) const {
	if (p_name == Admin::NAME) {
		return true;
	}
	if (m_adapter_count.load() == 0) {
		return false;
	}
	const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
	return std::any_of(m_adapters.begin(), m_adapters.end(), [&](const auto& p_slot) { return p_slot->m_name == p_name; });
}

cam::AdminRole cam::Environment::admin_role_of(const AgentId& p_sender_id) const {
	if (m_adapter_count.load() != 0) {
		const std::shared_lock<std::shared_mutex> l_lock(m_adapters_mutex);
		for (const auto& l_slot: m_adapters) {
			if (l_slot->m_id == p_sender_id) {
				return l_slot->m_admin_role;
			}
		}
	}
	return AdminRole::Act;
}

void cam::Environment::deliver_to_admin(const AgentId& p_sender_id, MessageContent p_content, const AdminRole p_role) const {
	{
		const std::lock_guard<std::mutex> l_lock(m_admin_mutex);
		m_admin_inbox.push_back({p_sender_id, std::move(p_content), p_role});
		m_admin_pending = true;
	}
	wake();  // an idle environment answers when it wakes
}

void cam::Environment::serve_admin() {
	if (!m_admin_pending.load()) {
		return;
	}
	std::vector<AdminRequest> l_requests;
	{
		const std::lock_guard<std::mutex> l_lock(m_admin_mutex);
		l_requests.swap(m_admin_inbox);
		m_admin_pending = false;
	}
	// The answers first (they read the agents under their own lock), then sent as the adapters send
	std::vector<MessageContent> l_answers;
	l_answers.reserve(l_requests.size());
	for (const AdminRequest& l_request: l_requests) {
		json l_answer = admin_answer(l_request.m_content, l_request.m_role);
		// A text for a text, a JSON value otherwise
		l_answers.push_back(std::holds_alternative<std::string>(l_request.m_content) ? MessageContent(l_answer.dump())
																					 : MessageContent(std::make_shared<const json>(std::move(l_answer))));
	}
	static const AgentId s_admin(Admin::NAME);
	const std::string& l_name = m_endpoint ? m_endpoint->name() : m_endpoint_config.m_name;
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	for (std::size_t l_index = 0; l_index < l_requests.size(); ++l_index) {
		(void) send_content(s_admin, l_name, l_requests[l_index].m_reply_to, std::move(l_answers[l_index]), {});
	}
}

void cam::Environment::refuse_reserved_name(const std::string& p_name) {
	if (p_name == Admin::NAME) {
		throw std::invalid_argument(std::string("the name ") + Admin::NAME + " is reserved for the administration service");
	}
}

void cam::Environment::serve_adapters() {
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
		const std::lock_guard<std::mutex> l_serving(l_slot->m_serve_mutex);
		if (l_slot->m_closed) {
			continue;  // detached since
		}
		for (const auto& l_message: l_messages) {
			l_slot->m_adapter->receive(l_message);
		}
	}
}

void cam::Environment::close_adapters() {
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
//	Migration
//###############################################################

cam::transport::Result<void> cam::Environment::request_move(const Agent& p_agent, const std::string& p_environment_id,
															const transport::SendOptions& p_options) {
	if (is_offline()) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "move needs a transport");
	}
	if (p_agent.is_in_transit()) {
		return make_error(ErrorCategory::State, ErrorCode::InTransit, "agent already moving");
	}
	if (p_environment_id == m_id) {
		return make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget, "the agent is already in this environment");
	}
	if (!knows_environment(p_environment_id)) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, "unknown environment " + p_environment_id);
	}
	if (!AgentTypes::name_of(std::type_index(typeid(p_agent)))) {
		return make_error(ErrorCategory::Validation, ErrorCode::UnknownAgentType,
						  "agent type without a wire name: name it with CAM_AGENT_TYPE(T) or Environment::register_agent_type");
	}
	const std::lock_guard<std::mutex> l_lock(m_move_mutex);
	m_move_requests.push_back(MoveRequest{p_agent.get_id(), p_environment_id, p_options.m_priority});
	return {};
}

void cam::Environment::process_move_requests() {
	std::vector<MoveRequest> l_requests;
	{
		const std::lock_guard<std::mutex> l_lock(m_move_mutex);
		l_requests.swap(m_move_requests);
	}
	for (const auto& l_request: l_requests) {
		const AgentPointer l_agent = m_agent_collection.get(l_request.m_agent_id);
		if (!l_agent) {
			continue;
		}
		if (!m_endpoint) {
			l_agent->m_in_transit = false;
			continue;
		}
		// The offer goes through the endpoint that reaches the destination: the loopback for an environment of the process
		transport::Endpoint& l_endpoint = endpoint_for(l_request.m_target);
		Transit l_transit;
		l_transit.m_agent_id = l_request.m_agent_id;
		l_transit.m_target = l_request.m_target;
		l_transit.m_deadline = std::chrono::steady_clock::now() + l_endpoint.config().m_migration_timeout;
		l_transit.m_carried = l_agent->take_messages();

		const Agent& l_agent_ref = *l_agent;
		transport::AgentTransfer l_transfer;
		l_transfer.m_transfer_id = generate_uuid();
		l_transfer.m_type_name = AgentTypes::name_of(std::type_index(typeid(l_agent_ref))).value_or("");
		l_transfer.m_agent_id = l_agent->get_id().str();
		l_transfer.m_agent_name = l_agent->get_name();
		l_transfer.m_state_encoding = ContentEncoding::MessagePack;
		l_transfer.m_state = json::to_msgpack(l_agent->save_state());
		l_transfer.m_uses_observables = l_agent->is_using_observables();
		json l_observables = json::object();
		for (const auto& [l_key, l_value]: *l_agent->m_observables) {
			l_observables[l_key] = l_value;
		}
		l_transfer.m_observables = json::to_msgpack(l_observables);
		for (const auto& l_message: l_transit.m_carried) {
			const auto l_encoding = transport::wire_encoding(l_message->get_content(), {});
			auto l_bytes = l_encoding ? transport::encode_content(l_message->get_content(), l_encoding.value())
									  : transport::Result<std::vector<std::uint8_t>>(l_encoding.error());
			if (!l_bytes) {
				on_delivery_failure(l_bytes.error());
				continue;
			}
			transport::Envelope l_queued;
			l_queued.m_version_minor = transport::ENVELOPE_VERSION_MINOR;
			l_queued.m_kind = transport::EnvelopeKind::Message;
			l_queued.m_sender_environment = m_id;
			l_queued.m_origin_environment = l_message->get_sender_environment();
			l_queued.m_epoch = l_endpoint.epoch();
			l_queued.m_stream_kind = transport::StreamKind::In;
			l_queued.m_stream_target = l_request.m_target;
			l_queued.m_sender_agent = l_message->get_sender().str();
			l_queued.m_sender_name = l_message->get_sender_name();
			l_queued.m_target_kind = transport::TargetKind::Id;
			l_queued.m_target_id = l_agent->get_id().str();
			l_queued.m_content_encoding = l_encoding.value();
			l_queued.m_content = std::move(l_bytes.value());
			l_transfer.m_queue.push_back(std::move(l_queued));
		}
		const std::string l_transfer_id = l_transfer.m_transfer_id;
		transport::Envelope l_offer = l_endpoint.make_envelope(transport::EnvelopeKind::AgentOffer);
		l_offer.m_priority = l_request.m_priority;
		l_offer.m_payload = std::move(l_transfer);
		const auto l_offer_address = l_endpoint.address(transport::AddressKind::EnvAgent, l_request.m_target);
		if (const auto l_result = l_endpoint.enqueue(l_offer_address, std::move(l_offer)); !l_result) {
			restore_agent(l_transit, l_result.error());
			continue;
		}
		m_transits.emplace(l_transfer_id, std::move(l_transit));
	}
}

void cam::Environment::send_control(const transport::EnvelopeKind p_kind, const std::string& p_environment_id,
									const std::string& p_transfer_id, const AgentId& p_agent_id, const bool p_accepted,
									const std::string& p_reason) {
	transport::AgentControl l_control;
	l_control.m_transfer_id = p_transfer_id;
	l_control.m_agent_id = p_agent_id.str();
	l_control.m_accepted = p_accepted;
	l_control.m_reason = p_reason;
	transport::Endpoint& l_endpoint = endpoint_for(p_environment_id);
	transport::Envelope l_envelope = l_endpoint.make_envelope(p_kind);
	l_envelope.m_payload = std::move(l_control);
	// Decisions of the destination go to the origin's inbox; orders of the origin go to the destination's agent key.
	const bool l_to_origin = p_kind == transport::EnvelopeKind::AgentAccept || p_kind == transport::EnvelopeKind::AgentReject;
	const auto l_kind = l_to_origin ? transport::AddressKind::EnvIn : transport::AddressKind::EnvAgent;
	const auto l_address = l_endpoint.address(l_kind, p_environment_id);
	if (const auto l_result = l_endpoint.enqueue(l_address, std::move(l_envelope)); !l_result) {
		on_delivery_failure(l_result.error());
	}
}

void cam::Environment::restore_agent(const Transit& p_transit, const transport::Error& p_error) {
	if (const AgentPointer l_agent = m_agent_collection.get(p_transit.m_agent_id); l_agent) {
		// Messages carried by the offer come back first, then those received while leaving.
		const auto l_held = l_agent->take_messages();
		for (const auto& l_message: p_transit.m_carried) {
			l_agent->post(l_message);
		}
		for (const auto& l_message: l_held) {
			l_agent->post(l_message);
		}
		l_agent->m_in_transit = false;
	}
	m_endpoint->count_migration_failed();
	on_delivery_failure(p_error);
}

void cam::Environment::forward_messages(const AgentId& p_agent_id, const std::string& p_host,
										const std::vector<MessagePointer>& p_messages) {
	transport::Endpoint& l_endpoint = endpoint_for(p_host);
	for (const auto& l_message: p_messages) {
		if (enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, p_host), transport::TargetKind::Id, p_agent_id.str(),
							{}, false, l_message->get_sender().str(), l_message->get_sender_name(), l_message->get_content(), {},
							l_message->get_sender_environment())) {
			m_endpoint->count_forwarded();
		}
	}
}

void cam::Environment::expire_migrations() {
	const auto l_now = std::chrono::steady_clock::now();
	for (auto l_it = m_transits.begin(); l_it != m_transits.end();) {
		if (l_now >= l_it->second.m_deadline) {
			send_control(transport::EnvelopeKind::AgentAbort, l_it->second.m_target, l_it->first, l_it->second.m_agent_id, false, "timeout");
			restore_agent(l_it->second, make_error(ErrorCategory::Transport, ErrorCode::Timeout,
												   "no answer from " + l_it->second.m_target + " for agent " + l_it->second.m_agent_id.str()));
			l_it = m_transits.erase(l_it);
		} else {
			++l_it;
		}
	}
	for (auto l_it = m_arrivals.begin(); l_it != m_arrivals.end();) {
		if (l_now >= l_it->second.m_deadline) {
			m_endpoint->count_migration_failed();
			l_it = m_arrivals.erase(l_it);
		} else {
			++l_it;
		}
	}
	const std::uint64_t l_grace = m_endpoint->config().m_forward_grace_turns;
	for (auto l_it = m_moved_agents.begin(); l_it != m_moved_agents.end();) {
		if (m_boundary - l_it->second.m_boundary > l_grace) {
			l_it = m_moved_agents.erase(l_it);
		} else {
			++l_it;
		}
	}
}

void cam::Environment::apply_agent_offer(const transport::Envelope& p_envelope) {
	const auto* l_transfer = std::get_if<transport::AgentTransfer>(&p_envelope.m_payload);
	if (!l_transfer) {
		m_endpoint->count_rejected();
		return;
	}
	const std::string& l_origin = p_envelope.m_sender_environment;
	// No agent identifier here is longer than AgentId::CAPACITY: such a transfer is refused
	const auto l_agent_id = AgentId::parse(l_transfer->m_agent_id);
	if (!l_agent_id) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, AgentId(), false,
					 "agent identifier longer than 15 characters");
		m_endpoint->count_migration_failed();
		return;
	}
	// The name of the administration service is reserved: no agent takes it, even one that arrives
	if (l_transfer->m_agent_name == Admin::NAME) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 std::string("reserved name ") + Admin::NAME);
		m_endpoint->count_migration_failed();
		return;
	}
	const bool l_accepted = !m_accepted_agent_types || std::find(m_accepted_agent_types->begin(), m_accepted_agent_types->end(),
																	   l_transfer->m_type_name) != m_accepted_agent_types->end();
	const AgentTypes::Factory l_factory = l_accepted ? AgentTypes::factory_of(l_transfer->m_type_name) : AgentTypes::Factory();
	if (!l_factory) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 "unknown agent type " + l_transfer->m_type_name);
		m_endpoint->count_migration_failed();
		return;
	}
	if (m_arrivals.contains(l_transfer->m_transfer_id)) {
		return;  // the same offer twice: already answered
	}
	if (m_agent_collection.contains(*l_agent_id)) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 "agent already present");
		m_endpoint->count_migration_failed();
		return;
	}
	AgentPointer l_agent;
	try {
		l_agent = l_factory(l_transfer->m_agent_name);
		l_agent->set_environment(this);
		l_agent->set_identity(*l_agent_id, l_transfer->m_agent_name);
		l_agent->m_is_using_observables = l_transfer->m_uses_observables;
		if (!l_transfer->m_observables.empty()) {
			const json l_observables = json::from_msgpack(l_transfer->m_observables);
			for (const auto& [l_key, l_value]: l_observables.items()) {
				l_agent->m_observables->insert_or_assign(l_key, l_value);
			}
		}
		if (!l_transfer->m_state.empty()) {
			const auto l_state = transport::decode_content(l_transfer->m_state, l_transfer->m_state_encoding);
			const auto* l_json = l_state ? std::get_if<std::shared_ptr<const json>>(&l_state.value()) : nullptr;
			if (!l_json || !*l_json) {
				throw std::runtime_error(l_state ? "agent state is not a JSON value" : l_state.error().m_message);
			}
			l_agent->load_state(**l_json);
		}
	} catch (const std::exception& p_exception) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 std::string("invalid agent state: ") + p_exception.what());
		m_endpoint->count_migration_failed();
		return;
	}
	for (const auto& l_queued: l_transfer->m_queue) {
		auto l_content = transport::decode_content(l_queued.m_content, l_queued.m_content_encoding);
		const auto l_sender = AgentId::parse(l_queued.m_sender_agent);
		if (!l_content || !l_sender) {
			m_endpoint->count_rejected();
			continue;
		}
		l_agent->receive(make_message(*l_sender, l_queued.m_sender_name, *l_agent_id, std::move(l_content.value()),
									  l_queued.effective_sender_environment()));
	}
	PendingArrival l_arrival;
	l_arrival.m_agent = l_agent;
	l_arrival.m_origin = l_origin;
	l_arrival.m_deadline = std::chrono::steady_clock::now() + m_endpoint->config().m_accept_hold_timeout;
	m_arrivals.emplace(l_transfer->m_transfer_id, std::move(l_arrival));
	send_control(transport::EnvelopeKind::AgentAccept, l_origin, l_transfer->m_transfer_id, *l_agent_id, true, "");
}

void cam::Environment::apply_agent_control(const transport::Envelope& p_envelope) {
	using transport::EnvelopeKind;
	const auto* l_control = std::get_if<transport::AgentControl>(&p_envelope.m_payload);
	if (!l_control) {
		m_endpoint->count_rejected();
		return;
	}
	switch (p_envelope.m_kind) {
		case EnvelopeKind::AgentAccept:
		case EnvelopeKind::AgentReject: {
			const auto l_it = m_transits.find(l_control->m_transfer_id);
			if (l_it == m_transits.end() || l_it->second.m_target != p_envelope.m_sender_environment) {
				m_endpoint->count_stale_control();
				return;
			}
			const Transit l_transit = std::move(l_it->second);
			m_transits.erase(l_it);
			if (p_envelope.m_kind == EnvelopeKind::AgentReject) {
				const bool l_unknown_type = l_control->m_reason.rfind("unknown agent type", 0) == 0;
				restore_agent(l_transit, make_error(ErrorCategory::Routing, l_unknown_type ? ErrorCode::UnknownAgentType : ErrorCode::InvalidTarget,
													"move refused by " + l_transit.m_target + ": " + l_control->m_reason));
				return;
			}
			send_control(EnvelopeKind::AgentCommit, l_transit.m_target, l_control->m_transfer_id, l_transit.m_agent_id, true, "");
			if (const AgentPointer l_agent = m_agent_collection.get(l_transit.m_agent_id); l_agent) {
				const auto l_held = l_agent->take_messages();
				m_agent_collection.remove(l_transit.m_agent_id);
				forward_messages(l_transit.m_agent_id, l_transit.m_target, l_held);
			}
			endpoint_for(l_transit.m_target).set_agent_location(l_transit.m_agent_id.str(), l_transit.m_target);
			m_moved_agents[l_transit.m_agent_id] = MovedAgent{l_transit.m_target, m_boundary};
			m_endpoint->count_migration_completed();
			return;
		}
		case EnvelopeKind::AgentCommit:
		case EnvelopeKind::AgentAbort: {
			const auto l_it = m_arrivals.find(l_control->m_transfer_id);
			if (l_it == m_arrivals.end() || l_it->second.m_origin != p_envelope.m_sender_environment) {
				m_endpoint->count_stale_control();
				return;
			}
			const PendingArrival l_arrival = std::move(l_it->second);
			m_arrivals.erase(l_it);
			if (p_envelope.m_kind == EnvelopeKind::AgentAbort) {
				m_endpoint->count_migration_failed();
				return;
			}
			l_arrival.m_agent->reset();  // setup runs again on arrival (C#: MustRunSetup)
			m_agent_collection.insert(l_arrival.m_agent);
			m_moved_agents.erase(l_arrival.m_agent->get_id());
			m_endpoint->set_agent_location(l_arrival.m_agent->get_id().str(), m_id);
			transport::DirectoryEvent l_event;
			l_event.m_event = transport::DirectoryEventKind::AgentMoved;
			l_event.m_agent_id = l_arrival.m_agent->get_id().str();
			l_event.m_agent_name = l_arrival.m_agent->get_name();
			l_event.m_environment_id = m_id;
			l_event.m_previous_environment_id = l_arrival.m_origin;
			publish_directory(l_event);
			m_endpoint->count_migration_completed();
			return;
		}
		default:
			m_endpoint->count_rejected();
			return;
	}
}

