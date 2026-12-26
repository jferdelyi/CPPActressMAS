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
// oracle by iso.ColorGame.
// Port of the C# example E12 Simple Observables/ColorGame (ActressMAS v3.1): three agents publish a color; each sees
// the agents whose color is the one it looks for (its perception filter), says what it saw, then draws a new color.
// Sequential, fixed order, 10 turns; the colors are drawn as the C# draws them (the seed of its oracle).

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include <DotNet.hpp>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/util/DotnetRandom.h>

class Colors {
	public:
		static std::string generate_color() {
			static const std::vector<std::string> s_colors{"red", "green", "blue"};
			static cam::DotnetRandom s_rand(cam::dotnet::next_site_seed("Program.cs:119"));
			return s_colors[s_rand.next(static_cast<std::int32_t>(s_colors.size()))];
		}
};

struct Observables {
		std::string m_name;
		std::string m_color;
};

class MyAgent : public cam::Agent {
	private:
		std::vector<Observables> m_observable_agents;
		std::string m_color;

	protected:
		explicit MyAgent(const std::string& p_name) : Agent(p_name) {}

	public:
		[[nodiscard]] virtual bool perception_filter(const Observables& p_observed) const = 0;

		void set_color(const std::string& p_color) {
			m_color = p_color;
			show(Observables{get_name(), p_color});
		}

		void see() {
			std::cout << "I am " << get_name() << ". I am looking around..." << std::endl;
			m_observable_agents.clear();
			for (const auto& l_seen: look<Observables>()) {
				if (perception_filter(l_seen.m_view)) {
					m_observable_agents.push_back(l_seen.m_view);
				}
			}
		}

		void default_action() override {
			see();
			if (m_observable_agents.empty()) {
				std::cout << "I did't see anything interesting";
			} else {
				std::cout << "I saw: ";
				for (const auto& l_observed: m_observable_agents) {
					std::cout << l_observed.m_name << " (" << l_observed.m_color << ") ";
				}
			}

			set_color(Colors::generate_color());

			std::cout << "\r\nMy color is now " << m_color << std::endl;
			std::cout << "-------------------------------------------" << std::endl;
		}
};

class Agent1 final : public MyAgent {
	public:
		explicit Agent1(const std::string& p_name) : MyAgent(p_name) {}

		void setup() override { set_color("red"); }

		[[nodiscard]] bool perception_filter(const Observables& p_observed) const override {
			return p_observed.m_color == "green";
		}
};

class Agent2 final : public MyAgent {
	public:
		explicit Agent2(const std::string& p_name) : MyAgent(p_name) {}

		void setup() override { set_color("green"); }

		[[nodiscard]] bool perception_filter(const Observables& p_observed) const override {
			return p_observed.m_color == "blue";
		}
};

class Agent3 final : public MyAgent {
	public:
		explicit Agent3(const std::string& p_name) : MyAgent(p_name) {}

		void setup() override { set_color("blue"); }

		[[nodiscard]] bool perception_filter(const Observables& p_observed) const override {
			return p_observed.m_color == "red";
		}
};

int main() {
	cam::Environment l_environment(
		{.m_turns = 10,
		 .m_mode = cam::EnvironmentMasMode::Sequential,
		 .m_seed = static_cast<unsigned int>(cam::dotnet::next_site_seed("EnvironmentMas.cs:61")),
		 .m_random = cam::dotnet::random_engine()});

	l_environment.add<Agent1>("Agent1");
	l_environment.add<Agent2>("Agent2");
	l_environment.add<Agent3>("Agent3");

	l_environment.start();
	return 0;
}
