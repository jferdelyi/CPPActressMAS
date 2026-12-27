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

#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [broadcast]
	class Coach final : public cam::Agent {
		public:
			explicit Coach(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				broadcast("training at nine");  // every agent but the coach
				send_by_fragment_name("red-", "bring the ball",
									  {.m_to_all = true});  // every agent whose name holds "red-"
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
				// The players print in the same turn, from several threads: each line stays whole
				cam::print(name(), " heard: ", p_message->as_text());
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
