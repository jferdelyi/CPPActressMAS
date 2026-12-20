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

// The first example: one agent in an environment. The agent greets once in its setup, then counts its turns, and
// stops itself after the third; an environment with no agent left ends its simulation.

#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [agent]
	class Greeter final : public cam::Agent {
		private:
			int m_turn = 0;

		public:
			explicit Greeter(const std::string& p_name) : Agent(p_name) {}

			// Once, before the first turn of the agent
			void setup() override {
				std::cout << "Hello, I am " << get_name() << std::endl;
			}

			// Each turn in which no message came
			void default_action() override {
				m_turn++;
				std::cout << get_name() << ": turn " << m_turn << std::endl;
				if (m_turn == 3) {
					std::cout << get_name() << ": goodbye" << std::endl;
					stop();
				}
			}
	};
	//! [agent]

} // namespace

int main() {
	//! [environment]
	cam::Environment l_environment;
	l_environment.add<Greeter>("greeter");
	l_environment.start();  // returns once no agent is left
	//! [environment]
	return 0;
}
