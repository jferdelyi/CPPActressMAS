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

// Two agents write to each other by name. Alice sends "ping" to Bob, Bob answers its sender with "pong", three times;
// then Alice says goodbye and both stop.

#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [reply]
	class Bob final : public cam::Agent {
		public:
			explicit Bob(const std::string& p_name) : Agent(p_name) {}

			// Each message received, one call per message
			void action(const cam::MessagePointer& p_message) override {
				std::cout << get_name() << ": " << p_message->as_text() << " from " << p_message->get_sender_name()
						  << std::endl;
				if (p_message->as_text() == "goodbye") {
					stop();
				} else {
					send(p_message->get_sender(), "pong");  // the sender, by its id
				}
			}
	};
	//! [reply]

	//! [send]
	class Alice final : public cam::Agent {
		private:
			int m_round = 1;

		public:
			explicit Alice(const std::string& p_name) : Agent(p_name) {}

			void setup() override { send_by_name("bob", "ping 1"); }

			void action(const cam::MessagePointer& p_message) override {
				std::cout << get_name() << ": " << p_message->as_text() << " from " << p_message->get_sender_name()
						  << std::endl;
				if (m_round == 3) {
					send_by_name("bob", "goodbye");
					stop();
				} else {
					m_round++;
					send_by_name("bob", "ping " + std::to_string(m_round));
				}
			}
	};
	//! [send]

} // namespace

int main() {
	cam::Environment l_environment;
	l_environment.add<Alice>("alice");
	l_environment.add<Bob>("bob");
	l_environment.start();
	return 0;
}
