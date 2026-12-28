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
#include <optional>
#include <string>
#include <vector>

#include <CPPActressMAS/AdminRights.h>
#include <CPPActressMAS/NetworkConfig.h>
#include <CPPActressMAS/transport/Types.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * Environments execution modes.
	 **/
	enum class Mode : std::uint8_t { Parallel, Sequential, SequentialRandom };

	/**
	 * Generator of the random order and of random_agent: Mt19937 draws the same numbers with every standard
	 * library; DotNet draws as the seeded System.Random of .NET (seeded with the int value of the seed), so that a port
	 * follows the order of the C# exactly.
	 **/
	enum class RandomEngine : std::uint8_t { Mt19937, DotNet };

	/**
	 * Configuration of an environment, written with designated initializers:
	 * cam::Environment l_environment({.m_turns = 100, .m_mode = cam::Mode::Sequential});
	 * m_turns: maximum number of turns, 0 for no limit; m_delay_after_turn: in milliseconds; m_seed: seed of the
	 * random order, drawn at random when absent; m_random: its generator; m_network: protocol, host, port
	 * and namespace, the environment connects at its first start() unless the protocol is None (an invalid namespace
	 * throws std::invalid_argument); m_endpoint: name and limits of that connection; m_accepted_agent_types: wire names of
	 * the agent types that may arrive here by migration (when absent, every type of the catalogue from this machine, none
	 * from the network but those of Environment::register_agent_type());
	 * m_run_setup_separately: false to run the setup of an agent in the same turn as its first action.
	 **/
	struct EnvironmentConfig {
		/**
		 * Maximum number of turns, 0 for no limit.
		 **/
		int m_turns = 0;

		/**
		 * Execution mode of the turns.
		 * @snippet 05-observables/main.cpp mode
		 **/
		Mode m_mode = Mode::Parallel;

		/**
		 * Delay after each turn, in milliseconds.
		 * @snippet 13-game-of-life/main.cpp window
		 **/
		int m_delay_after_turn = 0;

		/**
		 * Seed of the random order, drawn at random when absent.
		 **/
		std::optional<unsigned int> m_seed{};

		/**
		 * Generator of the random order and of random_agent.
		 **/
		RandomEngine m_random = RandomEngine::Mt19937;

		/**
		 * Network: protocol, meeting point (host and port) and namespace; the environment connects at its first start()
		 * unless the protocol is None (the loopback of the process, in its namespace).
		 **/
		NetworkConfig m_network{};

		/**
		 * Name and limits of that connection.
		 **/
		EndpointConfig m_endpoint{};

		/**
		 * Wire names of the agent types that may arrive by migration. Absent: every type of the catalogue from this machine;
		 * from the network, only those given to Environment::register_agent_type().
		 **/
		std::optional<std::vector<std::string>> m_accepted_agent_types{};

		/**
		 * True: setup() runs alone at the first turn of an agent, as the C#; false: in that turn, setup() runs once, then
		 * the action, in every mode, an agent that arrives by migration included.
		 **/
		bool m_run_setup_separately = true;

		/**
		 * True: the simulation ends when no agent is left, as the C#; an agent that left and waits for the proof of
		 * its start counts as left only once proved (if its destination releases it, it runs here again). False: an
		 * environment with no agent stops running turns and sleeps until something arrives (an agent added or arriving
		 * by migration, a message, a request or its reply, a presence, stop()), then runs its turns again once it has
		 * an agent; stop() ends it.
		 **/
		bool m_stop_if_empty = true;

		/**
		 * True: the environment answers the requests of the administration channel (cam-admin: what it is, its agents,
		 * what an agent shows and its saved state; its pause and its turns; agents added, removed and moved; at its
		 * turn boundary). False: they get an error.
		 **/
		bool m_admin = true;

		/**
		 * What the requests of the administration channel may do, by where they come from: by default this machine acts
		 * and a network reads.
		 **/
		AdminRights m_admin_rights{};
	};

} // namespace cam
