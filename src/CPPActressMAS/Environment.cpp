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

#include <CPPActressMAS/Environment.h>

#include <algorithm>
#include <limits>
#include <random>
#include <shared_mutex>
#include <stdexcept>
#include <thread>

#include <CPPActressMAS/Agent.h>
#include <CPPActressMAS/detail/Admin.h>
#include <CPPActressMAS/detail/RecyclingAllocator.hpp>
#include <CPPActressMAS/transport/codec/ContentCodec.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/util/Identifier.h>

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

} // namespace

cam::Environment::Environment(const int p_no_turns, const EnvironmentMasMode& p_mode,
							  const int p_delay_after_turn, const unsigned int p_seed) :
		Environment(EnvironmentConfig{.m_turns = p_no_turns, .m_mode = p_mode, .m_delay_after_turn = p_delay_after_turn, .m_seed = p_seed}) {
}

cam::Environment::Environment(const EnvironmentConfig& p_config) :
		m_no_turns(p_config.m_turns),
		m_delay_after_turn(p_config.m_delay_after_turn),
		m_agent_collection(p_config.m_mode, p_config.m_seed.value_or(std::random_device()()), p_config.m_random,
						   p_config.m_run_setup_separately),
		m_host(*this),
		m_member(m_host, m_agent_collection.m_agents_mutex, p_config.m_network, p_config.m_endpoint, transport::PresenceKind::Environment),
		m_accepted_agent_types(p_config.m_accepted_agent_types),
		m_boundary(0),
		m_stop_if_empty(p_config.m_stop_if_empty),
		m_admin(p_config.m_admin),
		m_admin_rights(p_config.m_admin_rights) {
}

cam::Environment::~Environment() {
	m_member.close_adapters();
	m_member.cancel_asks();
	if (m_member.m_endpoint) {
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
	if (m_member.announces_agents()) {
		m_member.announce_agent(transport::DirectoryEventKind::AgentRemoved, l_id, p_agent->get_name());
	}
}

void cam::Environment::retire(Agent& p_agent) {
	const std::uint8_t l_old = p_agent.m_state.fetch_or(Agent::DEAD, std::memory_order_relaxed);
	if ((l_old & Agent::DEAD) != 0) {
		return;
	}
	// Out of the order of a Parallel environment at once, as Stop removes the agent from the dictionary of the C#
	m_agent_collection.leave_parallel_order(p_agent);
	// Counted once, and only while the agent is in the collection (an agent not yet inserted is counted at insertion)
	if ((l_old & Agent::INSERTED) != 0) {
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
	// An agent that left and waits for the proof of its start: its messages wait with it, then follow it or stay here
	if (Agent* const l_frozen = m_agent_collection.get_frozen(p_receiver_id)) {
		if (!l_frozen->is_dead()) {
			l_frozen->receive(make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), {}));
		}
		return {};
	}
	// An adapter, the reply address of a request made here, or an agent of another environment
	return m_member.send(p_sender_id, p_sender_name, p_receiver_id, p_content, p_options);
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
	return Member::make_message(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_sender_environment);
}

