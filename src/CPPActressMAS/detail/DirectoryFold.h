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

#include <variant>

#include <CPPActressMAS/transport/Envelope.h>

/**
 * CPPActressMAS transport layer.
 **/
namespace cam::transport {

	/**
	 * The one reading of a directory event: what fold_directory() and PresenceTable do with it.
	 * @param p_presences The presences, by environment id
	 * @param p_envelope The directory event
	 * @param p_remove Removes an agent, by its id, from a presence
	 * @param p_add Adds an agent, by its id and its name, to a presence
	 * @param p_kept Gives the envelope of a presence
	 **/
	template<class Presences, class Remove, class Add, class Kept>
	void fold_event(Presences& p_presences, const Envelope& p_envelope, const Remove& p_remove, const Add& p_add,
					const Kept& p_kept) {
		const auto* l_event = std::get_if<DirectoryEvent>(&p_envelope.m_payload);
		if (!l_event || p_envelope.m_kind != EnvelopeKind::Directory) {
			return;
		}
		if (l_event->m_event == DirectoryEventKind::AgentMoved && !l_event->m_previous_environment_id.empty()) {
			if (const auto l_previous = p_presences.find(l_event->m_previous_environment_id);
				l_previous != p_presences.end()) {
				p_remove(l_previous->second, l_event->m_agent_id);
			}
		}
		const auto l_entry = p_presences.find(l_event->m_environment_id);
		if (l_entry == p_presences.end() || !std::holds_alternative<Presence>(p_kept(l_entry->second).m_payload)) {
			return;
		}
		p_remove(l_entry->second, l_event->m_agent_id);
		if (l_event->m_event != DirectoryEventKind::AgentRemoved) {
			p_add(l_entry->second, l_event->m_agent_id, l_event->m_agent_name);
		}
		// Same stream as the presence: the newcomer continues from this event, never from an older one delivered late
		Envelope& l_kept = p_kept(l_entry->second);
		if (p_envelope.m_sender_environment == l_kept.m_sender_environment && p_envelope.m_epoch == l_kept.m_epoch &&
			p_envelope.m_sequence > l_kept.m_sequence) {
			l_kept.m_sequence = p_envelope.m_sequence;
		}
	}

} // namespace cam::transport
