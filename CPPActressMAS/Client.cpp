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

#include "Client.h"

#include <utility>

namespace {

	// Without a protocol, the loopback of the machine in that namespace, joined at once like a network
	cam::NetworkConfig joined(cam::NetworkConfig p_network) {
		if (p_network.m_protocol == cam::Protocol::None) {
			p_network.m_protocol = cam::Protocol::Loopback;
		}
		return p_network;
	}

} // namespace

cam::Client::Client(NetworkConfig p_network, transport::EndpointConfig p_endpoint) :
		m_environment(EnvironmentConfig{.m_network = joined(std::move(p_network)), .m_endpoint = std::move(p_endpoint), .m_stop_if_empty = false}) {
	// Connected before the thread starts: no call of the client ever meets the connection being made
	if (const auto l_result = m_environment.connect(); !l_result) {
		throw transport::TransportError(l_result.error());
	}
	m_thread = std::thread(&Environment::start, &m_environment);
}

cam::Client::~Client() {
	m_environment.stop();
	m_thread.join();
}

const std::string& cam::Client::get_id() const {
	return m_environment.get_id();
}

std::vector<cam::transport::EnvironmentInfo> cam::Client::environments() const {
	return m_environment.environments();
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Client::ask(const AgentId& p_receiver_id, MessageContent p_content, const std::chrono::milliseconds p_timeout,
				 const transport::SendOptions& p_options) const {
	return m_environment.ask(p_receiver_id, std::move(p_content), p_timeout, p_options);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Client::ask_by_name(const std::string& p_receiver_name, MessageContent p_content, const std::chrono::milliseconds p_timeout,
						 const transport::SendOptions& p_options) const {
	return m_environment.ask_by_name(p_receiver_name, std::move(p_content), p_timeout, p_options);
}

cam::transport::Result<cam::AgentId> cam::Client::attach(std::shared_ptr<Adapter> p_adapter) {
	return m_environment.attach(std::move(p_adapter));
}

cam::transport::Result<void> cam::Client::detach(const std::string& p_name) {
	return m_environment.detach(p_name);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Client::ask_environment(const std::string& p_environment_id, json p_request, const std::chrono::milliseconds p_timeout,
							 const transport::SendOptions& p_options) const {
	return m_environment.ask_environment(p_environment_id, std::move(p_request), p_timeout, p_options);
}
