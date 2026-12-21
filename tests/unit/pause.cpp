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

// A pause (Environment::pause, resume, step): asked from any thread, it holds the simulation at its next turn boundary,
// where the environment runs no turn and sleeps until resumed, asked for turns or stopped; step(n) runs n turns, then
// holds again. Not in the C#: without a pause, nothing changes.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

#include <CPPActressMAS/Environment.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	// Counts its turns and its ends.
	struct CountingEnvironment final : cam::Environment {
		explicit CountingEnvironment(const bool p_stop_if_empty = true) :
				Environment(cam::EnvironmentConfig{
					.m_turns = 0, .m_mode = Mode::Parallel, .m_stop_if_empty = p_stop_if_empty}) {}
		void turn_finished(const int) override { m_turns.fetch_add(1); }
		void simulation_finished() override { m_finished.fetch_add(1); }
		std::atomic<int> m_turns{0};
		std::atomic<int> m_finished{0};
	};

	// Stays and counts its actions.
	struct Ticker final : cam::Agent {
		Ticker(const std::string& p_name, std::atomic<int>& p_actions) : Agent(p_name), m_actions(p_actions) {}
		void default_action() override { m_actions.fetch_add(1); }
		std::atomic<int>& m_actions;
	};

	// Runs an environment in a thread; stops it and waits for its end when the test case ends, passed or failed.
	struct Started {
		explicit Started(cam::Environment& p_environment) :
				m_environment(p_environment),
				m_thread(&cam::Environment::start, &p_environment) {}
		Started(const Started&) = delete;
		Started& operator=(const Started&) = delete;
		~Started() {
			m_environment.stop();
			m_thread.join();
		}
		cam::Environment& m_environment;
		std::thread m_thread;
	};

	// The number of turns once it no longer changes for a while: the pause has been reached; -1 if it never stops
	int held_turns(const CountingEnvironment& p_environment) {
		const auto l_deadline = std::chrono::steady_clock::now() + 10s;
		int l_turns = p_environment.m_turns.load();
		for (int l_quiet = 0; l_quiet < 3;) {
			if (std::chrono::steady_clock::now() > l_deadline) {
				return -1;
			}
			std::this_thread::sleep_for(100ms);
			const int l_now = p_environment.m_turns.load();
			l_quiet = l_now == l_turns ? l_quiet + 1 : 0;
			l_turns = l_now;
		}
		return l_turns;
	}

}  // namespace

TEST_CASE("a pause asked from another thread holds the turns at the next boundary, and resume() runs them again") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment;
	l_environment.add<Ticker>("ticker", l_actions);
	{
		const Started l_started(l_environment);
		REQUIRE(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() > 10; }, 5s));
		CHECK_FALSE(l_environment.is_paused());
		l_environment.pause();
		CHECK(l_environment.is_paused());
		const int l_held = held_turns(l_environment);
		const int l_held_actions = l_actions.load();
		std::this_thread::sleep_for(300ms);
		CHECK(l_environment.m_turns.load() == l_held);
		CHECK(l_actions.load() == l_held_actions);
		CHECK(l_environment.m_finished.load() == 0);  // held, not ended
		l_environment.resume();
		CHECK_FALSE(l_environment.is_paused());
		CHECK(
			cam::test::wait_until([&l_environment, l_held] { return l_environment.m_turns.load() > l_held + 10; }, 5s));
	}
	CHECK(l_environment.m_finished.load() == 1);
}

TEST_CASE("a pause asked before start() holds the first boundary, and stop() ends the paused simulation") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment;
	l_environment.add<Ticker>("ticker", l_actions);
	l_environment.pause();
	{
		const Started l_started(l_environment);
		std::this_thread::sleep_for(300ms);
		CHECK(l_environment.m_turns.load() == 0);
		CHECK(l_actions.load() == 0);
	}  // stop() here
	CHECK(l_environment.m_turns.load() == 0);
	CHECK(l_environment.m_finished.load() == 1);
	CHECK(l_environment.is_paused());  // the pause stays until resume()
}

