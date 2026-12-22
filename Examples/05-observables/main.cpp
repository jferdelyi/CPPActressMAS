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

// Seeing the others without a message. The lighthouse writes its light in its observables, on, off, on, for three turns;
// the ships, built to observe, see it through their perception filter and say what they see. Once the lighthouse
// has stopped, a ship sees nothing more and stops too.

#include <iostream>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [publish]
	class Lighthouse final : public cam::Agent {
		private:
			int m_turn = 0;

		public:
			explicit Lighthouse(const std::string& p_name) : Agent(p_name) {}

			// What it writes here, the others see once its turn is over
			void default_action() override {
				m_turn++;
				if (m_turn == 4) {
					stop();
					return;
				}
				(*m_observables)["light"] = m_turn % 2 == 1 ? "on" : "off";
			}
	};
	//! [publish]

	//! [see]
	class Ship final : public cam::Agent {
		private:
			std::vector<cam::ObservablesPointer> m_seen;
			bool m_has_seen = false;

		public:
			explicit Ship(const std::string& p_name) : Agent(p_name, true) {}  // true: it observes the others

			// Which of the others it sees: here, whoever has a light
			[[nodiscard]] bool perception_filter(const cam::ObservablesPointer& p_observed) const override {
				return p_observed->contains("light");
			}

			// Called before its action, with the observables its filter kept
			void see(const std::vector<cam::ObservablesPointer>& p_observed) override { m_seen = p_observed; }

			void default_action() override {
				if (m_seen.empty()) {
					if (m_has_seen) {
						std::cout << get_name() << ": the light is gone" << std::endl;
						stop();
					}
					return;
				}
				m_has_seen = true;
				std::cout << get_name() << " sees the light " << m_seen.front()->at("light").get<std::string>()
						  << std::endl;
			}
	};
	//! [see]

}  // namespace

int main() {
	//! [mode]
	// One agent after the other, in the order they were added: each ship looks once the lighthouse has written. In
	// parallel, a ship could look before or after the lighthouse writes in the same turn.
	cam::Environment l_environment({.m_mode = cam::EnvironmentMasMode::Sequential});
	//! [mode]
	l_environment.add<Lighthouse>("lighthouse");
	l_environment.add<Ship>("ship-1");
	l_environment.add<Ship>("ship-2");
	l_environment.start();
	return 0;
}
