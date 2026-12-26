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

#include <CPPActressMAS/detail/PresenceTable.h>

#include <utility>

#include <CPPActressMAS/detail/DirectoryFold.h>

namespace cam::transport {

	void PresenceTable::Entry::index() {
		if (std::exchange(m_is_indexed, true)) {
			return;
		}
		if (auto* l_presence = std::get_if<Presence>(&m_envelope.m_payload)) {
			for (const auto& [l_id, l_name]: std::exchange(l_presence->m_agents, {})) {
				add_agent(l_id, l_name);
			}
		}
	}

	void PresenceTable::Entry::add_agent(const std::string& p_agent_id, const std::string& p_agent_name) {
		remove_agent(p_agent_id);
		m_agents.emplace_hint(m_agents.end(), m_next_rank, std::pair(p_agent_id, p_agent_name));
		m_ranks[p_agent_id] = m_next_rank++;
	}

	void PresenceTable::Entry::remove_agent(const std::string& p_agent_id) {
		if (const auto l_rank = m_ranks.find(p_agent_id); l_rank != m_ranks.end()) {
			m_agents.erase(l_rank->second);
			m_ranks.erase(l_rank);
		}
	}

	Envelope PresenceTable::Entry::whole() const {
		Envelope l_envelope = m_envelope;
		if (auto* l_presence = std::get_if<Presence>(&l_envelope.m_payload); l_presence && m_is_indexed) {
			l_presence->m_agents.reserve(m_agents.size());
			for (const auto& [l_rank, l_agent]: m_agents) {
				l_presence->m_agents.push_back(l_agent);
			}
		}
		return l_envelope;
	}

	void PresenceTable::keep(const std::string& p_environment_id, const Envelope& p_envelope) {
		m_entries.erase(p_environment_id);
		if (const auto* l_presence = std::get_if<Presence>(&p_envelope.m_payload); l_presence && l_presence->m_online) {
			m_entries[p_environment_id].m_envelope = p_envelope;
		}
	}

	void PresenceTable::fold(const Envelope& p_envelope) {
		fold_event(
			m_entries, p_envelope,
			[](Entry& p_entry, const std::string& p_agent_id) {
				p_entry.index();
				p_entry.remove_agent(p_agent_id);
			},
			[](Entry& p_entry, const std::string& p_agent_id, const std::string& p_agent_name) {
				p_entry.add_agent(p_agent_id, p_agent_name);
			},
			[](Entry& p_entry) -> Envelope& { return p_entry.m_envelope; });
	}

	void PresenceTable::forget(const std::string& p_environment_id) {
		m_entries.erase(p_environment_id);
	}

	void PresenceTable::forget_node(const std::string& p_node_id) {
		std::erase_if(m_entries, [&p_node_id](const auto& p_entry) {
			const auto* l_presence = std::get_if<Presence>(&p_entry.second.m_envelope.m_payload);
			return l_presence && l_presence->m_node_id == p_node_id;
		});
	}

	void PresenceTable::clear() {
		m_entries.clear();
	}

	std::optional<Envelope> PresenceTable::find(const std::string& p_environment_id) const {
		const auto l_it = m_entries.find(p_environment_id);
		if (l_it == m_entries.end()) {
			return std::nullopt;
		}
		return l_it->second.whole();
	}

	std::vector<std::pair<std::string, Envelope>> PresenceTable::all() const {
		std::vector<std::pair<std::string, Envelope>> l_presences;
		l_presences.reserve(m_entries.size());
		for (const auto& [l_environment, l_entry]: m_entries) {
			l_presences.emplace_back(l_environment, l_entry.whole());
		}
		return l_presences;
	}

} // namespace cam::transport