TEST_CASE("step(n) runs n turns of a paused simulation, then holds again") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment;
	l_environment.add<Ticker>("ticker", l_actions);
	l_environment.pause();
	{
		const Started l_started(l_environment);
		std::this_thread::sleep_for(200ms);
		REQUIRE(l_environment.m_turns.load() == 0);
		l_environment.step(3);
		CHECK(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() == 3; }, 5s));
		CHECK(held_turns(l_environment) == 3);
		CHECK(l_environment.is_paused());
		// The first turn of an agent runs its setup alone, as the C#: no action is counted then
		const int l_held_actions = l_actions.load();
		CHECK(l_held_actions == 2);
		l_environment.step();
		CHECK(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() == 4; }, 5s));
		CHECK(held_turns(l_environment) == 4);
		CHECK(l_actions.load() == l_held_actions + 1);
	}
	CHECK(l_environment.m_finished.load() == 1);
}

TEST_CASE("step(n) on a running simulation holds it after n more turns") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment;
	l_environment.add<Ticker>("ticker", l_actions);
	{
		const Started l_started(l_environment);
		REQUIRE(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() > 10; }, 5s));
		const int l_before = l_environment.m_turns.load();
		l_environment.step(2);
		// Read after step(): the turns that end between the first reading and step() are not counted against it
		const int l_after = l_environment.m_turns.load();
		CHECK(l_environment.is_paused());
		const int l_held = held_turns(l_environment);
		// The turn under way when step() was asked may finish too
		CHECK(l_held - l_before >= 2);
		CHECK(l_held - l_after <= 3);
	}
}

TEST_CASE("resume() drops the turns still asked by step(), so a new pause holds at once") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment;
	l_environment.add<Ticker>("ticker", l_actions);
	l_environment.pause();
	{
		const Started l_started(l_environment);
		l_environment.step(1000000);
		REQUIRE(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() > 10; }, 5s));
		l_environment.resume();
		l_environment.pause();
		const int l_held = held_turns(l_environment);
		std::this_thread::sleep_for(300ms);
		CHECK(l_environment.m_turns.load() == l_held);
		CHECK(l_held < 1000000);
	}
}

TEST_CASE("a paused simulation that ends when empty ends once its last agent is removed from another thread") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment(true);
	const cam::AgentId l_ticker = l_environment.add<Ticker>("ticker", l_actions);
	l_environment.pause();
	std::thread l_thread(&cam::Environment::start, &l_environment);
	std::this_thread::sleep_for(200ms);
	l_environment.remove(l_ticker);
	const bool l_ended = cam::test::wait_until([&l_environment] { return l_environment.m_finished.load() == 1; }, 5s);
	if (!l_ended) {
		l_environment.stop();  // the thread is joined whatever happened
	}
	l_thread.join();
	CHECK(l_ended);
	CHECK(l_environment.m_turns.load() == 0);
	CHECK(l_actions.load() == 0);
}

TEST_CASE(
	"a paused simulation that waits for agents still holds once its last agent is removed, and runs a new one only when resumed") {
	std::atomic<int> l_actions{0};
	CountingEnvironment l_environment(false);
	const cam::AgentId l_ticker = l_environment.add<Ticker>("ticker", l_actions);
	l_environment.pause();
	{
		const Started l_started(l_environment);
		std::this_thread::sleep_for(200ms);
		l_environment.remove(l_ticker);
		CHECK(cam::test::wait_until([&l_environment] { return l_environment.agents_count() == 0; }, 5s));
		l_environment.add<Ticker>("newcomer", l_actions);
		std::this_thread::sleep_for(300ms);
		CHECK(l_environment.m_finished.load() == 0);
		CHECK(l_actions.load() == 0);
		l_environment.resume();
		CHECK(cam::test::wait_until([&l_actions] { return l_actions.load() > 3; }, 5s));
	}
	CHECK(l_environment.m_finished.load() == 1);
}

TEST_CASE("step() asks for one turn at least") {
	CountingEnvironment l_environment;
	CHECK_THROWS_AS(l_environment.step(0), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.step(-2), std::invalid_argument);
	CHECK_FALSE(l_environment.is_paused());
}
