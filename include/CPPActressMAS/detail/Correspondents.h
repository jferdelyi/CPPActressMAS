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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <CPPActressMAS/AgentId.h>

/**
 * CPPActressMAS.
 **/
namespace cam::detail {

	/**
	 * To whom the agents of an environment wrote among the adapters of the clients: only those may write to them by id.
	 * The oldest are forgotten past a number. Every function may be called from any thread.
	 **/
	class Correspondents final {
	public:
		/**
		 * How an agent named the adapter it wrote to.
		 **/
		enum class By : std::uint8_t { Id, Name, Fragment };

		/**
		 * Most adapters remembered, all agents together.
		 **/
		static constexpr std::size_t CAPACITY = 4096;

		/**
		 * An agent writes to an adapter.
		 * @param p_agent The agent
		 * @param p_by How it names the adapter
		 * @param p_address The id, the name or the fragment of it
		 **/
		void note(const AgentId& p_agent, const By p_by, const std::string& p_address) {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			auto& l_known = m_known[p_agent];
			if (std::any_of(l_known.begin(), l_known.end(), [&](const Entry& p_entry) {
					return p_entry.m_by == p_by && p_entry.m_address == p_address;
				})) {
				return;
			}
			l_known.push_back({p_by, p_address});
			m_order.push_back(p_agent);
			if (m_order.size() > CAPACITY) {
				// The oldest entry of the agent that wrote first
				const auto l_oldest = m_known.find(m_order.front());
				l_oldest->second.erase(l_oldest->second.begin());
				if (l_oldest->second.empty()) {
					m_known.erase(l_oldest);
				}
				m_order.pop_front();
			}
		}

		/**
		 * True if an agent wrote to an adapter.
		 * @param p_agent The agent
		 * @param p_adapter_id The id of the adapter
		 * @param p_adapter_name Its name
		 * @return True if it did
		 **/
		[[nodiscard]] bool wrote_to(const AgentId& p_agent, const std::string& p_adapter_id,
									const std::string& p_adapter_name) const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			const auto l_known = m_known.find(p_agent);
			if (l_known == m_known.end()) {
				return false;
			}
			return std::any_of(l_known->second.begin(), l_known->second.end(), [&](const Entry& p_entry) {
				switch (p_entry.m_by) {
					case By::Id: return p_entry.m_address == p_adapter_id;
					case By::Name: return p_entry.m_address == p_adapter_name;
					case By::Fragment:
					default: return p_adapter_name.find(p_entry.m_address) != std::string::npos;
				}
			});
		}

	private:
		/**
		 * An adapter, as an agent named it.
		 **/
		struct Entry {
			/**
			 * How it named it.
			 **/
			By m_by;

			/**
			 * The id, the name or the fragment.
			 **/
			std::string m_address;
		};

		/**
		 * Guards what follows.
		 **/
		mutable std::mutex m_mutex;

		/**
		 * The adapters each agent wrote to, the oldest first.
		 **/
		std::unordered_map<AgentId, std::vector<Entry>> m_known;

		/**
		 * The agent of each entry, the oldest first.
		 **/
		std::deque<AgentId> m_order;
	};

} // namespace cam::detail
