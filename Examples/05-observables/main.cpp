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

// Seeing the others without a message. The lighthouse shows its light, on, off, on, for three turns; the ships watch
// whoever shows a light, and say what they see. Once the lighthouse has stopped, they are told so and stop too.

#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [publish]
	// What a lighthouse shows: any type of the program
	struct Light {
			bool m_is_on;
	};

	class Lighthouse final : public cam::Agent {
		public:
			explicit Lighthouse(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				if (turn() == 4) {
					stop();
					return;
				}
				show(Light{turn() % 2 == 1});  // in place of what it showed before
			}
	};
	//! [publish]

	//! [see]
	class Ship final : public cam::Agent {
		public:
			explicit Ship(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				// Called when an agent shows a light, whoever it is, and when it is gone; nothing to do in between
				watch<Light>([this](const cam::Change<Light>& p_light) {
					if (p_light.m_view) {
						cam::print(name(), " sees the light ", p_light.m_view->m_is_on ? "on" : "off");
					} else {
						cam::print(name(), ": the light is gone");
						stop();
					}
				});
			}
	};
	//! [see]

}  // namespace

int main() {
	//! [mode]
	// One agent after the other, in the order they were added: each ship hears of the light in the turn that shows it. In
	// parallel, all of them would hear of it in the next turn.
	cam::Environment l_environment({.m_mode = cam::Mode::Sequential});
	//! [mode]
	l_environment.add<Lighthouse>("lighthouse");
	l_environment.add<Ship>("ship-1");
	l_environment.add<Ship>("ship-2");
	l_environment.start();
	return 0;
}
