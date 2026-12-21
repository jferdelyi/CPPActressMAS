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

#include <CPPActressMAS/transport/network/PresenceCache.h>

#include <algorithm>

namespace cam::transport {

	namespace {

		// Removes an agent from the agents of a presence
		void remove_agent(Presence& p_presence, const std::string& p_agent_id) {
			p_presence.m_agents.erase(std::remove_if(p_presence.m_agents.begin(), p_presence.m_agents.end(),
													 [&](const auto& p_agent) { return p_agent.first == p_agent_id; }),
									  p_presence.m_agents.end());
		}

	} // namespace

	void fold_directory(std::map<std::string, Envelope>& p_presences, const Envelope& p_envelope) {
		const auto* l_event = std::get_if<DirectoryEvent>(&p_envelope.m_payload);
		if (!l_event || p_envelope.m_kind != EnvelopeKind::Directory) {
			return;
		}
		if (l_event->m_event == DirectoryEventKind::AgentMoved && !l_event->m_previous_environment_id.empty()) {
			if (const auto l_previous = p_presences.find(l_event->m_previous_environment_id);
				l_previous != p_presences.end()) {
				if (auto* l_presence = std::get_if<Presence>(&l_previous->second.m_payload)) {
					remove_agent(*l_presence, l_event->m_agent_id);
				}
			}
		}
		const auto l_entry = p_presences.find(l_event->m_environment_id);
		if (l_entry == p_presences.end()) {
			return;
		}
		auto* l_presence = std::get_if<Presence>(&l_entry->second.m_payload);
		if (!l_presence) {
			return;
		}
		remove_agent(*l_presence, l_event->m_agent_id);
		if (l_event->m_event != DirectoryEventKind::AgentRemoved) {
			l_presence->m_agents.emplace_back(l_event->m_agent_id, l_event->m_agent_name);
		}
		// Same stream as the presence: the newcomer continues from this event, never from an older one delivered late
		Envelope& l_kept = l_entry->second;
		if (p_envelope.m_sender_environment == l_kept.m_sender_environment && p_envelope.m_epoch == l_kept.m_epoch &&
			p_envelope.m_sequence > l_kept.m_sequence) {
			l_kept.m_sequence = p_envelope.m_sequence;
		}
	}

	void PresenceCache::remember(const Address& p_address, const Envelope& p_envelope) {
		if (p_address.m_kind != AddressKind::EnvPresence) {
			return;
		}
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		if (const auto* l_presence = std::get_if<Presence>(&p_envelope.m_payload);
			l_presence && p_envelope.m_kind == EnvelopeKind::Presence) {
			if (l_presence->m_online) {
				m_entries[p_address.m_target] = p_envelope;
			} else {
				m_entries.erase(p_address.m_target);
			}
			return;
		}
		// Keep the agent lists current: the presence of an environment is what a newcomer will get.
		fold_directory(m_entries, p_envelope);
	}

	void PresenceCache::forget(const std::string& p_environment_id) {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		m_entries.erase(p_environment_id);
	}

	std::optional<Envelope> PresenceCache::find(const std::string& p_environment_id) const {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		const auto l_it = m_entries.find(p_environment_id);
		if (l_it == m_entries.end()) {
			return std::nullopt;
		}
		return l_it->second;
	}

	void PresenceCache::replay(Endpoint& p_endpoint) const {
		std::vector<std::pair<std::string, Envelope>> l_entries;
		{
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			for (const auto& [l_environment, l_envelope]: m_entries) {
				if (l_environment != p_endpoint.environment_id()) {
					l_entries.emplace_back(l_environment, l_envelope);
				}
			}
		}
		for (auto& [l_environment, l_envelope]: l_entries) {
			p_endpoint.deliver(Address{AddressKind::EnvPresence, p_endpoint.ns(), l_environment},
							   std::move(l_envelope));
		}
	}

} // namespace cam::transport
