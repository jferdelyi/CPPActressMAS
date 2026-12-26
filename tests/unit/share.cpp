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

// A value that the agents of an environment share (Environment::share, Agent::shared, Agent::change). Parallel: every
// agent of a turn reads the value of its beginning, and the changes add up in the next one. Sequential: a change is
// read at once. From outside: at once while nothing runs and in turn_finished(), at the next turn otherwise.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	constexpr Mode s_modes[] = {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel};

	struct Sum {
		long m_value = 0;
	};

	// Adds one at each turn, and keeps what it read before
	struct Adder final : cam::Agent {
		explicit Adder(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			m_read.push_back(shared<Sum>().m_value);
			m_written.push_back(change<Sum>([](Sum& p_sum) { return ++p_sum.m_value; }));
			m_read_after.push_back(shared<Sum>().m_value);
		}
		long read_now() const { return shared<Sum>().m_value; }
		std::vector<long> m_read;
		std::vector<long> m_written;
		std::vector<long> m_read_after;
	};

	struct Thrower final : cam::Agent {
		explicit Thrower(const std::string& p_name) : Agent(p_name) {}
		void setup() override {
			change<Sum>([](Sum& p_sum) { p_sum.m_value = 5; });
			throw std::runtime_error("enough");
		}
	};

	// Calls a function after each turn
	struct Hooked final : cam::Environment {
		using Environment::Environment;
		void turn_finished(const int p_turn) override {
			if (m_hook) {
				m_hook(p_turn);
			}
		}
		std::function<void(int)> m_hook;
	};

	cam::EnvironmentConfig turns(const int p_turns, const Mode p_mode) {
		return {.m_turns = p_turns, .m_mode = p_mode, .m_run_setup_separately = false};
	}

} // namespace

TEST_CASE("in a Parallel turn every agent reads the value of its beginning, and no change is lost") {
	Hooked l_environment(turns(20, Mode::Parallel));
	l_environment.share(Sum{});
	std::vector<std::shared_ptr<Adder>> l_agents;
	for (int i = 0; i < 500; i++) {
		l_agents.push_back(std::make_shared<Adder>("a"));
		l_environment.add(l_agents.back());
	}
	std::vector<long> l_after;
	l_environment.m_hook = [&](int) { l_after.push_back(l_environment.shared<Sum>().m_value); };
	l_environment.start();
	CHECK(l_environment.shared<Sum>().m_value == 500 * 20);
	CHECK(l_after.front() == 500);
	CHECK(l_after.back() == 500 * 20);
	int l_wrong = 0;
	std::vector<long> l_written;
	for (const auto& l_agent: l_agents) {
		for (std::size_t i = 0; i < 20; i++) {
			l_wrong += l_agent->m_read[i] == 500 * static_cast<long>(i) ? 0 : 1;
			l_wrong += l_agent->m_read_after[i] == l_agent->m_read[i] ? 0 : 1;
			l_written.push_back(l_agent->m_written[i]);
		}
	}
	CHECK(l_wrong == 0);
	// What change() returns is the value of the next turn as it adds up: each of them once
	std::sort(l_written.begin(), l_written.end());
	for (std::size_t i = 0; i < l_written.size(); i++) {
		REQUIRE(l_written[i] == static_cast<long>(i) + 1);
	}
}

TEST_CASE("in the Sequential modes a change is read at once") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom}) {
		cam::Environment l_environment(turns(3, l_mode));
		l_environment.share(Sum{});
		const auto l_first = std::make_shared<Adder>("a");
		const auto l_second = std::make_shared<Adder>("b");
		l_environment.add(l_first);
		l_environment.add(l_second);
		l_environment.start();
		CHECK(l_first->m_read_after == l_first->m_written);
		CHECK(l_second->m_read_after == l_second->m_written);
		CHECK(l_environment.shared<Sum>().m_value == 6);
		if (l_mode == Mode::Sequential) {
			CHECK(l_first->m_read == std::vector<long>{0, 2, 4});
			CHECK(l_second->m_read == std::vector<long>{1, 3, 5});
		}
	}
}

TEST_CASE("turn_finished() changes it at once, another thread at the next turn") {
	for (const Mode l_mode: s_modes) {
		Hooked l_environment(turns(4, l_mode));
		l_environment.share(Sum{});
		const auto l_agent = std::make_shared<Adder>("a");
		l_environment.add(l_agent);
		l_environment.m_hook = [&](const int p_turn) {
			if (p_turn == 0) {
				l_environment.change<Sum>([](Sum& p_sum) { p_sum.m_value = 100; });
				CHECK(l_environment.shared<Sum>().m_value == 100);
			} else if (p_turn == 1) {
				std::thread([&] { l_environment.change<Sum>([](Sum& p_sum) { p_sum.m_value = 200; }); }).join();
				CHECK(l_environment.shared<Sum>().m_value == 101);
			}
		};
		l_environment.start();
		CHECK(l_agent->m_read == std::vector<long>{0, 100, 200, 201});
	}
}

TEST_CASE("changed from other threads during the simulation: none lost, whenever it ends") {
	for (const Mode l_mode: s_modes) {
		for (int l_round = 0; l_round < 10; l_round++) {
			cam::Environment l_environment({.m_mode = l_mode, .m_stop_if_empty = false});
			l_environment.share(Sum{});
			l_environment.add<Adder>("a");
			l_environment.share(std::string("untouched"));
			std::vector<std::thread> l_threads;
			std::atomic<long> l_asked{0};
			{
				const cam::Run l_run = l_environment.start_in_background();
				for (int i = 0; i < 4; i++) {
					l_threads.emplace_back([&] {
						for (int j = 0; j < 500; j++) {
							l_environment.change<Sum>([](Sum& p_sum) { p_sum.m_value += 1000000; });
							l_asked++;
							(void) l_environment.shared<Sum>();
						}
					});
				}
				CHECK(cam::test::wait_until([&] { return l_asked.load() > 700; }, 10s, 0ms));
			}  // stopped in the middle of the changes
			for (auto& l_thread: l_threads) {
				l_thread.join();
			}
			REQUIRE(l_environment.shared<Sum>().m_value / 1000000 == 2000);
			REQUIRE(l_environment.shared<std::string>() == "untouched");
		}
	}
}

TEST_CASE("an exception ends the turn, and the value stays usable") {
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(3, l_mode));
		l_environment.share(Sum{});
		l_environment.add<Thrower>("t");
		if (l_mode == Mode::Parallel) {
			CHECK_THROWS_AS(l_environment.start(), cam::AggregateException);
		} else {
			CHECK_THROWS_AS(l_environment.start(), std::runtime_error);
		}
		CHECK(l_environment.shared<Sum>().m_value == 5);
		l_environment.change<Sum>([](Sum& p_sum) { p_sum.m_value++; });
		CHECK(l_environment.shared<Sum>().m_value == 6);
	}
}

TEST_CASE("what is not there is said") {
	const Adder l_early("early");
	CHECK_THROWS_WITH_AS((void) l_early.read_now(), "the agent early is in no environment yet: do this from setup() on",
						 std::logic_error);
	cam::Environment l_environment(turns(1, Mode::Sequential));
	const auto l_agent = std::make_shared<Adder>("a");
	l_environment.add(l_agent);
	CHECK_THROWS_WITH_AS((void) l_agent->read_now(), "nothing of this type is shared in this environment",
						 std::logic_error);
	CHECK_THROWS_AS(l_environment.change<Sum>([](Sum&) {}), std::logic_error);
}
