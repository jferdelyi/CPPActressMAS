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


// The requests of the outside that an environment answers: its program, the clients and the adapters

#include <CPPActressMAS/Environment.h>

#include <stdexcept>
#include <unordered_set>

#include <CPPActressMAS/detail/Admin.h>
#include <CPPActressMAS/detail/Requests.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>

namespace {

	using cam::ErrorCategory;
	using cam::ErrorCode;
	using cam::make_error;

	// The name of the sender of a request made from outside the agents: unknown
	const std::string s_no_name;

	// A request has a name, and the administration service keeps its own
	void check_request_name(const std::string& p_request) {
		if (p_request.empty()) {
			throw std::invalid_argument("a request needs a name");
		}
		if (p_request == cam::Admin::NAME) {
			throw std::invalid_argument(std::string("the request ") + cam::Admin::NAME +
										" is the administration service");
		}
	}

} // namespace

void cam::Environment::answer(const std::string& p_request, RequestHandler p_handler) {
	check_request_name(p_request);
	if (!p_handler) {
		throw std::invalid_argument("the request " + p_request + " needs a function that answers it");
	}
	m_requests->declare(p_request, {std::move(p_handler), {}});
}

void cam::Environment::answer_by(const std::string& p_request, const std::string& p_agent_name) {
	check_request_name(p_request);
	// The administration service would take the request with the rights of an agent
	if (p_agent_name.empty() || p_agent_name == Admin::NAME) {
		throw std::invalid_argument("the request " + p_request + " needs the name of an agent that answers it");
	}
	m_requests->declare(p_request, {{}, p_agent_name});
}

cam::Result<void> cam::Environment::make_public(const AgentId& p_agent_id) {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	const AgentPointer l_inserted = m_agent_collection.get(p_agent_id);
	const AgentPointer l_agent = l_inserted ? l_inserted : m_agent_collection.get_pending(p_agent_id);
	if (!l_agent || l_agent->is_dead()) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "no agent " + p_agent_id.str() + " here to open");
	}
	l_agent->m_state.fetch_or(Agent::PUBLIC);
	return {};
}

void cam::Environment::make_private(const AgentId& p_agent_id) {
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	const AgentPointer l_inserted = m_agent_collection.get(p_agent_id);
	if (const AgentPointer l_agent = l_inserted ? l_inserted : m_agent_collection.get_pending(p_agent_id)) {
		l_agent->m_state.fetch_and(static_cast<std::uint8_t>(~Agent::PUBLIC));
	}
}

bool cam::Environment::is_public(const AgentId& p_id) const {
	const AgentPointer l_pending = m_agent_collection.find(p_id) ? nullptr : m_agent_collection.get_pending(p_id);
	const Agent* const l_agent = l_pending ? l_pending.get() : m_agent_collection.find(p_id);
	return l_agent && !l_agent->is_dead() && (l_agent->m_state.load() & Agent::PUBLIC) != 0;
}

cam::FutureReply cam::Environment::ask(const std::string& p_request, Content p_content,
									   const std::chrono::milliseconds p_timeout) const {
	return adapter_ask(AdminRole::Act, p_request, std::move(p_content).take(), p_timeout);
}

cam::FutureReply cam::Environment::adapter_ask(const AdminRole p_role, const std::string& p_request,
											   MessageContent p_content,
											   const std::chrono::milliseconds p_timeout) const {
	// Registered before it is given: an agent may answer from its turn before this call returns
	auto [l_address, l_reply] = m_member.open_ask(p_timeout);
	if (p_request == Admin::NAME) {
		deliver_to_admin(l_address, std::move(p_content), p_role);
		return std::move(l_reply);
	}
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	if (auto l_taken = take_request(l_address, s_no_name, p_request, std::move(p_content), true, {}); !l_taken) {
		m_member.fail_ask(l_address, l_taken.error());
	}
	return std::move(l_reply);
}

cam::Result<void> cam::Environment::adapter_tell(const AgentId& p_adapter_id, const std::string& p_adapter_name,
												 const AdminRole p_role, const std::string& p_request,
												 MessageContent p_content) {
	if (p_request == Admin::NAME) {
		deliver_to_admin(p_adapter_id, std::move(p_content), p_role);
		return {};
	}
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	return take_request(p_adapter_id, p_adapter_name, p_request, std::move(p_content), false, {});
}

