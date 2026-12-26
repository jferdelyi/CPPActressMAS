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

// Harness program of the oracle tests (tests/iso): the C# original as it is, its bugs included, compared with its
// oracle by iso.NumberGame.
// Port of the C# example E12 Simple Observables/NumberGame (ActressMAS v3.1): three agents publish a number between 0
// and 30, written with two decimals; each sees the agents whose number is within 10 of its own, then draws another.
// Sequential, fixed order, 10 turns; the numbers are drawn as the C# draws them (the seed of its oracle).

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include <DotNet.hpp>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/util/DotnetRandom.h>

class Numbers {
	public:
		static double generate_number() {
			static cam::DotnetRandom s_rand(cam::dotnet::next_site_seed("Program.cs:90"));
			return s_rand.next_double() * 30;
		}
};

struct Observables {
		std::string m_name;
		std::string m_number;
};

class MyAgent final : public cam::Agent {
	private:
		std::vector<Observables> m_observable_agents;
		Observables m_observables;

		// The number is kept as its text with two decimals, and read back for the comparison (Convert.ToDouble)
		[[nodiscard]] static double to_double(const Observables& p_observables) {
			return cam::dotnet::to_double(p_observables.m_number);
		}

	public:
		explicit MyAgent(const std::string& p_name) : Agent(p_name) {}

		void setup() override {
			m_observables = {get_name(), cam::dotnet::format_fixed(Numbers::generate_number(), 2)};
			show(m_observables);
		}

		[[nodiscard]] bool perception_filter(const Observables& p_observed) const {
			const double l_my_number = to_double(m_observables);
			const double l_observed_number = to_double(p_observed);
			return std::fabs(l_my_number - l_observed_number) < 10;
		}

		void see() {
			m_observable_agents.clear();
			for (const auto& l_seen: look<Observables>()) {
				if (perception_filter(l_seen.m_view)) {
					m_observable_agents.push_back(l_seen.m_view);
				}
			}
		}

		void default_action() override {
			see();
			std::cout << "I am " << get_name() << ". ";

			if (m_observable_agents.empty()) {
				std::cout << "I did't see anything interesting." << std::endl;
			} else {
				std::cout << "My number is " << m_observables.m_number << " and I saw:" << std::endl;
				for (const auto& l_observed: m_observable_agents) {
					std::cout << l_observed.m_name << " with number = " << l_observed.m_number << std::endl;
				}
			}

			m_observables.m_number = cam::dotnet::format_fixed(Numbers::generate_number(), 2);
			show(m_observables);

			std::cout << "My number is now " << m_observables.m_number << std::endl;
			std::cout << "----------------------------------------------" << std::endl;
		}
};

int main() {
	cam::Environment l_environment(
		{.m_turns = 10,
		 .m_mode = cam::EnvironmentMasMode::Sequential,
		 .m_seed = static_cast<unsigned int>(cam::dotnet::next_site_seed("EnvironmentMas.cs:61")),
		 .m_random = cam::dotnet::random_engine()});

	l_environment.add<MyAgent>("Agent1");
	l_environment.add<MyAgent>("Agent2");
	l_environment.add<MyAgent>("Agent3");

	l_environment.start();
	return 0;
}
