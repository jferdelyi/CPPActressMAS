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

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <CPPActressMAS/transport/Envelope.h>

/**
 * CPPActressMAS transport layer.
 **/
namespace cam::transport {

	/**
	 * Presences kept by environment id, as fold_directory() keeps them in a map, for a transport whose agents come and
	 * go: an event costs the same whatever the number of agents. Not thread-safe: guarded by its owner.
	 **/
	class PresenceTable final {
	private:
		/**
		 * A presence; its agents are kept apart, in the order of their arrival, from the first event on.
		 **/
		struct Entry {
			/**
			 * The presence, with its agents until the first event.
			 **/
			Envelope m_envelope;

			/**
			 * The agents once kept apart, as (id, name), by rank of arrival.
			 **/
			std::map<std::uint64_t, std::pair<std::string, std::string>> m_agents;

			/**
			 * The rank of each agent, by its id.
			 **/
			std::unordered_map<std::string, std::uint64_t> m_ranks;

			/**
			 * The rank of the next agent.
			 **/
			std::uint64_t m_next_rank = 0;

			/**
			 * True once the agents are kept apart.
			 **/
			bool m_is_indexed = false;

			/**
			 * Keep the agents apart, if they are not yet: a presence that no event follows costs nothing more.
			 **/
			void index();

			/**
			 * Add an agent, last, in place of the one of the same id.
			 * @param p_agent_id The agent
			 * @param p_agent_name Its name
			 **/
			void add_agent(const std::string& p_agent_id, const std::string& p_agent_name);

			/**
			 * Remove an agent, if it is there.
			 * @param p_agent_id The agent
			 **/
			void remove_agent(const std::string& p_agent_id);

			/**
			 * The presence with its agents.
			 * @return A copy
			 **/
			[[nodiscard]] Envelope whole() const;
		};

		/**
		 * The entries, by environment id.
		 **/
		std::map<std::string, Entry> m_entries;

	public:
		/**
		 * Keep a presence, in place of the one of the same environment; an offline one only removes it.
		 * @param p_environment_id The environment
		 * @param p_envelope Its presence
		 **/
		void keep(const std::string& p_environment_id, const Envelope& p_envelope);

		/**
		 * Take a directory event into account (fold_directory()).
		 * @param p_envelope The directory event, as published
		 **/
		void fold(const Envelope& p_envelope);

		/**
		 * Forget an environment.
		 * @param p_environment_id The environment
		 **/
		void forget(const std::string& p_environment_id);

		/**
		 * Forget the environments of a node.
		 * @param p_node_id The node
		 **/
		void forget_node(const std::string& p_node_id);

		/**
		 * Forget every environment.
		 **/
		void clear();

		/**
		 * The current presence of an environment.
		 * @param p_environment_id The environment
		 * @return A copy of the envelope, or nothing
		 **/
		[[nodiscard]] std::optional<Envelope> find(const std::string& p_environment_id) const;

		/**
		 * The current presences.
		 * @return A copy of each one with its environment, in the order of the environment ids
		 **/
		[[nodiscard]] std::vector<std::pair<std::string, Envelope>> all() const;
	};

} // namespace cam::transport
