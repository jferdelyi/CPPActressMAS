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

// A message to everyone, then to a group. The coach tells every agent the time of the training, then tells the red
// team alone, by the fragment "red-" that their names share, to bring the ball. A player stops at its first turn
// without a message once it has heard something.

#include <iostream>
#include <mutex>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	// The players print in the same turn, from several threads: one at a time
	std::mutex s_console;

	//! [broadcast]
	class Coach final : public cam::Agent {
		public:
			explicit Coach(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				broadcast("training at nine");  // every agent but the coach
				send_by_fragment_name("red-", "bring the ball", false);  // every agent whose name holds "red-"
				stop();
			}
	};
	//! [broadcast]

	class Player final : public cam::Agent {
		private:
			int m_heard = 0;

		public:
			explicit Player(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				m_heard++;
				const std::lock_guard l_lock(s_console);
				std::cout << get_name() << " heard: " << p_message->as_text() << std::endl;
			}

			// A turn without a message: nothing more is coming
			void default_action() override {
				if (m_heard > 0) {
					stop();
				}
			}
	};

} // namespace

int main() {
	cam::Environment l_environment;
	l_environment.add<Coach>("coach");
	l_environment.add<Player>("red-ann");
	l_environment.add<Player>("red-ben");
	l_environment.add<Player>("blue-cid");
	l_environment.start();
	return 0;
}
