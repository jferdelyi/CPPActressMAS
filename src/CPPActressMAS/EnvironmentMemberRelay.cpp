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


// What the member of the space of an environment asks of it, relayed to it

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

cam::transport::Result<void> cam::EnvironmentMemberRelay::adapter_send(const AgentId& p_adapter_id,
																	   const std::string& p_adapter_name,
																	   const AgentId& p_receiver_id,
																	   MessageContent p_content) {
	return m_environment.adapter_send(p_adapter_id, p_adapter_name, p_receiver_id, std::move(p_content));
}

cam::transport::Result<void> cam::EnvironmentMemberRelay::adapter_send_by_name(const AgentId& p_adapter_id,
																			   const std::string& p_adapter_name,
																			   const std::string& p_receiver_name,
																			   MessageContent p_content) {
	return m_environment.adapter_send_by_name(p_adapter_id, p_adapter_name, p_receiver_name, std::move(p_content));
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::EnvironmentMemberRelay::adapter_ask(const AgentId& p_receiver_id, MessageContent p_content,
										 std::chrono::milliseconds p_timeout) {
	return m_environment.adapter_ask(p_receiver_id, std::move(p_content), p_timeout);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::EnvironmentMemberRelay::adapter_ask_by_name(AdminRole p_role, const std::string& p_receiver_name,
												 MessageContent p_content, std::chrono::milliseconds p_timeout) {
	return m_environment.adapter_ask_by_name(p_role, p_receiver_name, std::move(p_content), p_timeout);
}

void cam::EnvironmentMemberRelay::on_transport_event(transport::TransportEvent p_event) {
	m_environment.on_transport_event(p_event);
}

void cam::EnvironmentMemberRelay::on_environment_joined(const transport::EnvironmentInfo& p_environment) {
	m_environment.on_environment_joined(p_environment);
}

void cam::EnvironmentMemberRelay::on_environment_left(const transport::EnvironmentInfo& p_environment) {
	m_environment.on_environment_left(p_environment);
}

void cam::EnvironmentMemberRelay::on_delivery_failure(const transport::Error& p_error) {
	m_environment.on_delivery_failure(p_error);
}
