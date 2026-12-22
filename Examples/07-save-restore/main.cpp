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

// Saving the state of an agent and taking it back. The counter counts three turns, saves its state as a JSON value
// (save_state) and sends it to the archive before it stops. The archive builds a new counter, gives it the saved state
// (load_state) and adds it to the environment: the new counter goes on from three.

#include <iostream>
#include <memory>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [state]
	class Counter final : public cam::Agent {
		private:
			int m_count = 0;

		public:
			explicit Counter(const std::string& p_name) : Agent(p_name) {}

			// The fields that make its state, and how to take them back
			[[nodiscard]] json save_state() const override { return {{"count", m_count}}; }

			void load_state(const json& p_state) override { m_count = p_state.at("count").get<int>(); }

			void default_action() override {
				m_count++;
				std::cout << get_name() << ": " << m_count << std::endl;
				if (m_count == 3) {
					std::cout << get_name() << ": saved " << save_state().dump() << std::endl;
					send_by_name("archive", save_state());
					stop();
				} else if (m_count == 6) {
					stop();
				}
			}
	};
	//! [state]

	//! [restore]
	class Archive final : public cam::Agent {
		public:
			explicit Archive(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				auto l_counter = std::make_shared<Counter>("counter");
				l_counter->load_state(p_message->as_json());
				get_environment()->add(l_counter);  // a new agent, with a new id, from the next turn
				std::cout << get_name() << ": restored " << p_message->as_json().dump() << std::endl;
				stop();
			}
	};
	//! [restore]

} // namespace

int main() {
	cam::Environment l_environment;
	l_environment.add<Counter>("counter");
	l_environment.add<Archive>("archive");
	l_environment.start();
	return 0;
}
