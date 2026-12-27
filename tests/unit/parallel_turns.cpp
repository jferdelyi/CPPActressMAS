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

// The turns of a Parallel environment, whose agents are shared between the threads: few or many, every living agent
// runs once in each turn, whatever the others do, and a slow one holds back no other. Agents record into themselves,
// read after the run.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/AggregateException.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/detail/TurnPool.h>

namespace {

	using cam::Mode;

	constexpr int TURNS = 10;
	constexpr int BIRTH_TURN = 2;
	constexpr int DEATH_TURN = 4;

	// The turn being run, written between two turns
	std::atomic<int> g_turn{0};

	struct TurnEnvironment final : cam::Environment {
		using cam::Environment::Environment;
		void turn_finished(const int p_turn) override { g_turn = p_turn + 1; }
	};

	struct Runner;

	// The agents born during the run
	std::mutex g_children_mutex;
	std::vector<std::shared_ptr<Runner>> g_children;

	// Keeps the turns of its actions; may add a child in one turn, or stop in another.
	struct Runner final : cam::Agent {
		Runner(const std::string& p_name, const bool p_is_parent, const bool p_is_mortal) :
				Agent(p_name),
				m_is_parent(p_is_parent),
				m_is_mortal(p_is_mortal) {}
		void default_action() override {
			m_turns.push_back(g_turn);
			if (m_is_parent && g_turn == BIRTH_TURN) {
				const auto l_child = std::make_shared<Runner>(name() + "-child", false, false);
				environment()->add(l_child);
				const std::lock_guard<std::mutex> l_lock(g_children_mutex);
				g_children.push_back(l_child);
			}
			if (m_is_mortal && g_turn == DEATH_TURN) {
				stop();
			}
		}
		std::vector<int> m_turns;

	private:
		bool m_is_parent;
		bool m_is_mortal;
	};

	// Counts its actions, and throws its name if asked.
	struct Thrower final : cam::Agent {
		Thrower(const std::string& p_name, const bool p_throws) : Agent(p_name), m_throws(p_throws) {}
		void default_action() override {
			m_actions++;
			if (m_throws) {
				throw std::runtime_error(name());
			}
		}
		int m_actions = 0;

	private:
		bool m_throws;
	};

	// Keeps the thread of its last action, which may last.
	struct Sleeper final : cam::Agent {
		using Agent::Agent;
		void default_action() override {
			m_actions++;
			m_thread = std::this_thread::get_id();
			if (m_is_slow) {
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
		}
		int m_actions = 0;
		bool m_is_slow = false;
		std::thread::id m_thread;
	};

	// Agents of the turn that have acted
	std::atomic<int> g_acted{0};

	// The first one waits, ten seconds at most, until every other agent has acted in the same turn.
	struct Waiter final : cam::Agent {
		Waiter(const std::string& p_name, const int p_awaited) : Agent(p_name), m_awaited(p_awaited) {}
		void default_action() override {
			const auto l_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (g_acted < m_awaited && std::chrono::steady_clock::now() < l_deadline) {
				std::this_thread::yield();
			}
			m_is_served = g_acted >= m_awaited;
			g_acted++;
		}
		bool m_is_served = false;

	private:
		int m_awaited;
	};

	// Counts its actions.
	struct Counter final : cam::Agent {
		using cam::Agent::Agent;
		void default_action() override { m_actions++; }
		int m_actions = 0;
	};

	// Between two turns, adds an agent, stops one, then removes one.
	struct ChangingEnvironment final : cam::Environment {
		using cam::Environment::Environment;
		void turn_finished(const int p_turn) override {
			if (p_turn == BIRTH_TURN) {
				add(m_newcomer);
			} else if (p_turn == DEATH_TURN) {
				m_stopped->stop();
			} else if (p_turn == DEATH_TURN + 1) {
				remove(m_removed);
			}
		}
		std::shared_ptr<Counter> m_newcomer = std::make_shared<Counter>("newcomer");
		std::shared_ptr<Counter> m_stopped = std::make_shared<Counter>("stopped");
		std::shared_ptr<Counter> m_removed = std::make_shared<Counter>("removed");
	};

