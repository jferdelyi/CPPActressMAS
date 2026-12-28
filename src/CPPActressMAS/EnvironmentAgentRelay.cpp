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

// What the agents ask of their environment, relayed to it: the agents know their environment only as an AgentHost

#include <CPPActressMAS/Environment.h>

cam::Result<void> cam::EnvironmentAgentRelay::send_content(const AgentId& p_sender_id, const std::string& p_sender_name,
														   const AgentId& p_receiver_id, MessageContent&& p_content,
														   const SendOptions& p_options) const {
	return m_environment.send_content(p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_options);
}

cam::Result<void> cam::EnvironmentAgentRelay::send_content_by_name(
	const AgentId& p_sender_id, const std::string& p_sender_name, const std::string& p_receiver_name,
	MessageContent&& p_content, const bool p_is_fragment, const bool p_first_only, const SendOptions& p_options) const {
	return m_environment.send_content_by_name(p_sender_id, p_sender_name, p_receiver_name, std::move(p_content),
											  p_is_fragment, p_first_only, p_options);
}

cam::Result<void> cam::EnvironmentAgentRelay::broadcast_content(const AgentId& p_sender_id,
																const std::string& p_sender_name,
																MessageContent&& p_content,
																const SendOptions& p_options) const {
	return m_environment.broadcast_content(p_sender_id, p_sender_name, std::move(p_content), p_options);
}

cam::Result<void> cam::EnvironmentAgentRelay::request_move(const Agent& p_agent, const std::string& p_environment_id) {
	return m_environment.request_move(p_agent, p_environment_id);
}

bool cam::EnvironmentAgentRelay::takes_agents(const std::string& p_environment_id) const {
	if (!m_environment.has_endpoint() || p_environment_id == m_environment.id()) {
		return false;
	}
	const auto l_environments = m_environment.environments();
	return std::any_of(l_environments.begin(), l_environments.end(),
					   [&p_environment_id](const EnvironmentInfo& p_info) {
						   return p_info.m_online && p_info.m_id == p_environment_id;
					   }) &&
		   m_environment.m_member.is_full_environment(p_environment_id);
}

bool cam::EnvironmentAgentRelay::has_endpoint() const {
	return m_environment.has_endpoint();
}

const std::string& cam::EnvironmentAgentRelay::id() const {
	return m_environment.id();
}

std::vector<cam::EnvironmentInfo> cam::EnvironmentAgentRelay::environments() const {
	return m_environment.environments();
}

std::optional<std::string> cam::EnvironmentAgentRelay::find_environment(const std::string& p_name) const {
	return m_environment.m_member.find_environment(p_name);
}

cam::Random& cam::EnvironmentAgentRelay::random() {
	return m_environment.random();
}

cam::detail::Commons& cam::EnvironmentAgentRelay::commons() {
	return m_environment.m_commons;
}

size_t cam::EnvironmentAgentRelay::count_agents() const {
	return m_environment.count_agents();
}

std::vector<cam::AgentId> cam::EnvironmentAgentRelay::find_agents(const std::string& p_name, const bool p_is_fragment,
																  const bool p_first_only) const {
	return m_environment.find_agents(p_name, p_is_fragment, p_first_only);
}

std::optional<std::string> cam::EnvironmentAgentRelay::find_agent_name(const AgentId& p_id) const {
	return m_environment.find_agent_name(p_id);
}

std::vector<cam::AgentId> cam::EnvironmentAgentRelay::list_agents() const {
	return m_environment.list_agents();
}

const cam::Agent* cam::EnvironmentAgentRelay::find_agent(const AgentId& p_id) const {
	const AgentCollection& l_agents = m_environment.m_agent_collection;
	const Agent* const l_agent = l_agents.find(p_id);
	return l_agent ? l_agent : l_agents.get_pending(p_id).get();  // one that leaves lives until the end of the turn
}

void cam::EnvironmentAgentRelay::retire(Agent& p_agent) {
	m_environment.retire(p_agent);
}
