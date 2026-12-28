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

#include <CPPActressMAS/AdminRights.h>
#include <CPPActressMAS/Agent.h>
#include <CPPActressMAS/transport/Types.h>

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
		Statistics m_statistics;

		/**
		 * True if paused (Environment::is_paused()).
		 **/
		bool m_paused = false;

		/**
		 * What the asker may do.
		 **/
		AdminRole m_role = AdminRole::Read;
	};

	/**
	 * The administration channel (cam-admin), version 1: a request is a JSON value sent to an environment,
	 * {"cam-admin": 1, "op": ..., ...}; the environment answers at its turn boundary, while no agent runs. Reading
	 * ("environment", "agents", "agent", "types") needs the role read; acting ("pause", "resume", "step", "add",
	 * "remove", "move", "send", "create", "stop") needs the role act. These functions check the requests and build the answers from what the
	 * environment gathers or did; every answer repeats "cam-admin" and "op", and an answer with "error" tells why the
	 * request failed (docs/ADMIN.md).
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
		 * @return "environment", "agents", "agent", "types", "pause", "resume", "step", "add", "remove", "move",
		 * "send", "create" or "stop"
		 **/
		[[nodiscard]] static std::string operation(const json& p_request);

		/**
		 * True if a role may do an operation: read reads, act also acts.
		 * @param p_role The role of the asker
		 * @param p_operation The operation
		 * @return True if allowed
		 **/
		[[nodiscard]] static bool allows(AdminRole p_role, const std::string& p_operation);

		/**
		 * The name of a role in the answers.
		 * @param p_role The role
		 * @return "none", "read" or "act"
		 **/
		[[nodiscard]] static const char* role_name(AdminRole p_role);

		/**
		 * The answer to a request the role of its asker does not allow.
		 * @param p_operation The operation
		 * @param p_role The role of the asker
		 * @return The answer: "not allowed", with the role
		 **/
		[[nodiscard]] static json refused(const std::string& p_operation, AdminRole p_role);

		/**
		 * The turns a "step" asks (check() said it is valid).
		 * @param p_request The request
		 * @return Its "turns", 1 when absent
		 **/
		[[nodiscard]] static int turns(const json& p_request);

		/**
		 * The answer to "pause", "resume" or "step": whether the environment is paused now, and for "step" the turns asked.
		 * @param p_operation The operation
		 * @param p_paused True if paused
		 * @param p_turns The turns asked by "step"; 0 for the others
		 * @return The answer
		 **/
		[[nodiscard]] static json paused(const std::string& p_operation, bool p_paused, int p_turns = 0);

		/**
		 * The answer to "types".
		 * @param p_types The wire names of the agent types the environment accepts
		 * @return The answer
		 **/
		[[nodiscard]] static json types(const std::vector<std::string>& p_types);

		/**
		 * The answer to "add": the id, name, type and state of the agent added.
		 * @param p_agent The agent
		 * @return The answer
		 **/
		[[nodiscard]] static json added(const Agent& p_agent);

		/**
		 * The answer to "remove", "move", "send", "create" or "stop", once done or started.
		 * @param p_operation The operation
		 * @param p_request The request, whose "id", "to" and "name" the answer repeats when it has them
		 * @return The answer
		 **/
		[[nodiscard]] static json done(const std::string& p_operation, const json& p_request);

		/**
		 * The answer to "environment".
		 * @param p_environment What the environment tells of itself
		 * @return The answer
		 **/
		[[nodiscard]] static json environment(const AdminEnvironment& p_environment);

		/**
		 * The answer to "agents".
		 * @param p_agents The agents, in their order
		 * @param p_with_observables True when the request asks "observables": true
		 * @return The answer: id, name, type and state of each one, and its observables when asked
		 **/
		[[nodiscard]] static json agents(const std::vector<AgentPointer>& p_agents, bool p_with_observables = false);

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

		/**
		 * What an agent shows that can be written in JSON, an empty object when there is nothing.
		 * @param p_agent The agent
		 * @return Its observables
		 **/
		[[nodiscard]] static json observables_of(const Agent& p_agent);
	};

} // namespace cam
