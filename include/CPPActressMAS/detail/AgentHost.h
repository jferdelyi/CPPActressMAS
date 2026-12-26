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

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/transport/Types.h>

/**
 * CPPActressMAS
 **/
namespace cam {
	class Agent;
	class Random;

	namespace detail {
		class Commons;
	}

	/**
	 * Represents the observable properties of an agent. They depend on the set of
	 * Observables properties of an agent and on the PerceptionFilter function of an
	 * agent who wants to observe other agents.
	 **/
	using Observables = std::unordered_map<std::string, json>;
	using ObservablesPointer = std::shared_ptr<const Observables>;

	/**
	 * What an agent asks of the environment where it is, during its turn: send, move, search the agents, perceive.
	 * The environment is one; an agent knows it only through this, so the agent depends on no environment.
	 **/
	class AgentHost {
	public:
		/**
		 * Default destructor.
		 **/
		virtual ~AgentHost() = default;

		/**
		 * Send a content to an agent, by id.
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content
		 * @param p_options Send options
		 * @return Success, or the error of the send
		 **/
		virtual transport::Result<void> send_content(const AgentId& p_sender_id, const std::string& p_sender_name,
													 const AgentId& p_receiver_id, MessageContent&& p_content,
													 const transport::SendOptions& p_options) const = 0;

		/**
		 * Send a content to the agents of a name, or whose name contains a fragment.
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender
		 * @param p_receiver_name Name, or fragment, of the receivers
		 * @param p_content The content
		 * @param p_is_fragment True if the name is a fragment
		 * @param p_first_only True to send to the first agent found only
		 * @param p_options Send options
		 * @return Success, or the error of the send
		 **/
		virtual transport::Result<void>
		send_content_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
							 const std::string& p_receiver_name, MessageContent&& p_content, bool p_is_fragment,
							 bool p_first_only, const transport::SendOptions& p_options) const = 0;

		/**
		 * Send a content to every other agent.
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender
		 * @param p_content The content
		 * @param p_options Send options
		 * @return Success, or the error of the send
		 **/
		virtual transport::Result<void> broadcast_content(const AgentId& p_sender_id, const std::string& p_sender_name,
														  MessageContent&& p_content,
														  const transport::SendOptions& p_options) const = 0;

		/**
		 * Ask to move an agent to another environment.
		 * @param p_agent The agent
		 * @param p_environment_id The destination
		 * @param p_options Send options
		 * @return Success if the move is asked, or why not
		 **/
		virtual transport::Result<void> request_move(const Agent& p_agent, const std::string& p_environment_id,
													 const transport::SendOptions& p_options) = 0;

		/**
		 * True if the environment has an endpoint in a space.
		 * @return True if it has one
		 **/
		[[nodiscard]] virtual bool has_endpoint() const = 0;

		/**
		 * Get the id of the environment.
		 * @return The id
		 **/
		[[nodiscard]] virtual const std::string& get_id() const = 0;

		/**
		 * The environments of the space.
		 * @return Their descriptions
		 **/
		[[nodiscard]] virtual std::vector<transport::EnvironmentInfo> environments() const = 0;

		/**
		 * Find another environment that is online, by its name.
		 * @param p_name The name
		 * @return Its id, or nothing
		 **/
		[[nodiscard]] virtual std::optional<std::string> find_environment(const std::string& p_name) const = 0;

		/**
		 * The draws of the environment.
		 * @return The draws
		 **/
		[[nodiscard]] virtual Random& random() = 0;

		/**
		 * What the agents of the environment have in common.
		 * @return The same for all of them
		 **/
		[[nodiscard]] virtual detail::Commons& commons() = 0;

		/**
		 * Count the agents of the environment.
		 * @return The number of agents
		 **/
		[[nodiscard]] virtual size_t count_agents() const = 0;

		/**
		 * Find the agents of a name, or whose name contains a fragment.
		 * @param p_name Name, or fragment
		 * @param p_is_fragment True if the name is a fragment
		 * @param p_first_only True to stop at the first agent found
		 * @return Their ids
		 **/
		[[nodiscard]] virtual std::vector<AgentId> find_agents(const std::string& p_name, bool p_is_fragment,
															   bool p_first_only) const = 0;

		/**
		 * Find the name of an agent.
		 * @param p_id Id of the agent
		 * @return Its name, if found
		 **/
		[[nodiscard]] virtual std::optional<std::string> find_agent_name(const AgentId& p_id) const = 0;

		/**
		 * List the agents of the environment.
		 * @return Their ids
		 **/
		[[nodiscard]] virtual std::vector<AgentId> list_agents() const = 0;

		/**
		 * The observables of the other agents that an agent perceives.
		 * @param p_perceiving_agent The agent
		 * @return Their observables
		 **/
		[[nodiscard]] virtual std::vector<ObservablesPointer>
		get_list_of_observable_agents(const Agent* p_perceiving_agent) const = 0;

		/**
		 * Stop an agent: it is removed at the turn boundary.
		 * @param p_agent The agent
		 **/
		virtual void retire(Agent& p_agent) = 0;
	};
} // namespace cam