	// The turns from p_first to p_last
	std::vector<int> turns_between(const int p_first, const int p_last) {
		std::vector<int> l_turns(static_cast<std::size_t>(p_last - p_first + 1));
		std::iota(l_turns.begin(), l_turns.end(), p_first);
		return l_turns;
	}

}  // namespace

TEST_SUITE("parallel_turns") {

	TEST_CASE("every living agent runs once in each turn, while others are born and stop") {
		for (const int l_count: {1, 40, 5000}) {
			CAPTURE(l_count);
			g_turn = 0;
			g_children.clear();
			TurnEnvironment l_env({.m_turns = TURNS, .m_mode = Mode::Parallel});
			std::vector<std::shared_ptr<Runner>> l_agents;
			for (int i = 0; i < l_count; i++) {
				l_agents.push_back(std::make_shared<Runner>("agent" + std::to_string(i), i % 3 == 1, i % 5 == 2));
				l_env.add(l_agents.back());
			}
			l_env.start();
			std::size_t l_wrong = 0;
			for (int i = 0; i < l_count; i++) {
				// Turn 0 is the one of the setups
				const auto l_expected = turns_between(1, i % 5 == 2 ? DEATH_TURN : TURNS - 1);
				l_wrong += l_agents[static_cast<std::size_t>(i)]->m_turns == l_expected ? 0 : 1;
			}
			CHECK(l_wrong == 0);
			CHECK(g_children.size() == static_cast<std::size_t>((l_count + 1) / 3));
			for (const auto& l_child: g_children) {
				// Inserted and set up in the turn after its birth, it acts from the next one
				l_wrong += l_child->m_turns == turns_between(BIRTH_TURN + 2, TURNS - 1) ? 0 : 1;
			}
			CHECK(l_wrong == 0);
		}
	}

	TEST_CASE("every agent runs once in each of many short turns, whether the threads answer in time or not") {
		constexpr int SHORT_TURNS = 5000;
		for (const int l_count: {1, 2, 3, 20}) {
			CAPTURE(l_count);
			cam::Environment l_env({.m_turns = SHORT_TURNS, .m_mode = Mode::Parallel});
			std::vector<std::shared_ptr<Counter>> l_agents;
			for (int i = 0; i < l_count; i++) {
				l_agents.push_back(std::make_shared<Counter>("agent" + std::to_string(i)));
				l_env.add(l_agents.back());
			}
			l_env.start();
			for (const auto& l_agent: l_agents) {
				CHECK(l_agent->m_actions == SHORT_TURNS - 1);  // the first turn is the one of the setups
			}
		}
	}

	TEST_CASE("an agent added, stopped or removed between two turns changes the next one") {
		ChangingEnvironment l_env({.m_turns = TURNS, .m_mode = Mode::Parallel});
		const auto l_resident = std::make_shared<Counter>("resident");
		l_env.add(l_resident);
		l_env.add(l_env.m_stopped);
		l_env.add(l_env.m_removed);
		l_env.start();
		CHECK(l_resident->m_actions == TURNS - 1);
		CHECK(l_env.m_newcomer->m_actions == TURNS - BIRTH_TURN - 2);  // its setup, then its actions
		CHECK(l_env.m_stopped->m_actions == DEATH_TURN);
		CHECK(l_env.m_removed->m_actions == DEATH_TURN + 1);
	}

	TEST_CASE("an agent added or removed between two simulations changes the next one") {
		cam::Environment l_env({.m_turns = 2, .m_mode = Mode::Parallel});
		const auto l_resident = std::make_shared<Counter>("resident");
		const auto l_removed = std::make_shared<Counter>("removed");
		const auto l_newcomer = std::make_shared<Counter>("newcomer");
		l_env.add(l_resident);
		l_env.add(l_removed);
		l_env.start();
		l_env.remove(l_removed->id());
		l_env.add(l_newcomer);
		l_env.continue_simulation(3);
		CHECK(l_resident->m_actions == 4);
		CHECK(l_removed->m_actions == 1);
		CHECK(l_newcomer->m_actions == 2);
	}

	TEST_CASE("a slow agent holds back no other: the threads that have finished take what is left beside it") {
		if (std::thread::hardware_concurrency() < 2) {
			return;  // one thread runs every agent
		}
		for (const int l_count: {2, 1000}) {
			CAPTURE(l_count);
			g_acted = 0;
			cam::Environment l_env({.m_turns = 2, .m_mode = Mode::Parallel});
			const auto l_slow = std::make_shared<Waiter>("slow", l_count - 1);
			l_env.add(l_slow);
			for (int i = 1; i < l_count; i++) {
				l_env.add<Waiter>("agent" + std::to_string(i), 0);
			}
			l_env.start();
			CHECK(l_slow->m_is_served);
		}
	}

	TEST_CASE("a long turn after short ones is shared between all the threads, not between the few of a short turn") {
		constexpr int l_count = 60;
		// The threads of the pool, whatever the machine: they sleep, and need no core of their own
		cam::TurnPool l_pool(8);
		std::vector<std::shared_ptr<Sleeper>> l_agents;
		std::vector<cam::Agent*> l_turn;
		cam::Environment l_env({.m_turns = 1, .m_mode = Mode::Sequential});
		for (int i = 0; i < l_count; i++) {
			l_agents.push_back(std::make_shared<Sleeper>("agent" + std::to_string(i)));
			l_env.add(l_agents.back());
			l_turn.push_back(l_agents.back().get());
		}
		for (int i = 0; i < 100; i++) {
			l_pool.run(l_turn, false);
		}
		for (const auto& l_agent: l_agents) {
			l_agent->m_is_slow = true;
		}
		l_pool.run(l_turn, false);
		std::set<std::thread::id> l_threads;
		std::size_t l_wrong = 0;
		for (const auto& l_agent: l_agents) {
			l_threads.insert(l_agent->m_thread);
			l_wrong += l_agent->m_actions == 101 ? 0 : 1;
		}
		CHECK(l_wrong == 0);
		CHECK(l_threads.size() > 4);
	}

	TEST_CASE("the threads of a pool that ends right after a turn end too, called in vain or not") {
		// A thread may wake up for a call taken back, and find the one of the end: it must not take it for a turn. More
		// threads than the processor has cores: some are often interrupted on the way
		Thrower l_first("first", false);
		Thrower l_second("second", false);
		const std::vector<cam::Agent*> l_agents{&l_first, &l_second};
		constexpr int c_pools = 8000;
		for (int i = 0; i < c_pools; i++) {
			cam::TurnPool l_pool(16);
			for (int j = 0; j < i % 4 + 1; j++) {
				l_pool.run(l_agents, true);
			}
		}
		CHECK(l_first.m_actions + l_second.m_actions > c_pools);
	}

	TEST_CASE("the exceptions of a turn leave together, in the order of addition, once every agent has run") {
		for (const int l_count: {5, 5000}) {
			CAPTURE(l_count);
			cam::Environment l_env({.m_turns = 2, .m_mode = Mode::Parallel});
			std::vector<std::shared_ptr<Thrower>> l_agents;
			std::vector<std::string> l_expected;
			for (int i = 0; i < l_count; i++) {
				l_agents.push_back(std::make_shared<Thrower>("agent" + std::to_string(i), i % 3 == 0));
				l_env.add(l_agents.back());
				if (i % 3 == 0) {
					l_expected.push_back("agent" + std::to_string(i));
				}
			}
			std::vector<std::string> l_messages;
			try {
				l_env.start();
			} catch (const cam::AggregateException& p_aggregate) {
				for (const auto& l_exception: p_aggregate.exceptions()) {
					try {
						std::rethrow_exception(l_exception);
					} catch (const std::exception& p_exception) { l_messages.emplace_back(p_exception.what()); }
				}
			}
			CHECK(l_messages == l_expected);
			std::size_t l_wrong = 0;
			for (const auto& l_agent: l_agents) {
				l_wrong += l_agent->m_actions == 1 ? 0 : 1;
			}
			CHECK(l_wrong == 0);
		}
	}
}
