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


#pragma once

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/AdminRights.h>
#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/detail/AgentHost.h>
#include <CPPActressMAS/detail/Member.h>
#include <CPPActressMAS/transport/Types.h>

/**
 * CPPActressMAS
 **/
namespace cam {
	class Environment;

	/**
	 * What the member of the space of an environment asks of it, relayed: a class derived from the environment cannot
	 * override it by accident. Each function is relayed to the function of the environment of the same name; the
	 * handlers (on_...) are those that a derived class may override (EnvironmentMemberRelay.cpp).
	 **/
	class EnvironmentMemberRelay final : public MemberHost {
	public:
		/**
		 * Constructor.
		 * @param p_environment The environment relayed to
		 **/
		explicit EnvironmentMemberRelay(Environment& p_environment) : m_environment(p_environment) {}

		void apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from) override;
		void list_present_agents(std::vector<std::pair<std::string, std::string>>& p_agents) const override;
		void before_detach() override;
		transport::Result<void> adapter_send(const AgentId& p_adapter_id, const std::string& p_adapter_name,
											 const AgentId& p_receiver_id, MessageContent p_content) override;
		transport::Result<void> adapter_send_by_name(const AgentId& p_adapter_id, const std::string& p_adapter_name,
													 const std::string& p_receiver_name,
													 MessageContent p_content) override;
		std::future<transport::Result<MessagePointer>> adapter_ask(const AgentId& p_receiver_id,
																   MessageContent p_content,
																   std::chrono::milliseconds p_timeout) override;
		std::future<transport::Result<MessagePointer>>
		adapter_ask_by_name(AdminRole p_role, const std::string& p_receiver_name, MessageContent p_content,
							std::chrono::milliseconds p_timeout) override;
		void on_transport_event(transport::TransportEvent p_event) override;
		void on_environment_joined(const transport::EnvironmentInfo& p_environment) override;
		void on_environment_left(const transport::EnvironmentInfo& p_environment) override;
		void on_delivery_failure(const transport::Error& p_error) override;

	private:
		/**
		 * The environment relayed to.
		 **/
		Environment& m_environment;
	};

	/**
	 * What the agents of an environment ask of it, relayed: the agents depend on AgentHost only, and a class derived
	 * from the environment cannot override it by accident. Each function is relayed to the function of the
	 * environment of the same name (EnvironmentAgentRelay.cpp).
	 **/
	class EnvironmentAgentRelay final : public AgentHost {
	public:
		/**
		 * Constructor.
		 * @param p_environment The environment relayed to
		 **/
		explicit EnvironmentAgentRelay(Environment& p_environment) : m_environment(p_environment) {}

		transport::Result<void> send_content(const AgentId& p_sender_id, const std::string& p_sender_name,
											 const AgentId& p_receiver_id, MessageContent&& p_content,
											 const transport::SendOptions& p_options) const override;
		transport::Result<void> send_content_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
													 const std::string& p_receiver_name, MessageContent&& p_content,
													 bool p_is_fragment, bool p_first_only,
													 const transport::SendOptions& p_options) const override;
		transport::Result<void> broadcast_content(const AgentId& p_sender_id, const std::string& p_sender_name,
												  MessageContent&& p_content,
												  const transport::SendOptions& p_options) const override;
		transport::Result<void> request_move(const Agent& p_agent, const std::string& p_environment_id,
											 const transport::SendOptions& p_options) override;
		[[nodiscard]] bool has_endpoint() const override;
		[[nodiscard]] const std::string& get_id() const override;
		[[nodiscard]] std::vector<transport::EnvironmentInfo> environments() const override;
		[[nodiscard]] std::optional<std::string> find_environment(const std::string& p_name) const override;
		[[nodiscard]] Random& random() override;
		[[nodiscard]] detail::Commons& commons() override;
		[[nodiscard]] size_t count_agents() const override;
		[[nodiscard]] std::vector<AgentId> find_agents(const std::string& p_name, bool p_is_fragment,
													   bool p_first_only) const override;
		[[nodiscard]] std::optional<std::string> find_agent_name(const AgentId& p_id) const override;
		[[nodiscard]] std::vector<AgentId> list_agents() const override;
		[[nodiscard]] std::vector<ObservablesPointer>
		get_list_of_observable_agents(const Agent* p_perceiving_agent) const override;
		void retire(Agent& p_agent) override;

	private:
		/**
		 * The environment relayed to.
		 **/
		Environment& m_environment;
	};

} // namespace cam
