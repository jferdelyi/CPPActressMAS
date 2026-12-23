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

namespace cam {

	/**
	 * What a request of the administration channel (cam-admin) may do, given by where it comes from (docs/ADMIN.md).
	 **/
	enum class AdminRole : std::uint8_t {
		/**
		 * Nothing: every request is refused.
		 **/
		None,

		/**
		 * Read: what an environment is, its agents, one agent, the agent types it accepts.
		 **/
		Read,

		/**
		 * Read and act: pause, resume and step the simulation; add, remove and move agents.
		 **/
		Act
	};

	/**
	 * The role of the requests of the administration channel, by where they come from. A request from an agent of the
	 * environment acts; one from an adapter takes the role given to Environment::attach(). Nothing here tells two persons
	 * of a network apart: that needs a signed identity.
	 **/
	struct AdminRights {
		/**
		 * A request through a transport that never leaves this machine (the loopback): from this process, or from a
		 * process of the same user on this machine.
		 **/
		AdminRole m_machine = AdminRole::Act;

		/**
		 * A request through a network transport (Zenoh, MQTT): from anyone who joins the namespace.
		 **/
		AdminRole m_network = AdminRole::Read;
	};

} // namespace cam
