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

#include <functional>
#include <memory>

/**
 * CPPActressMAS
 **/
namespace cam {

	class Environment;

	/**
	 * A simulation that runs in its own thread (Environment::start_in_background). When it goes away, the simulation is
	 * stopped and awaited; so it must go away before its environment, as when it is declared after it.
	 **/
	class Run final {
		friend Environment;

	private:
		/**
		 * The thread, and what it leaves.
		 **/
		struct State;

		/**
		 * Null once moved from.
		 **/
		std::unique_ptr<State> m_state;

		/**
		 * Starts a simulation (Environment only).
		 * @param p_simulation What the thread runs
		 * @param p_stop Asks it to end
		 * @param p_stopped Called once it has ended after p_stop
		 **/
		Run(std::function<void()> p_simulation, std::function<void()> p_stop, std::function<void()> p_stopped);

		/**
		 * Stops the simulation if it still runs, and waits for its end.
		 **/
		void end();

	public:
		/**
		 * Takes the simulation of another one.
		 * @param p_other The other one, which has none left
		 **/
		Run(Run&& p_other) noexcept;

		/**
		 * Ends the simulation it had, then takes the one of another.
		 * @param p_other The other one, which has none left
		 * @return Itself
		 **/
		Run& operator=(Run&& p_other) noexcept;

		/**
		 * Not copied.
		 **/
		Run(const Run&) = delete;

		/**
		 * Not copied.
		 **/
		Run& operator=(const Run&) = delete;

		/**
		 * Stops the simulation (Environment::stop) and waits for its end. An exception that wait() did not give is
		 * written on the standard error.
		 * @snippet 06-ask/main.cpp ask
		 **/
		~Run();

		/**
		 * Waits for the end of the simulation, without stopping it. The exception that ended it, if any, comes out of
		 * here as it would come out of Environment::start(), once.
		 * @snippet 08-migration/main.cpp environments
		 **/
		void wait();
	};

} // namespace cam
