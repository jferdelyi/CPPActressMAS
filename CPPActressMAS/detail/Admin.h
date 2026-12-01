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
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "../Agent.h"
#include "../transport/Types.h"

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * What an environment tells of itself in the administration channel.
	 **/
	struct AdminEnvironment {
		/**
		 * Id of the environment.
		 **/
		std::string m_id;

		/**
		 * Its name; empty when it has none.
		 **/
		std::string m_name;

		/**
		 * Its namespace.
		 **/
		std::string m_namespace;

		/**
		 * Its node (the transport it is attached to); empty without one.
		 **/
		std::string m_node;

		/**
		 * Its mode: "parallel", "sequential" or "sequential_random".
		 **/
		std::string m_mode;

		/**
		 * Turn boundaries seen so far.
		 **/
		std::uint64_t m_boundaries = 0;

		/**
		 * Number of agents.
		 **/
		std::size_t m_agents = 0;

		/**
		 * Statistics of its transport, as statistics() gives them.
		 **/
		transport::Statistics m_statistics;
	};

	/**
	 * The administration channel (cam-admin), version 1, read only: a request is a JSON value sent to an environment,
	 * {"cam-admin": 1, "op": "environment" | "agents" | "agent", "id": ...}; the environment answers at its turn
	 * boundary, while no agent runs. These functions build the answers from what the environment gathers; every answer
	 * repeats "cam-admin" and "op", and an answer with "error" tells why the request failed (docs/ADMIN.md).
	 **/
	class Admin final {
	public:
		/**
		 * Version of the channel.
		 **/
		static constexpr int VERSION = 1;

		/**
		 * The key of the version, in every request and answer.
		 **/
		static constexpr const char* KEY = "cam-admin";

		/**
		 * The name of the service in its environment, reserved (no agent nor adapter takes it), and the id its answers
		 * come from.
		 **/
		static constexpr const char* NAME = "cam-admin";

		/**
		 * Check a request.
		 * @param p_request The request
		 * @return The error answer, or nothing when the request is one of version 1 with a known operation
		 **/
		[[nodiscard]] static std::optional<json> check(const json& p_request);

		/**
		 * The operation of a request (check() said it is valid).
		 * @param p_request The request
		 * @return "environment", "agents" or "agent"
		 **/
		[[nodiscard]] static std::string operation(const json& p_request);

		/**
		 * The answer to "environment".
		 * @param p_environment What the environment tells of itself
		 * @return The answer
		 **/
		[[nodiscard]] static json environment(const AdminEnvironment& p_environment);

		/**
		 * The answer to "agents".
		 * @param p_agents The agents, in their order
		 * @return The answer: id, name, type and state of each one
		 **/
		[[nodiscard]] static json agents(const std::vector<AgentPointer>& p_agents);

		/**
		 * The answer to "agent": its id, name, type, state, observables and saved state ("saved_state", what save_state()
		 * returns; what it throws becomes an error of the answer).
		 * @param p_agent The agent
		 * @return The answer
		 **/
		[[nodiscard]] static json agent(const Agent& p_agent);

		/**
		 * An error answer.
		 * @param p_operation The operation asked; empty when unknown
		 * @param p_message Why the request failed
		 * @return The answer
		 **/
		[[nodiscard]] static json error(const std::string& p_operation, const std::string& p_message);

	private:
		/**
		 * The state of an agent: "alive", "dead" or "transit".
		 * @param p_agent The agent
		 * @return Its state
		 **/
		[[nodiscard]] static const char* state_of(const Agent& p_agent);

		/**
		 * The id, name, type and state of an agent.
		 * @param p_agent The agent
		 * @return Its summary
		 **/
		[[nodiscard]] static json summary(const Agent& p_agent);
	};

} // namespace cam
