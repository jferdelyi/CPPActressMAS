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

// Seeing the others without a message. The lighthouse shows its light, on, off, on, for three turns; the ships look for
// whoever shows a light, and say what they see. Once the lighthouse has stopped, a ship sees nothing more and stops too.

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
		private:
			bool m_has_seen = false;

		public:
			explicit Ship(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				// The agents that show a light, whoever they are; the other ships show nothing
				const cam::Look<Light> l_lights = look<Light>();
				for (const auto& l_seen: l_lights) {
					cam::print(get_name(), " sees the light ", l_seen.m_view.m_is_on ? "on" : "off");
					m_has_seen = true;
				}
				if (m_has_seen && l_lights.empty()) {
					cam::print(get_name(), ": the light is gone");
					stop();
				}
			}
	};
	//! [see]

}  // namespace

int main() {
	//! [mode]
	// One agent after the other, in the order they were added: each ship looks once the lighthouse has shown its light. In
	// parallel, all of them would see the light of the turn before.
	cam::Environment l_environment({.m_mode = cam::EnvironmentMasMode::Sequential});
	//! [mode]
	l_environment.add<Lighthouse>("lighthouse");
	l_environment.add<Ship>("ship-1");
	l_environment.add<Ship>("ship-2");
	l_environment.start();
	return 0;
}
