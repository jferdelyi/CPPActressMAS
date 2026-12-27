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

// What the agents show and see (Agent::show, Agent::look), as the observables of the C# (GetListOfObservableAgents): an
// agent sees what the others show, never itself, nor those that show nothing, nor one that has stopped; in a sequential
// turn as they are at this moment, in a Parallel one as they were when it began.
// Agents record into a Recorder and never assert; the tests check after start().

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"

namespace {

	using cam::Mode;

	cam::test::Recorder g_recorder;

	struct Color {
		std::string m_name;
	};

	struct Tick {
		int m_value;
	};

	// Red, and looks for red agents: itself red, it must never see itself.
	struct Watcher final : cam::Agent {
		explicit Watcher(const std::string& p_name) : Agent(p_name) {}
		void setup() override { show(Color{"red"}); }
		void default_action() override {
			std::vector<std::string> l_names;
			for (const auto& l_seen: look<Color>()) {
				if (l_seen.m_view.m_name == "red") {
					l_names.push_back(l_seen.m_name);
				}
			}
			std::sort(l_names.begin(), l_names.end());
			std::string l_text;
			for (const auto& l_name: l_names) {
				l_text += (l_text.empty() ? "" : ",") + l_name;
			}
			g_recorder.record("watcher:saw:" + l_text);
		}
	};

	// Shows a color, and does not look.
	struct Painted final : cam::Agent {
		Painted(const std::string& p_name, std::string p_color) : Agent(p_name), m_color(std::move(p_color)) {}
		void setup() override { show(Color{m_color}); }
		void default_action() override { g_recorder.record("painted:acts"); }

	private:
		std::string m_color;
	};

	// Shows nothing: it is never seen.
	struct Hidden final : cam::Agent {
		explicit Hidden(const std::string& p_name) : Agent(p_name) {}
	};

	// Red, stops at its second action: seen until it stops, never after.
	struct Quitter final : cam::Agent {
		explicit Quitter(const std::string& p_name) : Agent(p_name) {}
		void setup() override { show(Color{"red"}); }
		void default_action() override {
			if (++m_actions == 2) {
				stop();
			}
		}

	private:
		int m_actions = 0;
	};

	// Shows the number of its last action, 0 after its setup.
	struct Ticker final : cam::Agent {
		explicit Ticker(const std::string& p_name) : Agent(p_name) {}
		void setup() override { show(Tick{0}); }
		void default_action() override { show(Tick{++m_ticks}); }

	private:
		int m_ticks = 0;
	};

	// Records the tick it sees, at each of its turns.
	struct TickWatcher final : cam::Agent {
		explicit TickWatcher(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			for (const auto& l_seen: look<Tick>()) {
				g_recorder.record(name() + ":tick=" + std::to_string(l_seen.m_view.m_value));
			}
		}
	};

	// The same number twice, in two blocks of memory
	struct Twins {
		std::vector<int> m_first;
		std::vector<int> m_second;
	};

	// Shows the same number twice, many times in each action.
	struct Pair final : cam::Agent {
		explicit Pair(const std::string& p_name) : Agent(p_name) {}
		void setup() override { write(0); }
		void default_action() override {
			for (int i = 0; i < 100; ++i) {
				write(++m_value);
			}
		}

	private:
		void write(const int p_value) { show(Twins{{p_value}, {p_value}}); }
		int m_value = 0;
	};

	// Records whether the two numbers of each pair it sees are equal, and those of the turn before.
	struct PairChecker final : cam::Agent {
		explicit PairChecker(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			for (const auto& l_seen: look<Twins>()) {
				const auto& [l_first, l_second] = l_seen.m_view;
				g_recorder.record(l_first == l_second && l_first.front() == 100 * (turn() - 1) ? "pair:whole"
																							   : "pair:torn");
			}
		}
	};

	// Red from its constructor, before any setup.
	struct Newborn final : cam::Agent {
		explicit Newborn(const std::string& p_name) : Agent(p_name) { show(Color{"red"}); }
	};

	// Adds a red agent at its first action.
	struct Maker final : cam::Agent {
		explicit Maker(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			if (!m_done) {
				m_done = true;
				environment()->add<Newborn>("newcomer");
			}
		}

	private:
		bool m_done = false;
	};

	// The entries of the recorder that start with a prefix, in their order
	std::vector<std::string> entries_of(const std::string& p_prefix) {
		const auto l_entries = g_recorder.entries();
		std::vector<std::string> l_found;
		std::copy_if(l_entries.begin(), l_entries.end(), std::back_inserter(l_found),
					 [&p_prefix](const std::string& p_entry) { return p_entry.starts_with(p_prefix); });
		return l_found;
	}

}  // namespace