bool cam::Environment::deliver_local(const AgentId& p_sender_id, const std::string& p_sender_name,
									 const AgentId& p_receiver_id, MessageContent p_content, const std::string& p_sender_environment) const {
	Agent* l_agent = m_agent_collection.find(p_receiver_id);
	const AgentPointer l_pending = l_agent ? nullptr : m_agent_collection.get_pending(p_receiver_id);
	if (l_pending) {
		l_agent = l_pending.get();
	}
	// An agent waiting for the proof of its start: the message waits with it
	if (!l_agent) {
		l_agent = m_agent_collection.get_frozen(p_receiver_id);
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
										 const std::string& p_sender_environment,
										 const std::unordered_set<AgentId>* p_skip) const {
	// Each receiver is served once the next one is known: the last one takes the content without a copy. In Parallel mode
	// the order of the dictionary of the C# (AllAgents), the agents added included; otherwise the agents added and not
	// inserted yet come last, as in the order of addition of the C#
	const auto l_order = m_agent_collection.has_parallel_order() ? m_agent_collection.parallel_order() : nullptr;
	const std::vector<AgentPointer> l_pending = l_order ? std::vector<AgentPointer>{} : m_agent_collection.pending_agents();
	const AgentId* l_last_id = nullptr;
	const AgentPointer* l_last_agent = nullptr;
	const auto l_visit = [&](const AgentId& p_id, const AgentPointer& p_agent) {
		if ((p_include_sender || p_id != p_sender_id) && !p_agent->is_dead() && (!p_skip || !p_skip->contains(p_id))) {
			if (l_last_agent) {
				(*l_last_agent)->receive(make_message(p_sender_id, p_sender_name, *l_last_id, MessageContent(p_content), p_sender_environment));
			}
			l_last_id = &p_id;
			l_last_agent = &p_agent;
		}
	};
	if (l_order) {
		for (const auto& l_agent: *l_order) {
			l_visit(l_agent->get_id(), l_agent);
		}
	} else {
		for (auto& [l_id, l_agent]: m_agent_collection.m_agents) {
			l_visit(l_id, l_agent);
		}
		for (const auto& l_agent: l_pending) {
			l_visit(l_agent->get_id(), l_agent);
		}
	}
	if (l_last_agent) {
		(*l_last_agent)->receive(make_message(p_sender_id, p_sender_name, *l_last_id, std::move(p_content), p_sender_environment));
	}
}

bool cam::Environment::deliver_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
									   const std::string& p_receiver_name, MessageContent p_content, const bool p_is_fragment,
									   const bool p_first_only, const std::string& p_sender_environment,
									   const std::unordered_set<AgentId>* p_skip) const {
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
		Agent* const l_first = find_first_agent(p_receiver_name, p_is_fragment, l_hold, p_skip);
		if (!l_first) {
			// No agent of that name: the first adapter of that name
			return m_member.deliver_to_adapters_by_name(p_sender_id, p_sender_name, p_receiver_name, p_content, p_is_fragment, true, p_sender_environment);
		}
		l_first->receive(make_message(p_sender_id, p_sender_name, l_first->get_id(), std::move(p_content), p_sender_environment));
		return true;
	}
	// The adapters of that name take a copy; then every matching agent: each receiver is served once the next one is known,
	// the last one takes the content without a copy; the agents added and not inserted yet come last, as in the order of
	// addition of the C#
	const bool l_adapters = m_member.deliver_to_adapters_by_name(p_sender_id, p_sender_name, p_receiver_name, p_content, p_is_fragment, false,
																 p_sender_environment);
	const AgentId* l_last_id = nullptr;
	Agent* l_last_agent = nullptr;
	const auto l_visit = [&](const AgentId& p_id, Agent* p_agent) {
		if (!p_agent || p_agent->is_dead() || (p_skip && p_skip->contains(p_id))) {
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
	return m_member.send_to_network(p_is_fragment ? transport::TargetKind::Fragment : transport::TargetKind::Name, p_receiver_name,
									p_first_only, p_sender_id, p_sender_name, p_content, p_options);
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
	return m_member.send_to_network(transport::TargetKind::Broadcast, {}, false, p_sender_id, p_sender_name, p_content, p_options);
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
	auto [l_address, l_reply] = m_member.open_ask(p_timeout);
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	if (auto l_sent = send_content(l_address, s_no_name, p_receiver_id, std::move(p_content), p_options); !l_sent) {
		m_member.fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::ask_by_name(const std::string& p_receiver_name, MessageContent p_content, const std::chrono::milliseconds p_timeout,
							  const transport::SendOptions& p_options) const {
	auto [l_address, l_reply] = m_member.open_ask(p_timeout);
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	// With the local scope, no agent, adapter nor service of that name means no reply: said at once rather than at the
	// deadline
	if (p_options.m_scope == transport::Scope::Local && find_agents(p_receiver_name, false, true).empty() && p_receiver_name != Admin::NAME && !m_member.has_named_adapter(p_receiver_name)) {
		m_member.fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, "no agent named " + p_receiver_name));
		return std::move(l_reply);
	}
	if (auto l_sent = send_content_by_name(l_address, s_no_name, p_receiver_name, std::move(p_content), false, true, p_options); !l_sent) {
		m_member.fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::ask_environment(const std::string& p_environment_id, json p_request, const std::chrono::milliseconds p_timeout,
								  const transport::SendOptions& p_options) const {
	return m_member.ask_environment(p_environment_id, std::move(p_request), p_timeout, p_options);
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
	const std::string& l_name = m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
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
		l_facts.m_id = m_member.m_id;
		l_facts.m_name = m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
		l_facts.m_namespace = m_member.m_network.m_namespace;
		l_facts.m_node = m_member.m_endpoint && m_member.m_endpoint->transport() ? m_member.m_endpoint->transport()->node_id() : std::string();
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
		// In the order of addition in every mode, the agents added and not inserted yet last: the administration channel
		// has no counterpart in the C#, whose dictionary order only all_agents() follows
		std::vector<AgentPointer> l_agents;
		for (const auto& [l_id, l_agent]: m_agent_collection.m_agents) {
			if (!l_agent->is_dead()) {
				l_agents.push_back(l_agent);
			}
		}
		for (const auto& l_agent: m_agent_collection.pending_agents()) {
			if (!l_agent->is_dead()) {
				l_agents.push_back(l_agent);
			}
		}
		return Admin::agents(l_agents, p_request.value("observables", false));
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
	if (p_operation == "stop") {
		stop();
		return Admin::done(p_operation, p_request);
	}
	if (p_operation == "create") {
		// An environment of the program, made by its factory; a name already online would make two of that name
		const std::string l_name = p_request["name"].get<std::string>();
		if (!m_environment_factory) {
			return Admin::error(p_operation, "this program creates no environment");
		}
		const std::string& l_own = m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
		if (l_name == l_own || std::ranges::any_of(environments(), [&l_name](const auto& p_info) { return p_info.m_online && p_info.m_name == l_name; })) {
			return Admin::error(p_operation, "an environment of this name is online");
		}
		try {
			m_environment_factory(l_name);
		} catch (const std::exception& p_exception) {
			return Admin::error(p_operation, std::string("the environment could not be created: ") + p_exception.what());
		}
		return Admin::done(p_operation, p_request);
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

void cam::Environment::start() {
	// The network of the configuration connects at the first start(), before any turn, in place of the
	// loopback joined without configuration; a failure is retried at the next one. Without configuration, the loopback
	// of the process
	if (m_member.m_connect_on_start && (!m_member.m_endpoint || m_member.m_implicit_loopback)) {
		if (const auto l_result = connect(); !l_result) {
			throw transport::TransportError(l_result.error());
		}
	} else if (m_member.m_join_loopback_on_start && !m_member.m_endpoint) {
		m_member.join_loopback();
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
				if (ended_empty()) {
					break;
				}
				continue;
			}
			run_turn(l_turn++);
			if (p_no_turns != 0 && l_turn >= p_no_turns) {
				break;
			}
			process_buffers();
			if (ended_empty()) {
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
	// Ended by stop(): a confirmation already received brings its agent in; an arrival still waiting for its own will
	// never be applied, so it is released and counted now, not at the disconnect (its origin hears it below)
	if (m_stop_requested.load() && m_member.m_endpoint) {
		m_member.apply_incoming();
		for (const auto& [l_transfer_id, l_arrival]: m_arrivals) {
			release_arrival(l_transfer_id, l_arrival, "the destination stopped");
		}
		m_arrivals.clear();
		settle_departures();
	}
	// What the last boundary queued leaves before the end: the answers of the channel, the one to "stop" among them
	if (m_member.m_endpoint) {
		m_member.flush_outbox();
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
		if (!m_stop_if_empty) {
			return true;
		}
		// An agent kept apart until the proof of its start keeps an environment that ends when empty going, as an
		// agent in its offer does
		if (m_agent_collection.frozen_count() == 0) {
			return false;
		}
	}
	if (!m_paused.load()) {
		return false;
	}
	const std::lock_guard<std::mutex> l_lock(m_pause_mutex);
	return m_paused && m_steps == 0;
}

bool cam::Environment::ended_empty() const {
	return m_stop_if_empty && m_agent_collection.count() == 0 && m_agent_collection.frozen_count() == 0;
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
	m_member.m_idle = true;
	while (!m_stop_requested.load()) {
		// What arrived before the flag was raised, or since the last wake; what was queued from outside leaves now
		process_buffers();
		if (m_member.m_endpoint) {
			m_member.flush_outbox();
		}
		if (!held()) {
			break;
		}
		m_member.wait(next_deadline(), m_stop_requested);
	}
	m_member.m_idle = false;
}

void cam::Environment::wake() const {
	m_member.wake();
}

std::optional<std::chrono::steady_clock::time_point> cam::Environment::next_deadline() const {
	// The requests and the held envelopes of the member, then the migrations under way
	std::optional<std::chrono::steady_clock::time_point> l_next = m_member.next_deadline();
	const auto l_keep = [&l_next](const std::chrono::steady_clock::time_point p_deadline) {
		if (!l_next || p_deadline < *l_next) {
			l_next = p_deadline;
		}
	};
	for (const auto& [l_transfer, l_transit]: m_transits) {
		l_keep(l_transit.m_deadline);
		if (l_transit.m_confirming) {
			l_keep(l_transit.m_retry);
		}
	}
	for (const auto& [l_transfer, l_arrival]: m_arrivals) {
		l_keep(l_arrival.m_deadline);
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
	// In Parallel mode the order of the dictionary of the C# (AllAgents: its Keys), the agents added included
	std::vector<AgentId> l_agents;
	l_agents.reserve(m_agent_collection.m_agents.size());
	if (m_agent_collection.has_parallel_order()) {
		const auto l_order = m_agent_collection.parallel_order();  // kept: another thread may replace the cached copy
		for (const auto& l_agent: *l_order) {
			if (!l_agent->is_dead()) {
				l_agents.push_back(l_agent->get_id());
			}
		}
		return l_agents;
	}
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
	// The living agents whose name matches, in their order; the agents added and not inserted yet come last. A fragment
	// in Parallel mode: the order of the dictionary of the C# (FilteredAgents filters AllAgents); an exact name has no
	// order in the C#, where names are unique
	std::vector<AgentId> l_found;
	const auto l_matches = [&](const Agent& p_agent) {
		const std::string& l_name = p_agent.get_name();
		return !p_agent.is_dead() && (p_is_fragment ? l_name.find(p_name) != std::string::npos : l_name == p_name);
	};
	if (p_is_fragment && m_agent_collection.has_parallel_order()) {
		const auto l_order = m_agent_collection.parallel_order();  // kept: another thread may replace the cached copy
		for (const auto& l_agent: *l_order) {
			if (l_matches(*l_agent)) {
				l_found.push_back(l_agent->get_id());
			}
		}
		return l_found;
	}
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

cam::Agent* cam::Environment::find_first_agent(const std::string& p_name, const bool p_is_fragment,
											   AgentPointer& p_hold, const std::unordered_set<AgentId>* p_skip) const {
	// The collection holds its agents under the lock of the caller: a raw pointer, without a count of references
	const auto& l_agents = m_agent_collection.m_agents;
	const auto l_skipped = [p_skip](const AgentId& p_id) { return p_skip && p_skip->contains(p_id); };
	if (p_is_fragment && m_agent_collection.has_parallel_order()) {
		// The first of FilteredAgents in the order of the dictionary of the C#, the agents added included: p_hold keeps it
		const auto l_order = m_agent_collection.parallel_order();  // kept: another thread may replace the cached copy
		for (const auto& l_agent: *l_order) {
			if (!l_agent->is_dead() && !l_skipped(l_agent->get_id()) &&
				l_agent->get_name().find(p_name) != std::string::npos) {
				p_hold = l_agent;
				return p_hold.get();
			}
		}
		return nullptr;
	}
	if (p_is_fragment) {
		for (const auto& [l_id, l_agent]: l_agents) {
			if (!l_agent->is_dead() && !l_skipped(l_id) && l_agent->get_name().find(p_name) != std::string::npos) {
				return l_agent.get();
			}
		}
	} else {
		// The index gives the agents of the name without a scan; the first one has the smallest position in the collection
		auto l_first = l_agents.end();
		const auto [l_begin, l_end] = m_agent_collection.m_agents_by_name.equal_range(p_name);
		for (auto l_it = l_begin; l_it != l_end; ++l_it) {
			const auto l_agent = l_agents.find(l_it->second);
			if (l_agent != l_agents.end() && !l_agent->second->is_dead() && !l_skipped(l_agent->first) &&
				(l_first == l_agents.end() || l_agent < l_first)) {
				l_first = l_agent;
			}
		}
		if (l_first != l_agents.end()) {
			return l_first->second.get();
		}
	}
	// The agents added and not inserted yet come from a copy of their list: p_hold keeps the one found alive
	for (const auto& l_agent: p_is_fragment ? m_agent_collection.pending_agents() : m_agent_collection.pending_named(p_name)) {
		if (!l_agent->is_dead() && !l_skipped(l_agent->get_id()) &&
			(!p_is_fragment || l_agent->get_name().find(p_name) != std::string::npos)) {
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
	// In Parallel mode the order of the dictionary of the C# (its Keys), the agents added included
	if (m_agent_collection.has_parallel_order()) {
		const auto l_order = m_agent_collection.parallel_order();  // kept: another thread may replace the cached copy
		for (const auto& l_agent: *l_order) {
			l_visit(*l_agent);
		}
		return l_observable_agent_list;
	}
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
	if (m_member.m_endpoint) {
		m_member.flush_outbox();
	}
	if (m_delay_after_turn) {
		std::this_thread::sleep_for(std::chrono::milliseconds(m_delay_after_turn));
	}
	turn_finished(p_turn);
}

void cam::Environment::process_buffers() {
	++m_boundary;
	m_member.expire_asks();
	if (!m_member.m_endpoint) {
		// Offline (disconnected, or the loopback could not be joined): the service and the adapters are served all the same
		m_agent_collection.process_buffers();
		serve_admin();
		m_member.serve_adapters();
		return;
	}
	m_member.apply_incoming();
	expire_migrations();
	const auto l_changes = m_agent_collection.process_buffers(m_member.announces_agents());
	for (const auto& [l_id, l_name]: l_changes.m_removed) {
		m_member.announce_agent(transport::DirectoryEventKind::AgentRemoved, l_id, l_name);
	}
	for (const auto& [l_id, l_name]: l_changes.m_added) {
		m_member.announce_agent(transport::DirectoryEventKind::AgentAdded, l_id, l_name);
	}
	serve_admin();
	m_member.serve_adapters();
}

//###############################################################
//	Transport
//###############################################################

cam::transport::Result<void> cam::Environment::connect() {
	return m_member.connect();
}

cam::transport::Result<void>
cam::Environment::connect(std::shared_ptr<transport::Transport> p_transport, transport::EndpointConfig p_config) {
	return m_member.connect(std::move(p_transport), std::move(p_config));
}

cam::transport::Result<void> cam::Environment::set_network(NetworkConfig p_network) {
	return m_member.set_network(std::move(p_network));
}

cam::transport::Result<void> cam::Environment::disconnect() {
	return m_member.disconnect();
}

void cam::Environment::before_detach() {
	{
		const std::lock_guard<std::mutex> l_lock(m_move_mutex);
		for (const auto& l_request: m_move_requests) {
			if (const AgentPointer l_agent = m_agent_collection.get(l_request.m_agent_id); l_agent) {
				l_agent->m_in_transit = false;
			}
		}
		m_move_requests.clear();
	}
	// Sent before the transport goes: a last confirmation, the releases
	for (const auto& [l_transfer_id, l_transit]: m_transits) {
		if (!l_transit.m_confirming) {
			restore_agent(l_transit,
						  make_error(ErrorCategory::State, ErrorCode::NotConnected, "disconnected during the move"));
			continue;
		}
		// The destination may have started the agent: it leaves, never to run in two places
		send_control(transport::EnvelopeKind::AgentCommit, l_transit.m_target, l_transfer_id, l_transit.m_agent_id,
					 true, "", 0, l_transit.m_delivered);
		complete_departure(l_transit, make_error(ErrorCategory::State, ErrorCode::NotConnected,
												 "disconnected before " + l_transit.m_target + " proved that agent " +
														 l_transit.m_agent_id.str() + " started there"));
	}
	m_transits.clear();
	for (const auto& [l_transfer_id, l_arrival]: m_arrivals) {
		release_arrival(l_transfer_id, l_arrival, "the destination disconnected");
	}
	m_arrivals.clear();
	m_concluded_arrivals.clear();
	// A new connection numbers its streams again, under new epochs
	m_network_positions.clear();
	m_arrived_positions.clear();
}

bool cam::Environment::is_connected() const {
	return m_member.is_connected();
}

std::vector<cam::transport::EnvironmentInfo> cam::Environment::environments() const {
	return m_member.environments();
}

cam::transport::Statistics cam::Environment::statistics() const {
	return m_member.statistics();
}

void cam::Environment::list_present_agents(std::vector<std::pair<std::string, std::string>>& p_agents) const {
	p_agents.reserve(m_agent_collection.m_agents.size());
	for (const auto& [l_id, l_agent]: m_agent_collection.m_agents) {
		if (!l_agent->is_dead()) {
			p_agents.emplace_back(l_id.str(), l_agent->get_name());
		}
	}
}

void cam::Environment::apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from) {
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
				m_member.learn_reply_route(*l_sender, l_origin);
				if (p_envelope.m_target_id == m_member.m_id) {
					// The machine or the network, by the transport it came through
					const bool l_machine = p_from.transport() && p_from.transport()->capabilities().m_machine_only;
					answer_admin(*l_sender, p_envelope, l_machine ? m_admin_rights.m_machine : m_admin_rights.m_network);
				} else {
					m_member.m_endpoint->count_rejected();
				}
				break;
			}
			const auto l_target = AgentId::parse(p_envelope.m_target_id);
			if (!l_sender || !l_target) {
				m_member.m_endpoint->count_rejected();
				break;
			}
			// A sender the directory does not know (the reply address of a request from outside): its replies go back
			// to the environment its message came from
			m_member.learn_reply_route(*l_sender, l_origin);
			// An agent waiting for the proof of its start is delivered as one of the agents: the message waits with it
			if (p_envelope.m_target_kind == TargetKind::Id && !m_agent_collection.contains(*l_target) &&
				!m_agent_collection.get_frozen(*l_target)) {
				// The reply to a request from outside made here
				if (m_member.m_ask_count.load() != 0) {
					if (auto l_reply = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding); l_reply) {
						if (m_member.reply_to_ask(*l_sender, p_envelope.m_sender_name, *l_target, l_reply.value(), l_origin)) {
							break;
						}
					}
				}
				// An adapter of this environment
				if (m_member.m_adapter_count.load() != 0) {
					if (auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding); l_content) {
						if (m_member.deliver_to_adapter(*l_sender, p_envelope.m_sender_name, *l_target, l_content.value(), l_origin)) {
							break;
						}
					}
				}
				if (const auto l_moved = m_moved_agents.find(*l_target); l_moved != m_moved_agents.end()) {
					// The agent left recently and the sender's directory lags behind: forward the bytes as they
					// came to its new host.
					transport::SendOptions l_options;
					l_options.m_priority = p_envelope.m_priority;
					transport::Endpoint& l_endpoint = m_member.endpoint_for(l_moved->second.m_host);
					if (m_member.enqueue_message(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, l_moved->second.m_host), TargetKind::Id,
												 p_envelope.m_target_id, {}, false, p_envelope.m_sender_agent, p_envelope.m_sender_name,
												 std::move(p_envelope.m_content), p_envelope.m_content_encoding, l_options, l_origin)) {
						m_member.m_endpoint->count_forwarded();
					}
				} else {
					m_member.m_endpoint->count_unknown_destination();
				}
				break;
			}
			// The content is decoded once here, at the turn boundary, for every local receiver.
			auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding);
			if (!l_content) {
				m_member.m_endpoint->count_rejected();
				on_delivery_failure(l_content.error());
				break;
			}
			const std::string& l_sender_name = p_envelope.m_sender_name;
			// A message of network scope: an agent arrived here that got it at its origin does not get it again
			const bool l_network_scope = p_envelope.m_stream_kind == transport::StreamKind::All;
			const auto l_skip = l_network_scope ? already_delivered(p_envelope) : std::unordered_set<AgentId>{};
			const std::unordered_set<AgentId>* const l_skipped = l_skip.empty() ? nullptr : &l_skip;
			switch (p_envelope.m_target_kind) {
				case TargetKind::Id:
					deliver_local(*l_sender, l_sender_name, *l_target, std::move(l_content.value()), l_origin);
					break;
				case TargetKind::Name:
				case TargetKind::Fragment:
					deliver_by_name(*l_sender, l_sender_name, p_envelope.m_target_name, std::move(l_content.value()),
									p_envelope.m_target_kind == TargetKind::Fragment, p_envelope.m_first_only, l_origin,
									l_skipped);
					break;
				case TargetKind::Broadcast:
					deliver_broadcast(*l_sender, l_sender_name, std::move(l_content.value()), false, l_origin,
									  l_skipped);
					break;
				case TargetKind::Environment:
				default:
					m_member.m_endpoint->count_rejected();
					break;
			}
			if (l_network_scope) {
				note_network_position(p_envelope);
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
		case EnvelopeKind::AgentCommitted:
			apply_agent_control(p_envelope);
			break;
		default:
			// Queries and replies belong to transports with request/reply.
			m_member.m_endpoint->count_rejected();
			break;
	}
}

//###############################################################
//	Adapters
//###############################################################

cam::transport::Result<void> cam::Environment::adapter_send(const AgentId& p_adapter_id, const std::string& p_adapter_name,
															const AgentId& p_receiver_id, MessageContent p_content) {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return send_content(p_adapter_id, p_adapter_name, p_receiver_id, std::move(p_content), {});
}

cam::transport::Result<void> cam::Environment::adapter_send_by_name(const AgentId& p_adapter_id, const std::string& p_adapter_name,
																	const std::string& p_receiver_name, MessageContent p_content) {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	// Offline, the environment knows every agent and adapter: a name nobody has is refused, so that the adapter counts
	// it (the send of an agent drops it, as in C#)
	if (m_member.is_offline()) {
		if (!deliver_by_name(p_adapter_id, p_adapter_name, p_receiver_name, std::move(p_content), false, true)) {
			const std::string l_error = "no agent named " + p_receiver_name;
			return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination, l_error);
		}
		return {};
	}
	// Here and in the other environments, where the name may be: the adapter of a client has no agent of its own
	transport::SendOptions l_options;
	l_options.m_scope = transport::Scope::Network;
	return send_content_by_name(p_adapter_id, p_adapter_name, p_receiver_name, std::move(p_content), false, true, l_options);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::adapter_ask(const AgentId& p_receiver_id, MessageContent p_content, const std::chrono::milliseconds p_timeout) {
	return ask(p_receiver_id, std::move(p_content), p_timeout);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Environment::adapter_ask_by_name(const AdminRole p_role, const std::string& p_receiver_name, MessageContent p_content,
									  const std::chrono::milliseconds p_timeout) {
	// The reply address of an ask is not the id of the adapter: the administration service is given its role here
	if (p_receiver_name == Admin::NAME) {
		auto [l_address, l_reply] = m_member.open_ask(p_timeout);
		deliver_to_admin(l_address, std::move(p_content), p_role);
		return std::move(l_reply);
	}
	transport::SendOptions l_options;
	{
		const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
		l_options.m_scope = m_member.is_offline() ? transport::Scope::Local : transport::Scope::Network;
	}
	return ask_by_name(p_receiver_name, std::move(p_content), p_timeout, l_options);
}

cam::transport::Result<cam::AgentId> cam::Environment::attach(std::shared_ptr<Adapter> p_adapter, const AdminRole p_role) {
	return m_member.attach(std::move(p_adapter), p_role);
}

cam::transport::Result<void> cam::Environment::detach(const std::string& p_name) {
	return m_member.detach(p_name);
}

cam::AdminRole cam::Environment::admin_role_of(const AgentId& p_sender_id) const {
	// An adapter has the role it was attached with; an agent, or the program, acts
	return m_member.adapter_role(p_sender_id).value_or(AdminRole::Act);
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
	const std::string& l_name = m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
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

//###############################################################
//	Migration
//###############################################################

cam::transport::Result<void> cam::Environment::request_move(const Agent& p_agent, const std::string& p_environment_id,
															const transport::SendOptions& p_options) {
	if (m_member.is_offline()) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "move needs a transport");
	}
	if (p_agent.is_in_transit()) {
		return make_error(ErrorCategory::State, ErrorCode::InTransit, "agent already moving");
	}
	if (p_environment_id == m_member.m_id) {
		return make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget, "the agent is already in this environment");
	}
	// A client hosts no agent: moved to as to an unknown environment
	if (!m_member.knows_environment(p_environment_id) || m_member.is_client(p_environment_id)) {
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
		if (!m_member.m_endpoint) {
			l_agent->m_in_transit = false;
			continue;
		}
		// The offer goes through the endpoint that reaches the destination: the loopback for an environment of the process
		transport::Endpoint& l_endpoint = m_member.endpoint_for(l_request.m_target);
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
			l_queued.m_sender_environment = m_member.m_id;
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
									const std::string& p_reason, const std::uint32_t p_hold_ms,
									const std::vector<transport::StreamPosition>& p_delivered) {
	transport::AgentControl l_control;
	l_control.m_transfer_id = p_transfer_id;
	l_control.m_agent_id = p_agent_id.str();
	l_control.m_accepted = p_accepted;
	l_control.m_reason = p_reason;
	l_control.m_hold_ms = p_hold_ms;
	l_control.m_delivered = p_delivered;
	transport::Endpoint& l_endpoint = m_member.endpoint_for(p_environment_id);
	transport::Envelope l_envelope = l_endpoint.make_envelope(p_kind);
	l_envelope.m_payload = std::move(l_control);
	// Decisions of the destination go to the origin's inbox; orders of the origin go to the destination's agent key.
	const bool l_to_origin = p_kind == transport::EnvelopeKind::AgentAccept ||
							 p_kind == transport::EnvelopeKind::AgentReject ||
							 p_kind == transport::EnvelopeKind::AgentCommitted;
	const auto l_kind = l_to_origin ? transport::AddressKind::EnvIn : transport::AddressKind::EnvAgent;
	const auto l_address = l_endpoint.address(l_kind, p_environment_id);
	if (const auto l_result = l_endpoint.enqueue(l_address, std::move(l_envelope)); !l_result) {
		on_delivery_failure(l_result.error());
	}
}

std::vector<cam::transport::StreamPosition> cam::Environment::delivered_positions() const {
	std::vector<transport::StreamPosition> l_positions;
	l_positions.reserve(m_network_positions.size() + 2);
	for (const auto& [l_key, l_position]: m_network_positions) {
		l_positions.push_back(l_position);
	}
	// Its own messages of network scope reach its agents when they are sent: as far as each of its endpoints numbered
	for (const transport::Endpoint* l_endpoint: {m_member.m_endpoint.get(), m_member.m_loopback_endpoint.get()}) {
		if (l_endpoint) {
			const auto l_sequence = l_endpoint->last_sequence(l_endpoint->address(transport::AddressKind::AllIn));
			if (l_sequence != 0) {
				l_positions.push_back({m_member.m_id, l_endpoint->epoch(), l_sequence});
			}
		}
	}
	return l_positions;
}

void cam::Environment::note_network_position(const transport::Envelope& p_envelope) {
	const std::string l_key = p_envelope.m_sender_environment + '|' + std::to_string(p_envelope.m_epoch);
	auto& l_position = m_network_positions[l_key];
	if (l_position.m_environment_id.empty()) {
		l_position = {p_envelope.m_sender_environment, p_envelope.m_epoch, p_envelope.m_sequence};
	} else if (p_envelope.m_sequence > l_position.m_sequence) {
		l_position.m_sequence = p_envelope.m_sequence;
	}
}

std::unordered_set<cam::AgentId> cam::Environment::already_delivered(const transport::Envelope& p_envelope) const {
	std::unordered_set<AgentId> l_agents;
	for (const auto& [l_agent_id, l_arrived]: m_arrived_positions) {
		for (const auto& l_position: l_arrived.m_positions) {
			if (l_position.m_environment_id == p_envelope.m_sender_environment &&
				l_position.m_epoch == p_envelope.m_epoch && p_envelope.m_sequence <= l_position.m_sequence) {
				l_agents.insert(l_agent_id);
				break;
			}
		}
	}
	return l_agents;
}

void cam::Environment::restore_agent(const Transit& p_transit, const transport::Error& p_error) {
	// Kept apart once accepted: back at its place among the agents; still among them during the offer
	AgentPointer l_agent = m_agent_collection.thaw(p_transit.m_agent_id);
	if (!l_agent) {
		l_agent = m_agent_collection.get(p_transit.m_agent_id);
	}
	if (l_agent) {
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
	m_member.m_endpoint->count_migration_failed();
	on_delivery_failure(p_error);
}

void cam::Environment::settle_departures() {
	// What the last reading decided leaves first: the releases, the confirmations
	m_member.flush_outbox();
	// An offer not answered yet is withdrawn: its agent stays here
	for (auto l_it = m_transits.begin(); l_it != m_transits.end();) {
		if (l_it->second.m_confirming) {
			++l_it;
			continue;
		}
		const Transit l_transit = std::move(l_it->second);
		send_control(transport::EnvelopeKind::AgentAbort, l_transit.m_target, l_it->first, l_transit.m_agent_id, false,
					 "the origin stopped");
		l_it = m_transits.erase(l_it);
		restore_agent(l_transit, make_error(ErrorCategory::State, ErrorCode::Cancelled,
											"stopped before " + l_transit.m_target + " answered for agent " +
													l_transit.m_agent_id.str()));
	}
	// An agent kept apart waits for the proof of its start or its release, confirmed again and given up at its
	// deadline as during the simulation; its destination decides before it waits in turn, so two environments that
	// stop together never wait for each other
	m_settling = true;
	const std::atomic<bool> l_never(false);
	while (m_agent_collection.frozen_count() != 0) {
		process_buffers();
		m_member.flush_outbox();
		if (m_agent_collection.frozen_count() != 0) {
			m_member.wait(next_deadline(), l_never);
		}
	}
	m_settling = false;
}

void cam::Environment::complete_departure(const Transit& p_transit, const std::optional<transport::Error>& p_unproved) {
	// Located at its destination first: a message sent from now on goes there, the ones that waited follow
	m_member.endpoint_for(p_transit.m_target).set_agent_location(p_transit.m_agent_id.str(), p_transit.m_target);
	if (const AgentPointer l_agent = m_agent_collection.drop_frozen(p_transit.m_agent_id); l_agent) {
		forward_messages(p_transit.m_agent_id, p_transit.m_target, l_agent->take_messages());
	} else if (const AgentPointer l_present = m_agent_collection.get(p_transit.m_agent_id); l_present) {
		// Accepted by a destination before 1.3: it leaves the agents now
		const auto l_held = l_present->take_messages();
		m_agent_collection.remove(p_transit.m_agent_id);
		forward_messages(p_transit.m_agent_id, p_transit.m_target, l_held);
	}
	m_moved_agents[p_transit.m_agent_id] = MovedAgent{p_transit.m_target, m_boundary};
	if (!p_unproved) {
		m_member.m_endpoint->count_migration_completed();
		return;
	}
	m_member.m_endpoint->count_migration_unconfirmed();
	on_delivery_failure(*p_unproved);
}

void cam::Environment::release_arrival(const std::string& p_transfer_id, const PendingArrival& p_arrival,
									   const std::string& p_why) {
	m_member.m_endpoint->count_migration_failed();
	if (!p_arrival.m_confirm) {
		return;  // an origin before 1.3 removed its agent at the acceptance: nothing to give back
	}
	const std::string l_reason = "released: " + p_why;
	const AgentId l_agent_id = p_arrival.m_agent->get_id();
	send_control(transport::EnvelopeKind::AgentReject, p_arrival.m_origin, p_transfer_id, l_agent_id, false, l_reason);
	// Kept as long as the origin may confirm again: the hold it was told, then the time an answer may take
	const auto& l_config = m_member.m_endpoint->config();
	const auto l_keep = l_config.m_accept_hold_timeout + l_config.m_migration_timeout;
	const auto l_forget = std::chrono::steady_clock::now() + l_keep;
	m_concluded_arrivals[p_transfer_id] =
			ConcludedArrival{p_arrival.m_origin, l_agent_id, false, l_reason, l_forget};
}

void cam::Environment::forward_messages(const AgentId& p_agent_id, const std::string& p_host,
										const std::vector<MessagePointer>& p_messages) {
	transport::Endpoint& l_endpoint = m_member.endpoint_for(p_host);
	for (const auto& l_message: p_messages) {
		if (m_member.enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, p_host), transport::TargetKind::Id, p_agent_id.str(),
									 {}, false, l_message->get_sender().str(), l_message->get_sender_name(), l_message->get_content(), {},
									 l_message->get_sender_environment())) {
			m_member.m_endpoint->count_forwarded();
		}
	}
}

void cam::Environment::expire_migrations() {
	const auto l_now = std::chrono::steady_clock::now();
	for (auto l_it = m_transits.begin(); l_it != m_transits.end();) {
		Transit& l_transit = l_it->second;
		if (l_now < l_transit.m_deadline) {
			// The confirmation or its proof may be lost: confirmed again until the proof
			if (l_transit.m_confirming && l_now >= l_transit.m_retry && m_boundary > l_transit.m_retry_boundary) {
				send_control(transport::EnvelopeKind::AgentCommit, l_transit.m_target, l_it->first,
							 l_transit.m_agent_id, true, "", 0, l_transit.m_delivered);
				l_transit.m_retry = l_now + m_member.endpoint_for(l_transit.m_target).config().m_commit_retry;
				l_transit.m_retry_boundary = m_boundary;
			}
			++l_it;
			continue;
		}
		if (l_transit.m_confirming) {
			// Neither the proof nor a release within the hold of the destination: the agent leaves without the proof
			complete_departure(l_transit, make_error(ErrorCategory::Transport, ErrorCode::Timeout,
													 "no proof from " + l_transit.m_target + " that agent " +
															 l_transit.m_agent_id.str() + " started there"));
		} else {
			send_control(transport::EnvelopeKind::AgentAbort, l_transit.m_target, l_it->first, l_transit.m_agent_id,
						 false, "timeout");
			restore_agent(l_transit, make_error(ErrorCategory::Transport, ErrorCode::Timeout,
												"no answer from " + l_transit.m_target + " for agent " +
														l_transit.m_agent_id.str()));
		}
		l_it = m_transits.erase(l_it);
	}
	for (auto l_it = m_arrivals.begin(); l_it != m_arrivals.end();) {
		if (l_now >= l_it->second.m_deadline) {
			release_arrival(l_it->first, l_it->second, "no confirmation within the hold");
			l_it = m_arrivals.erase(l_it);
		} else {
			++l_it;
		}
	}
	std::erase_if(m_concluded_arrivals, [l_now](const auto& p_entry) { return l_now >= p_entry.second.m_deadline; });
	std::erase_if(m_arrived_positions, [l_now](const auto& p_entry) { return l_now >= p_entry.second.m_deadline; });
	const std::uint64_t l_grace = m_member.m_endpoint->config().m_forward_grace_turns;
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
		m_member.m_endpoint->count_rejected();
		return;
	}
	const std::string& l_origin = p_envelope.m_sender_environment;
	// No agent identifier here is longer than AgentId::CAPACITY: such a transfer is refused
	const auto l_agent_id = AgentId::parse(l_transfer->m_agent_id);
	if (!l_agent_id) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, AgentId(), false,
					 "agent identifier longer than 15 characters");
		m_member.m_endpoint->count_migration_failed();
		return;
	}
	// The name of the administration service is reserved: no agent takes it, even one that arrives
	if (l_transfer->m_agent_name == Admin::NAME) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 std::string("reserved name ") + Admin::NAME);
		m_member.m_endpoint->count_migration_failed();
		return;
	}
	const bool l_accepted = !m_accepted_agent_types || std::find(m_accepted_agent_types->begin(), m_accepted_agent_types->end(),
																	   l_transfer->m_type_name) != m_accepted_agent_types->end();
	const AgentTypes::Factory l_factory = l_accepted ? AgentTypes::factory_of(l_transfer->m_type_name) : AgentTypes::Factory();
	if (!l_factory) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 "unknown agent type " + l_transfer->m_type_name);
		m_member.m_endpoint->count_migration_failed();
		return;
	}
	if (m_arrivals.contains(l_transfer->m_transfer_id) || m_concluded_arrivals.contains(l_transfer->m_transfer_id)) {
		return;  // the same offer twice: already answered
	}
	// The agent comes back, from its destination or from further, before the proof of its start: only an agent started
	// there could leave it, so the offer is that proof
	for (auto l_it = m_transits.begin(); l_it != m_transits.end(); ++l_it) {
		if (l_it->second.m_confirming && l_it->second.m_agent_id == *l_agent_id) {
			const Transit l_transit = std::move(l_it->second);
			m_transits.erase(l_it);
			complete_departure(l_transit, std::nullopt);
			break;
		}
	}
	// A stop settles the moves under way: no new one starts here
	if (m_settling) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 "the destination is stopping");
		m_member.m_endpoint->count_migration_failed();
		return;
	}
	if (m_agent_collection.contains(*l_agent_id)) {
		send_control(transport::EnvelopeKind::AgentReject, l_origin, l_transfer->m_transfer_id, *l_agent_id, false,
					 "agent already present");
		m_member.m_endpoint->count_migration_failed();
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
		m_member.m_endpoint->count_migration_failed();
		return;
	}
	for (const auto& l_queued: l_transfer->m_queue) {
		auto l_content = transport::decode_content(l_queued.m_content, l_queued.m_content_encoding);
		const auto l_sender = AgentId::parse(l_queued.m_sender_agent);
		if (!l_content || !l_sender) {
			m_member.m_endpoint->count_rejected();
			continue;
		}
		l_agent->receive(make_message(*l_sender, l_queued.m_sender_name, *l_agent_id, std::move(l_content.value()),
									  l_queued.effective_sender_environment()));
	}
	// An origin that speaks 1.3 learns how long the agent is held here, and that its start will be proved
	const auto l_hold = m_member.m_endpoint->config().m_accept_hold_timeout;
	PendingArrival l_arrival;
	l_arrival.m_agent = l_agent;
	l_arrival.m_origin = l_origin;
	l_arrival.m_deadline = std::chrono::steady_clock::now() + l_hold;
	l_arrival.m_confirm = p_envelope.m_version_minor >= 3;
	constexpr std::chrono::milliseconds::rep l_longest = std::numeric_limits<std::uint32_t>::max();
	const auto l_announced = std::clamp(l_hold.count(), decltype(l_longest){1}, l_longest);
	const auto l_hold_ms = l_arrival.m_confirm ? static_cast<std::uint32_t>(l_announced) : std::uint32_t{0};
	m_arrivals.emplace(l_transfer->m_transfer_id, std::move(l_arrival));
	send_control(transport::EnvelopeKind::AgentAccept, l_origin, l_transfer->m_transfer_id, *l_agent_id, true, "",
				 l_hold_ms);
}