cam::Result<void> cam::Environment::take_request(const AgentId& p_sender_id, const std::string& p_sender_name,
												 const std::string& p_request, MessageContent p_content,
												 const bool p_is_answered, const Message::Origin p_origin) const {
	const auto l_answerer = m_requests->find(p_request);
	if (!l_answerer) {
		// Not a request: the first agent of that name open to the outside, past the private ones that share it
		std::unordered_set<AgentId> l_private;
		const auto [l_first, l_last] = m_agent_collection.agents_by_name().equal_range(p_request);
		for (auto l_it = l_first; l_it != l_last; ++l_it) {
			if (!is_public(l_it->second)) {
				l_private.insert(l_it->second);
			}
		}
		for (const auto& l_agent: m_agent_collection.pending_named(p_request)) {
			if (!is_public(l_agent->id())) {
				l_private.insert(l_agent->id());
			}
		}
		AgentPointer l_hold;
		if (Agent* const l_agent = find_first_agent(p_request, false, l_hold, &l_private)) {
			l_agent->receive(make_message(p_sender_id, p_sender_name, l_agent->id(), std::move(p_content), p_origin));
			return {};
		}
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "this environment does not answer the request " + p_request);
	}
	if (l_answerer->m_handler) {
		static const AgentId s_environment(Member::ENVIRONMENT_SENDER);
		m_requests->wait({p_request,
						  make_message(p_sender_id, p_sender_name, s_environment, std::move(p_content), p_origin),
						  p_is_answered});
		wake();  // an idle environment answers when it wakes
		return {};
	}
	if (!deliver_by_name(p_sender_id, p_sender_name, l_answerer->m_agent, std::move(p_content), false, true,
						 p_origin)) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "the agent that answers the request " + p_request + " is not here");
	}
	return {};
}

void cam::Environment::apply_request(const AgentId& p_sender, const transport::Envelope& p_envelope,
									 const transport::Endpoint& p_from) {
	const std::string& l_origin = p_envelope.effective_sender_environment();
	m_member.learn_reply_route(p_sender, l_origin, true);
	if (p_envelope.m_target_id != m_member.m_id) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	if (p_envelope.m_target_name.empty()) {
		// For the administration channel: the machine or the network, by the transport it came through
		const bool l_machine = p_from.transport() && p_from.transport()->capabilities().m_machine_only;
		answer_admin(p_sender, p_envelope, l_machine ? m_admin_rights.m_machine : m_admin_rights.m_network);
		return;
	}
	const bool l_is_answered = !p_envelope.m_first_only;
	auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding);
	if (l_content &&
		take_request(p_sender, p_envelope.m_sender_name, p_envelope.m_target_name, std::move(l_content.value()),
					 l_is_answered, {l_origin, p_envelope.m_conversation_id})) {
		return;
	}
	m_member.m_endpoint->count_rejected();
	if (l_is_answered) {
		m_member.refuse_request(p_sender, l_origin, l_content ? ErrorCode::UnknownDestination : ErrorCode::Cancelled);
	}
}

void cam::Environment::serve_requests() {
	for (auto& l_request: m_requests->take()) {
		const auto l_answerer = m_requests->find(l_request.m_request);
		if (!l_answerer || !l_answerer->m_handler) {
			continue;  // given to an agent since: its deadline ends it
		}
		const AgentId& l_address = l_request.m_message->sender();
		const std::string& l_origin = l_request.m_message->sender_environment();
		// Here or elsewhere, who asked learns why there is no answer
		const auto l_refuse = [&](const ErrorCode p_code) {
			if (!l_request.m_is_answered) {
				return;
			}
			if (l_origin.empty()) {
				m_member.fail_ask(l_address, make_error(ErrorCategory::State, p_code,
														"no answer to the request " + l_request.m_request));
			} else if (m_member.m_endpoint) {
				m_member.refuse_request(l_address, l_origin, p_code);
			}
		};
		MessageContent l_answer;
		std::optional<std::string> l_failure;
		// It reads what the agents show as turn_finished() does
		m_commons.set_between(true);
		try {
			l_answer = l_answerer->m_handler(*l_request.m_message).take();
		} catch (const std::exception& p_exception) { l_failure = p_exception.what(); } catch (...) {
			l_failure = "unknown exception";
		}
		m_commons.set_between(false);
		if (l_failure) {
			// The reason stays in this program: the outside learns only that there is no answer
			l_refuse(ErrorCode::Cancelled);
			on_delivery_failure({ErrorCategory::State, ErrorCode::Cancelled,
								 "the request " + l_request.m_request + " failed: " + *l_failure});
			continue;
		}
		if (!l_request.m_is_answered) {
			continue;
		}
		static const AgentId s_environment(Member::ENVIRONMENT_SENDER);
		const std::string& l_name =
			m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
		Result<void> l_sent;
		{
			const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
			l_sent = send_content(s_environment, l_name, l_address, std::move(l_answer), {});
		}
		if (!l_sent && l_sent.error().m_code != ErrorCode::UnknownDestination) {
			l_refuse(l_sent.error().m_code);
		}
	}
}
