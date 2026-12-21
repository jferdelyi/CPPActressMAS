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

// Order of the agents of a Parallel environment, as the C#: its agents live in a ConcurrentDictionary<string, Agent>
// whose order (tests/unit/dotnet_concurrent_order.cpp) is followed by all_agents (AllAgents), get_filtered_agents
// (FilteredAgents), random_agent (RandomAgent, ElementAt), the perception (GetListOfObservableAgents) and the start of the
// agents of a turn (Parallel.Invoke on Values, whose exceptions keep that order). The agents of the example E01 give
// explorer5 explorer4 planet explorer3 explorer2 explorer1 in the C# (OrderVectors), at any processor count. The
// Sequential modes keep the order of addition (Dictionary). Agents record into a Recorder and never assert.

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
	const std::vector<std::string> s_csharp_order{"explorer5", "explorer4", "planet",
												  "explorer3", "explorer2", "explorer1"};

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

	TEST_CASE("all_agents and get_filtered_agents follow the dictionary of the C#, before and after the first turn") {
		cam::Environment l_environment(1, Mode::Parallel);
		add_all<Named>(l_environment);
		CHECK(names_of(l_environment, l_environment.all_agents()) == s_csharp_order);  // added, not inserted yet
		l_environment.start();
		CHECK(names_of(l_environment, l_environment.all_agents()) == s_csharp_order);
		CHECK(names_of(l_environment, l_environment.get_filtered_agents("explorer")) ==
			  std::vector<std::string>{"explorer5", "explorer4", "explorer3", "explorer2", "explorer1"});
		CHECK(names_of(l_environment, l_environment.get_filtered_agents("explorer", true)) ==
			  std::vector<std::string>{"explorer5"});
	}

	TEST_CASE("a removed agent leaves the order and an agent added again takes the place the C# gives it") {
		cam::Environment l_environment(0, Mode::Parallel);
		add_all<Named>(l_environment);
		l_environment.remove(l_environment.get_first_agent_by_name("explorer4").value());
		CHECK(names_of(l_environment, l_environment.all_agents()) ==
			  std::vector<std::string>{"explorer5", "planet", "explorer3", "explorer2", "explorer1"});
		l_environment.add<Named>("explorer4");  // same bucket as explorer5 (C#: 1), and now its head
		CHECK(names_of(l_environment, l_environment.all_agents()) ==
			  std::vector<std::string>{"explorer4", "explorer5", "planet", "explorer3", "explorer2", "explorer1"});
	}

	TEST_CASE("random_agent draws an index in the order of the C#") {
		cam::EnvironmentConfig l_config;
		l_config.m_mode = Mode::Parallel;
		l_config.m_seed = 42;
		l_config.m_random = cam::RandomEngine::DotNet;
		cam::Environment l_environment(l_config);
		add_all<Named>(l_environment);
		cam::DotnetRandom l_random(42);
		for (int i = 0; i < 12; i++) {
			const auto l_index = static_cast<std::size_t>(l_random.next(6));
			CHECK(l_environment.get_agent_name(l_environment.random_agent().value()) == s_csharp_order[l_index]);
		}
	}

	TEST_CASE("the perception lists the observed agents in the order of the C#") {
		g_recorder.clear();
		cam::Environment l_environment(2, Mode::Parallel);
		add_all<Named>(l_environment);
		l_environment.start();
		CHECK(g_recorder.count_of("saw:explorer5 explorer4 explorer3 explorer2 explorer1") == 1);
	}

	TEST_CASE("the agents of a turn start in the order of the C#, which their exceptions keep") {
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
		CHECK(l_messages == s_csharp_order);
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