void cam::Environment::apply_agent_control(const transport::Envelope& p_envelope) {
	using transport::EnvelopeKind;
	const auto* l_control = std::get_if<transport::AgentControl>(&p_envelope.m_payload);
	if (!l_control) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	switch (p_envelope.m_kind) {
		case EnvelopeKind::AgentAccept:
		case EnvelopeKind::AgentReject:
		case EnvelopeKind::AgentCommitted: {
			const auto l_it = m_transits.find(l_control->m_transfer_id);
			if (l_it == m_transits.end() || l_it->second.m_target != p_envelope.m_sender_environment) {
				m_member.m_endpoint->count_stale_control();
				return;
			}
			// An acceptance answers the offer, a proof the confirmation; a refusal or a release ends either
			const bool l_proof = p_envelope.m_kind == EnvelopeKind::AgentCommitted;
			if (p_envelope.m_kind != EnvelopeKind::AgentReject && l_proof != l_it->second.m_confirming) {
				m_member.m_endpoint->count_stale_control();
				return;
			}
			if (p_envelope.m_kind == EnvelopeKind::AgentAccept && l_control->m_hold_ms != 0) {
				// The destination holds the agent and will prove its start: it leaves the agents, kept apart with its
				// mailbox until then, counted and listed nowhere here
				Transit& l_transit = l_it->second;
				m_agent_collection.freeze(l_transit.m_agent_id);
				const auto l_now = std::chrono::steady_clock::now();
				const auto& l_config = m_member.endpoint_for(l_transit.m_target).config();
				l_transit.m_confirming = true;
				const std::chrono::milliseconds l_hold(l_control->m_hold_ms);
				l_transit.m_deadline = l_now + l_hold + l_config.m_migration_timeout;
				l_transit.m_retry = l_now + l_config.m_commit_retry;
				l_transit.m_retry_boundary = m_boundary;
				// A destination of 1.4 learns what the agent got here of the messages of network scope: not again there
				if (p_envelope.m_version_minor >= 4) {
					l_transit.m_delivered = delivered_positions();
				}
				send_control(EnvelopeKind::AgentCommit, l_transit.m_target, l_control->m_transfer_id,
							 l_transit.m_agent_id, true, "", 0, l_transit.m_delivered);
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
			if (!l_proof) {
				// A destination before 1.3 proves nothing: the agent leaves at its acceptance
				send_control(EnvelopeKind::AgentCommit, l_transit.m_target, l_control->m_transfer_id,
							 l_transit.m_agent_id, true, "");
			}
			complete_departure(l_transit, std::nullopt);
			return;
		}
		case EnvelopeKind::AgentCommit:
		case EnvelopeKind::AgentAbort: {
			const auto l_it = m_arrivals.find(l_control->m_transfer_id);
			if (l_it == m_arrivals.end() || l_it->second.m_origin != p_envelope.m_sender_environment) {
				// A confirmation sent again after the end of its arrival gets the same answer, nothing runs twice
				const auto l_done = m_concluded_arrivals.find(l_control->m_transfer_id);
				if (p_envelope.m_kind == EnvelopeKind::AgentCommit && l_done != m_concluded_arrivals.end() &&
					l_done->second.m_origin == p_envelope.m_sender_environment) {
					const ConcludedArrival& l_answer = l_done->second;
					const auto l_kind = l_answer.m_started ? EnvelopeKind::AgentCommitted : EnvelopeKind::AgentReject;
					send_control(l_kind, l_answer.m_origin, l_control->m_transfer_id, l_answer.m_agent_id,
								 l_answer.m_started, l_answer.m_reason);
					return;
				}
				m_member.m_endpoint->count_stale_control();
				return;
			}
			const PendingArrival l_arrival = std::move(l_it->second);
			m_arrivals.erase(l_it);
			if (p_envelope.m_kind == EnvelopeKind::AgentAbort) {
				m_member.m_endpoint->count_migration_failed();
				return;
			}
			l_arrival.m_agent->reset();  // setup runs again on arrival (C#: MustRunSetup)
			m_agent_collection.insert(l_arrival.m_agent);
			// What the agent got at its origin of the messages of network scope: a copy that reaches this environment
			// only now, the network delaying it, is not given to it again
			if (l_control->m_delivered.empty()) {
				m_arrived_positions.erase(l_arrival.m_agent->get_id());
			} else {
				const auto& l_config = m_member.m_endpoint->config();
				const auto l_keep = l_config.m_accept_hold_timeout + l_config.m_migration_timeout;
				const auto l_forget = std::chrono::steady_clock::now() + l_keep;
				m_arrived_positions[l_arrival.m_agent->get_id()] = ArrivedPositions{l_control->m_delivered, l_forget};
			}
			m_moved_agents.erase(l_arrival.m_agent->get_id());
			m_member.m_endpoint->set_agent_location(l_arrival.m_agent->get_id().str(), m_member.m_id);
			transport::DirectoryEvent l_event;
			l_event.m_event = transport::DirectoryEventKind::AgentMoved;
			l_event.m_agent_id = l_arrival.m_agent->get_id().str();
			l_event.m_agent_name = l_arrival.m_agent->get_name();
			l_event.m_environment_id = m_member.m_id;
			l_event.m_previous_environment_id = l_arrival.m_origin;
			m_member.publish_directory(l_event);
			m_member.m_endpoint->count_migration_completed();
			if (l_arrival.m_confirm) {
				const AgentId l_agent_id = l_arrival.m_agent->get_id();
				const std::string& l_transfer_id = l_control->m_transfer_id;
				send_control(EnvelopeKind::AgentCommitted, l_arrival.m_origin, l_transfer_id, l_agent_id, true, "");
				// Kept as long as the origin may confirm again, as a release
				const auto& l_config = m_member.m_endpoint->config();
				const auto l_keep = l_config.m_accept_hold_timeout + l_config.m_migration_timeout;
				const auto l_forget = std::chrono::steady_clock::now() + l_keep;
				m_concluded_arrivals[l_transfer_id] =
						ConcludedArrival{l_arrival.m_origin, l_agent_id, true, "", l_forget};
			}
			return;
		}
		default:
			m_member.m_endpoint->count_rejected();
			return;
	}
}