TEST_SUITE("observables") {

	TEST_CASE(
		"an agent sees the others that show what it looks for, never itself, nor one that shows nothing, nor a stopped agent") {
		for (const auto l_mode: {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel}) {
			g_recorder.clear();
			cam::Environment l_env({.m_turns = 6, .m_mode = l_mode});
			l_env.add<Watcher>("watcher");
			l_env.add<Painted>("red", "red");
			l_env.add<Painted>("green", "green");
			l_env.add<Hidden>("hidden");
			l_env.add<Quitter>("quitter");
			l_env.start();

			const auto l_entries = g_recorder.entries();
			std::vector<std::string> l_watcher;
			std::copy_if(l_entries.begin(), l_entries.end(), std::back_inserter(l_watcher),
						 [](const std::string& p_entry) { return p_entry.starts_with("watcher:saw:"); });
			REQUIRE(l_watcher.size() == 5);  // once per turn after the setup turn
			for (const auto& l_seen: l_watcher) {
				// the red agents only: never itself, nor the green one, nor the hidden one (it shows nothing)
				CHECK((l_seen == "watcher:saw:quitter,red" || l_seen == "watcher:saw:red"));
			}
			CHECK(l_watcher.front() == "watcher:saw:quitter,red");  // turn 1: the quitter has not stopped yet
			CHECK(l_watcher.back() == "watcher:saw:red");  // once stopped, the quitter is no longer seen
		}
	}

	TEST_CASE("an agent that shows and never looks acts at every turn, in every mode") {
		for (const auto l_mode: {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel}) {
			g_recorder.clear();
			cam::Environment l_env({.m_turns = 4, .m_mode = l_mode});
			l_env.add<Painted>("painted", "red");
			l_env.add<Watcher>("red");
			l_env.start();
			CHECK(g_recorder.count_of("painted:acts") == 3);  // once per turn after the setup turn
		}
	}

	TEST_CASE("in a sequential turn, an agent sees what an agent that ran before it wrote in that turn, as the C#") {
		g_recorder.clear();
		cam::Environment l_env({.m_turns = 4, .m_mode = Mode::Sequential});
		l_env.add<TickWatcher>("before");
		l_env.add<Ticker>("ticker");
		l_env.add<TickWatcher>("after");
		l_env.start();  // turn 0: the setups; turns 1 to 3: the ticker shows 1, 2, then 3
		const std::vector<std::string> l_expected = {"before:tick=0", "after:tick=1",  "before:tick=1",
													 "after:tick=2",  "before:tick=2", "after:tick=3"};
		CHECK(g_recorder.entries() == l_expected);
	}

	TEST_CASE("in a Parallel turn, an agent never sees a view half written") {
		g_recorder.clear();
		cam::Environment l_env({.m_turns = 30, .m_mode = Mode::Parallel});
		for (int i = 0; i < 4; ++i) {
			l_env.add<Pair>("pair" + std::to_string(i));
			l_env.add<PairChecker>("checker" + std::to_string(i));
		}
		l_env.start();
		CHECK(g_recorder.count_of("pair:whole") ==
			  4 * 4 * 29);  // each checker sees the 4 pairs at each turn after the setup
		CHECK(g_recorder.count_of("pair:torn") == 0);
	}

	TEST_CASE("in a Parallel turn, every agent observes the others as they were when the turn began") {
		constexpr int WATCHERS = 30;
		constexpr int TURNS = 20;
		g_recorder.clear();
		cam::Environment l_env({.m_turns = TURNS, .m_mode = Mode::Parallel});
		l_env.add<Ticker>("ticker");  // may run before, between or after the watchers
		for (int i = 0; i < WATCHERS; ++i) {
			l_env.add<TickWatcher>("watcher" + std::to_string(i));
		}
		l_env.start();
		for (int l_turn = 1; l_turn < TURNS; ++l_turn) {
			// Each watcher sees, in each turn, what the ticker showed at the end of the one before, once
			for (int i = 0; i < WATCHERS; ++i) {
				CHECK(g_recorder.count_of("watcher" + std::to_string(i) + ":tick=" + std::to_string(l_turn - 1)) == 1);
			}
		}
		CHECK(g_recorder.count() == static_cast<std::size_t>(WATCHERS * (TURNS - 1)));
	}

	TEST_CASE("an agent added during a turn is seen in that turn, as the C#") {
		g_recorder.clear();
		cam::Environment l_env({.m_turns = 3, .m_mode = Mode::Sequential});
		l_env.add<Maker>("maker");
		l_env.add<Watcher>("watcher");  // runs after the maker in each turn
		l_env
			.start();  // turn 1: the maker adds the newcomer, which the watcher sees at once; turn 2: inserted, still seen
		CHECK(entries_of("watcher:saw:") == std::vector<std::string>{"watcher:saw:newcomer", "watcher:saw:newcomer"});
	}
}
