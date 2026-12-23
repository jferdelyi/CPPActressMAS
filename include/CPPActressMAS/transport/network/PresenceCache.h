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

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <CPPActressMAS/transport/Endpoint.h>

/**
 * CPPActressMAS transport layer.
 **/
namespace cam::transport {

	/**
	 * Fold a directory event into presences kept by environment id: the agent joins or leaves the presence of its
	 * environment, which takes the number of the event (a newcomer given that presence continues its stream from the next
	 * event), and an agent that moved leaves the presence it came from.
	 * @param p_presences The presence envelopes, by environment id
	 * @param p_envelope The directory event, as published
	 * @snippet usages/transport.cpp fold
	 **/
	void fold_directory(std::map<std::string, Envelope>& p_presences, const Envelope& p_envelope);

	/**
	 * Current presence of each environment seen by a transport, local or from the network: the last
	 * presence published, kept up to date with the directory events that follow it, replayed to the
	 * endpoints attached later and served to the peers that ask for it. Thread-safe.
	 **/
	class PresenceCache final {
	private:
		/**
		 * Guards m_entries.
		 **/
		mutable std::mutex m_mutex;

		/**
		 * Current presence envelope of each environment, by environment id.
		 **/
		std::map<std::string, Envelope> m_entries;

	public:
		/**
		 * Take an envelope published on a presence key into account: a presence replaces the entry of its
		 * environment (an offline one removes it), a directory event updates the agents of the entries.
		 * @param p_address The key it travels on
		 * @param p_envelope The envelope, decoded
		 * @snippet usages/transport.cpp receive
		 **/
		void remember(const Address& p_address, const Envelope& p_envelope);

		/**
		 * Forget an environment.
		 * @param p_environment_id The environment
		 * @snippet usages/transport.cpp attach
		 **/
		void forget(const std::string& p_environment_id);

		/**
		 * The current presence of an environment.
		 * @param p_environment_id The environment
		 * @return A copy of the envelope, or nothing
		 * @snippet usages/transport.cpp receive
		 **/
		[[nodiscard]] std::optional<Envelope> find(const std::string& p_environment_id) const;

		/**
		 * Deliver every remembered presence but its own to an endpoint.
		 * @param p_endpoint The endpoint
		 * @snippet usages/transport.cpp attach
		 **/
		void replay(Endpoint& p_endpoint) const;
	};

} // namespace cam::transport
