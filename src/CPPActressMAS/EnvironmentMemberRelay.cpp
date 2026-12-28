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


// What the member of the namespace of an environment asks of it, relayed to it

#include <CPPActressMAS/Environment.h>

void cam::EnvironmentMemberRelay::apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from) {
	m_environment.apply_envelope(std::move(p_envelope), p_from);
}

void cam::EnvironmentMemberRelay::list_present_agents(
	std::vector<std::pair<std::string, std::string>>& p_agents) const {
	m_environment.list_present_agents(p_agents);
}

void cam::EnvironmentMemberRelay::before_detach() {
	m_environment.before_detach();
}

cam::Result<void> cam::EnvironmentMemberRelay::adapter_send(const AgentId& p_adapter_id,
															const std::string& p_adapter_name,
															const AgentId& p_receiver_id, MessageContent p_content) {
	return m_environment.adapter_send(p_adapter_id, p_adapter_name, p_receiver_id, std::move(p_content));
}

cam::Result<void> cam::EnvironmentMemberRelay::adapter_tell(const AgentId& p_adapter_id,
															const std::string& p_adapter_name, const AdminRole p_role,
															const std::string& p_request, MessageContent p_content) {
	return m_environment.adapter_tell(p_adapter_id, p_adapter_name, p_role, p_request, std::move(p_content));
}

cam::FutureReply cam::EnvironmentMemberRelay::adapter_ask(const AdminRole p_role, const std::string& p_request,
														  MessageContent p_content,
														  const std::chrono::milliseconds p_timeout) {
	return m_environment.adapter_ask(p_role, p_request, std::move(p_content), p_timeout);
}

bool cam::EnvironmentMemberRelay::is_question(const AgentId& p_address) const {
	return m_environment.m_commons.is_question(p_address);
}

bool cam::EnvironmentMemberRelay::is_public(const AgentId& p_agent_id) const {
	return m_environment.is_public(p_agent_id);
}

void cam::EnvironmentMemberRelay::on_transport_event(TransportEvent p_event) {
	m_environment.on_transport_event(p_event);
}

void cam::EnvironmentMemberRelay::on_environment_joined(const EnvironmentInfo& p_environment) {
	m_environment.on_environment_joined(p_environment);
}

void cam::EnvironmentMemberRelay::on_environment_left(const EnvironmentInfo& p_environment) {
	m_environment.on_environment_left(p_environment);
}

void cam::EnvironmentMemberRelay::on_delivery_failure(const Error& p_error) {
	m_environment.on_delivery_failure(p_error);
}
