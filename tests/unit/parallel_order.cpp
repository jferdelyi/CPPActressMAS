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

// Order of the agents of an environment, the one of their addition, in Parallel mode as in the Sequential ones:
// all_agents (AllAgents), get_filtered_agents (FilteredAgents), random_agent (RandomAgent), the perception
// (GetListOfObservableAgents) and the exceptions of a turn. The Parallel mode of the C# follows its
// ConcurrentDictionary, whose order .NET does not guarantee. Agents record into a Recorder and never assert.

#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

#include <CPPActressMAS/AggregateException.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/util/DotnetRandom.h>

#include "Recorder.hpp"

namespace {

	using Mode = cam::EnvironmentMasMode;

	cam::test::Recorder g_recorder;

	const std::vector<std::string> s_added{"planet", "explorer1", "explorer2", "explorer3", "explorer4", "explorer5"};

	// Shows its name; the planet looks at every other agent and records the names it sees, in their order.
	struct Named final : cam::Agent {
		explicit Named(const std::string& p_name) : Agent(p_name, true) {}
		void setup() override { (*m_observables)["Name"] = get_name(); }
		[[nodiscard]] bool perception_filter(const cam::ObservablesPointer&) const override {
			return get_name() == "planet";
		}
		void see(const std::vector<cam::ObservablesPointer>& p_observable_agents) override {
			std::string l_names;
			for (const auto& l_observed: p_observable_agents) {
				l_names += (l_names.empty() ? "" : " ") + l_observed->at("Name").get<std::string>();
			}
			g_recorder.record("saw:" + l_names);
		}
	};

	// Stops at its first action when odd.
	struct Child final : cam::Agent {
		Child(const std::string& p_name, const bool p_stops) : Agent(p_name), m_stops(p_stops) {}
		void default_action() override {
			if (m_stops) {
				stop();
			}
		}

	private:
		bool m_stops;
	};

	// Adds a child at each of its actions, from the thread that runs it.
	struct Spawner final : cam::Agent {
		explicit Spawner(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			get_environment()->add<Child>(get_name() + "-" + std::to_string(m_children), m_children % 2 == 1);
			m_children++;
		}

	private:
		int m_children = 0;
	};

	// Throws at its first action.
	struct Thrower final : cam::Agent {
		explicit Thrower(const std::string& p_name) : Agent(p_name) {}
		void default_action() override { throw std::runtime_error(get_name()); }
	};

	std::vector<std::string> names_of(const cam::Environment& p_environment, const std::vector<cam::AgentId>& p_ids) {
		std::vector<std::string> l_names;
		for (const auto& l_id: p_ids) {
			l_names.push_back(p_environment.get_agent_name(l_id).value_or("?"));
		}
		return l_names;
	}

	template<typename T> void add_all(cam::Environment& p_environment) {
		for (const auto& l_name: s_added) {
			p_environment.add<T>(l_name);
		}
	}

}  // namespace

TEST_SUITE("parallel order") {

	TEST_CASE("all_agents and get_filtered_agents follow the addition, before and after the first turn") {
		cam::Environment l_environment(1, Mode::Parallel);
		add_all<Named>(l_environment);
		CHECK(names_of(l_environment, l_environment.all_agents()) == s_added);  // added, not inserted yet
		l_environment.start();
		CHECK(names_of(l_environment, l_environment.all_agents()) == s_added);
		CHECK(names_of(l_environment, l_environment.get_filtered_agents("explorer")) ==
			  std::vector<std::string>{"explorer1", "explorer2", "explorer3", "explorer4", "explorer5"});
		CHECK(names_of(l_environment, l_environment.get_filtered_agents("explorer", true)) ==
			  std::vector<std::string>{"explorer1"});
	}

	TEST_CASE("a removed agent leaves the order and an agent added again comes last") {
		cam::Environment l_environment(0, Mode::Parallel);
		add_all<Named>(l_environment);
		l_environment.remove(l_environment.get_first_agent_by_name("explorer4").value());
		CHECK(names_of(l_environment, l_environment.all_agents()) ==
			  std::vector<std::string>{"planet", "explorer1", "explorer2", "explorer3", "explorer5"});
		l_environment.add<Named>("explorer4");
		CHECK(names_of(l_environment, l_environment.all_agents()) ==
			  std::vector<std::string>{"planet", "explorer1", "explorer2", "explorer3", "explorer5", "explorer4"});
	}

	TEST_CASE("random_agent draws an index in the order of the agents, with the generator of .NET") {
		cam::EnvironmentConfig l_config;
		l_config.m_mode = Mode::Parallel;
		l_config.m_seed = 42;
		l_config.m_random = cam::RandomEngine::DotNet;
		cam::Environment l_environment(l_config);
		add_all<Named>(l_environment);
		cam::DotnetRandom l_random(42);
		for (int i = 0; i < 12; i++) {
			const auto l_index = static_cast<std::size_t>(l_random.next(6));
			CHECK(l_environment.get_agent_name(l_environment.random_agent().value()) == s_added[l_index]);
		}
	}

	TEST_CASE("the perception lists the observed agents in their order") {
		g_recorder.clear();
		cam::Environment l_environment(2, Mode::Parallel);
		add_all<Named>(l_environment);
		l_environment.start();
		CHECK(g_recorder.count_of("saw:explorer1 explorer2 explorer3 explorer4 explorer5") == 1);
	}

	TEST_CASE("the exceptions of a turn keep the order of the agents") {
		cam::Environment l_environment(2, Mode::Parallel);
		add_all<Thrower>(l_environment);
		std::vector<std::string> l_messages;
		try {
			l_environment.start();
		} catch (const cam::AggregateException& p_aggregate) {
			for (const auto& l_exception: p_aggregate.exceptions()) {
				try {
					std::rethrow_exception(l_exception);
				} catch (const std::exception& p_exception) { l_messages.emplace_back(p_exception.what()); }
			}
		}
		CHECK(l_messages == s_added);
	}

	TEST_CASE(
		"agents added by the threads of a turn and stopped by others leave exactly the living ones in the order") {
		cam::Environment l_environment(30, Mode::Parallel);
		for (int i = 0; i < 16; i++) {
			l_environment.add<Spawner>("spawner" + std::to_string(i));
		}
		l_environment.start();
		std::vector<std::string> l_order = names_of(l_environment, l_environment.all_agents());
		CHECK(l_order.size() == l_environment.agents_count());
		std::vector<std::string> l_expected;
		for (int i = 0; i < 16; i++) {
			l_expected.push_back("spawner" + std::to_string(i));
			for (int l_child = 0; l_child < 29; l_child++) {
				// The odd children stopped at their first action, the turn after their setup: the last two have not acted
				if (l_child % 2 == 0 || l_child >= 27) {
					l_expected.push_back("spawner" + std::to_string(i) + "-" + std::to_string(l_child));
				}
			}
		}
		std::sort(l_order.begin(), l_order.end());
		std::sort(l_expected.begin(), l_expected.end());
		CHECK(l_order == l_expected);
	}

	TEST_CASE("the Sequential modes keep the order of addition") {
		for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom}) {
			cam::Environment l_environment(1, l_mode);
			add_all<Named>(l_environment);
			l_environment.start();
			CHECK(names_of(l_environment, l_environment.all_agents()) == s_added);
		}
	}
}
