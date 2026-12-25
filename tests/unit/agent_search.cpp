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

// The searches that keep an index or skip a copy: the agents added in the turn (scanned when they are few, indexed when
// they are many), the index of the names (made by the first search by name), and random_agent (drawn in place while no
// agent is stopped). Each gives what a plain scan gives. Agents record into a Recorder and never assert.

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/util/DotnetRandom.h>

#include "Recorder.hpp"

namespace {

	using Mode = cam::EnvironmentMasMode;

	cam::test::Recorder g_recorder;

	// Records every text it receives.
	struct Child final : cam::Agent {
		explicit Child(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(get_name() + ":" + p_message->as_text());
		}
	};

	// At its first action, adds children, writes to each, removes one in three, adds as many again, then writes to all.
	struct Founder final : cam::Agent {
		Founder(const std::string& p_name, const int p_children) : Agent(p_name), m_children(p_children) {}
		void default_action() override {
			if (!m_ids.empty()) {
				return;
			}
			add_children("first");
			send_all("one");
			for (std::size_t i = 0; i < m_ids.size(); i += 3) {
				get_environment()->remove(m_ids[i]);
				g_recorder.record(get_environment()->get_agent_name(m_ids[i]) ? "still there" : "gone");
			}
			add_children("second");
			send_all("two");
		}

	private:
		void add_children(const std::string& p_prefix) {
			for (int i = 0; i < m_children; i++) {
				m_ids.push_back(get_environment()->add<Child>(p_prefix + std::to_string(i)));
			}
		}
		void send_all(const std::string& p_text) const {
			for (const auto& l_id: m_ids) {
				send(l_id, p_text);
			}
		}
		int m_children;
		std::vector<cam::AgentId> m_ids;
	};

	// Looks for the next agent of the ring by its name, at each action.
	struct Seeker final : cam::Agent {
		Seeker(const std::string& p_name, std::string p_wanted) : Agent(p_name), m_wanted(std::move(p_wanted)) {}
		void default_action() override {
			g_recorder.record(get_environment()->get_agents_by_name(m_wanted).size() == 1 ? "found" : "not found");
			send_by_name(m_wanted, "hello");
		}
		void action(const cam::MessagePointer&) override { g_recorder.record("hello"); }

	private:
		std::string m_wanted;
	};

	// Stops at its first action.
	struct Quitter final : cam::Agent {
		explicit Quitter(const std::string& p_name) : Agent(p_name) {}
		void default_action() override { stop(); }
	};

}  // namespace

TEST_SUITE("agent_search") {

	TEST_CASE("the agents added in a turn are found and removed one by one, few or many") {
		for (const auto l_mode: {Mode::Sequential, Mode::Parallel}) {
			for (const int l_children: {9, 300}) {
				CAPTURE(l_children);
				g_recorder.clear();
				cam::Environment l_env({.m_turns = 4, .m_mode = l_mode});
				l_env.add<Founder>("founder", l_children);
				l_env.start();
				const auto l_removed = static_cast<std::size_t>(l_children / 3);
				CHECK(g_recorder.count_of("gone") == l_removed);
				CHECK_FALSE(g_recorder.contains("still there"));
				CHECK(l_env.agents_count() == 1 + 2 * static_cast<std::size_t>(l_children) - l_removed);
				std::size_t l_wrong = 0;
				for (int i = 0; i < l_children; i++) {
					const std::string l_first = "first" + std::to_string(i);
					const std::size_t l_kept = i % 3 == 0 ? 0 : 1;
					l_wrong += g_recorder.count_of(l_first + ":one") == l_kept ? 0 : 1;
					l_wrong += g_recorder.count_of(l_first + ":two") == l_kept ? 0 : 1;
					l_wrong += g_recorder.count_of("second" + std::to_string(i) + ":two") == 1 ? 0 : 1;
				}
				CHECK(l_wrong == 0);
			}
		}
	}

	TEST_CASE("the first search by name may come from every agent of a Parallel turn at once") {
		constexpr int SEEKERS = 200;
		g_recorder.clear();
		cam::Environment l_env({.m_turns = 2, .m_mode = Mode::Parallel});
		for (int i = 0; i < SEEKERS; i++) {
			l_env.add<Seeker>("seeker" + std::to_string(i), "seeker" + std::to_string((i + 1) % SEEKERS));
		}
		l_env.start();
		CHECK(g_recorder.count_of("found") > 0);
		CHECK_FALSE(g_recorder.contains("not found"));
	}

	TEST_CASE(
		"the names stay right after the first search: agents added, removed, and added again under the same name") {
		cam::Environment l_env({.m_turns = 1, .m_mode = Mode::Sequential});
		const cam::AgentId l_before = l_env.add<Child>("before");
		l_env.start();
		CHECK(l_env.get_first_agent_by_name("before") == l_before);
		const cam::AgentId l_after = l_env.add<Child>("after");
		l_env.remove(l_before);
		l_env.continue_simulation(1);
		CHECK_FALSE(l_env.get_first_agent_by_name("before").has_value());
		CHECK(l_env.get_first_agent_by_name("after") == l_after);
		const cam::AgentId l_again = l_env.add<Child>("before");
		l_env.continue_simulation(1);
		CHECK(l_env.get_first_agent_by_name("before") == l_again);
	}

	TEST_CASE("random_agent draws over the living agents alone while a stopped one waits for the boundary") {
		cam::Environment l_env(
			{.m_turns = 2, .m_mode = Mode::Sequential, .m_seed = 5, .m_random = cam::RandomEngine::DotNet});
		std::vector<cam::AgentId> l_ids;
		l_ids.push_back(l_env.add<Child>("A"));
		l_env.add<Quitter>("gone");
		for (const char* l_name: {"B", "C", "D"}) {
			l_ids.push_back(l_env.add<Child>(l_name));
		}
		l_env.start();  // stopped in the last turn: still in the collection
		cam::DotnetRandom l_witness(5);
		for (int i = 0; i < 20; i++) {
			CHECK(l_env.random_agent() == l_ids[static_cast<std::size_t>(l_witness.next(4))]);
		}
	}
}
