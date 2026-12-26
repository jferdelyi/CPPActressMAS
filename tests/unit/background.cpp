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

// A simulation in the background (Environment::start_in_background, Run): stopped and awaited when it goes away,
// awaited without a stop by wait(), which gives the exception that ended it; what was asked to follow runs once; the
// next simulation is not ended by the stop of the last one. And print(), whose lines stay whole.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include <CPPActressMAS/Environment.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	// Counts its turns and its ends
	struct CountingEnvironment final : cam::Environment {
		using Environment::Environment;
		void turn_finished(const int) override { m_turns.fetch_add(1); }
		void simulation_finished() override { m_finished.fetch_add(1); }
		std::atomic<int> m_turns{0};
		std::atomic<int> m_finished{0};
	};

	struct Idler final : cam::Agent {
		explicit Idler(const std::string& p_name) : Agent(p_name) {}
	};

	struct Thrower final : cam::Agent {
		explicit Thrower(const std::string& p_name, std::atomic<bool>* p_threw = nullptr) :
				Agent(p_name),
				m_threw(p_threw) {}
		void setup() override {
			if (m_threw) {
				m_threw->store(true);
			}
			throw std::runtime_error("no battery");
		}
		std::atomic<bool>* m_threw;
	};

	struct Talker final : cam::Agent {
		explicit Talker(const std::string& p_name) : Agent(p_name) {}
		void default_action() override { cam::print(get_name(), " says ", 1, '-', 2.5, " and ", get_name()); }
	};

	// What a stream receives while it is in place of another
	struct Captured final {
		explicit Captured(std::ostream& p_stream) : m_stream(p_stream), m_former(p_stream.rdbuf(m_text.rdbuf())) {}
		~Captured() { m_stream.rdbuf(m_former); }
		Captured(const Captured&) = delete;
		Captured& operator=(const Captured&) = delete;
		std::ostream& m_stream;
		std::ostringstream m_text;
		std::streambuf* m_former;
	};

} // namespace

TEST_CASE("stopped and awaited when it goes away") {
	CountingEnvironment l_environment({.m_stop_if_empty = false});
	l_environment.add<Idler>("a");
	{
		const cam::Run l_run = l_environment.start_in_background();
		CHECK(cam::test::wait_until([&] { return l_environment.m_turns.load() > 3; }, 10s));
		CHECK(l_environment.m_finished.load() == 0);
	}
	CHECK(l_environment.m_finished.load() == 1);
	const int l_turns = l_environment.m_turns.load();
	std::this_thread::sleep_for(20ms);
	CHECK(l_environment.m_turns.load() == l_turns);
}

TEST_CASE("wait() lets the turns asked run, then what follows runs once") {
	CountingEnvironment l_environment({.m_turns = 50});
	l_environment.add<Idler>("a");
	std::atomic<int> l_then{0};
	cam::Run l_run = l_environment.start_in_background([&] {
		CHECK(l_environment.m_finished.load() == 1);
		l_then.fetch_add(1);
	});
	l_run.wait();
	CHECK(l_environment.m_turns.load() == 50);
	CHECK(l_then.load() == 1);
	l_run.wait();  // nothing left to wait for
	CHECK(l_then.load() == 1);
}

TEST_CASE("a simulation that ended by itself leaves nothing that ends the next one") {
	CountingEnvironment l_environment({.m_turns = 5});
	l_environment.add<Idler>("a");
	for (int i = 1; i <= 20; i++) {
		{
			const cam::Run l_run = l_environment.start_in_background();
			REQUIRE(cam::test::wait_until([&] { return l_environment.m_finished.load() == i; }, 10s, 1ms));
		}
		REQUIRE(l_environment.m_turns.load() == 5 * i);
	}
}

TEST_CASE("the exception of an agent comes out of wait(), once") {
	for (const Mode l_mode: {Mode::Sequential, Mode::Parallel}) {
		CountingEnvironment l_environment({.m_mode = l_mode});
		l_environment.add<Thrower>("lamp");
		bool l_followed = false;
		cam::Run l_run = l_environment.start_in_background([&] { l_followed = true; });
		if (l_mode == Mode::Sequential) {
			CHECK_THROWS_WITH_AS(l_run.wait(), "no battery", std::runtime_error);
		} else {
			CHECK_THROWS_AS(l_run.wait(), cam::AggregateException);
		}
		CHECK_NOTHROW(l_run.wait());
		CHECK_FALSE(l_followed);
	}
}

TEST_CASE("an exception nobody waited for is written on the standard error") {
	const Captured l_error(std::cerr);
	{
		CountingEnvironment l_environment({.m_mode = Mode::Sequential});
		std::atomic<bool> l_threw{false};
		l_environment.add<Thrower>("lamp", &l_threw);
		const cam::Run l_run = l_environment.start_in_background();
		CHECK(cam::test::wait_until([&] { return l_threw.load(); }, 10s));
	}
	CHECK(l_error.m_text.str() == "a simulation in the background ended by an exception: no battery\n");
}

TEST_CASE("it moves: the simulation follows, and the one it replaces ends") {
	CountingEnvironment l_first({.m_stop_if_empty = false});
	CountingEnvironment l_second({.m_stop_if_empty = false});
	cam::Run l_run = l_first.start_in_background();
	cam::Run l_kept = std::move(l_run);
	CHECK(l_first.m_finished.load() == 0);
	l_kept = l_second.start_in_background();
	CHECK(l_first.m_finished.load() == 1);
	CHECK(l_second.m_finished.load() == 0);
}

TEST_CASE("the lines printed by several threads stay whole") {
	const Captured l_output(std::cout);
	{
		cam::Environment l_environment({.m_turns = 21, .m_mode = Mode::Parallel});
		for (int i = 0; i < 50; i++) {
			l_environment.add<Talker>("t");
		}
		l_environment.start();
	}
	std::istringstream l_lines(l_output.m_text.str());
	int l_count = 0;
	for (std::string l_line; std::getline(l_lines, l_line); l_count++) {
		REQUIRE(l_line == "t says 1-2.5 and t");
	}
	CHECK(l_count == 1000);
}
