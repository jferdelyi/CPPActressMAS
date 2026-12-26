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
#include <utility>

#include <CPPActressMAS/detail/DirectoryFold.h>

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
		fold_event(
			p_presences, p_envelope,
			[](Envelope& p_kept, const std::string& p_agent_id) {
				if (auto* l_presence = std::get_if<Presence>(&p_kept.m_payload)) {
					remove_agent(*l_presence, p_agent_id);
				}
			},
			[](Envelope& p_kept, const std::string& p_agent_id, const std::string& p_agent_name) {
				std::get<Presence>(p_kept.m_payload).m_agents.emplace_back(p_agent_id, p_agent_name);
			},
			[](Envelope& p_kept) -> Envelope& { return p_kept; });
	}

	void PresenceCache::remember(const Address& p_address, const Envelope& p_envelope) {
		if (p_address.m_kind != AddressKind::EnvPresence) {
			return;
		}
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		if (p_envelope.m_kind == EnvelopeKind::Presence && std::holds_alternative<Presence>(p_envelope.m_payload)) {
			m_entries.keep(p_address.m_target, p_envelope);
			return;
		}
		// Keep the agent lists current: the presence of an environment is what a newcomer will get.
		m_entries.fold(p_envelope);
	}

	void PresenceCache::forget(const std::string& p_environment_id) {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		m_entries.forget(p_environment_id);
	}

	std::optional<Envelope> PresenceCache::find(const std::string& p_environment_id) const {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		return m_entries.find(p_environment_id);
	}

	void PresenceCache::replay(Endpoint& p_endpoint) const {
		std::vector<std::pair<std::string, Envelope>> l_entries;
		{
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			l_entries = m_entries.all();
		}
		for (auto& [l_environment, l_envelope]: l_entries) {
			if (l_environment == p_endpoint.environment_id()) {
				continue;
			}
			p_endpoint.deliver(Address{AddressKind::EnvPresence, p_endpoint.ns(), l_environment},
							   std::move(l_envelope));
		}
	}

} // namespace cam::transport
