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

// A grid in a Parallel turn (Grid.h): every agent sees it as it was when the turn began, a cell is taken by one agent
// only, and the cell left is free from the next turn on. The agents run on several threads: each case repeats what may
// go wrong once in a while.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Grid.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;

	struct Badge {
		int m_number = 0;
		std::string m_text = std::string(40, 'x');  // in its own block of memory
	};

	using Field = cam::Grid<Badge, int>;

	// Runs the function given by the test at each action
	struct Walker final : cam::Situated<Field> {
		using Act = std::function<void(Walker&)>;
		explicit Walker(const int p_number, Act p_act = {}) :
				Situated("walker", {p_number}),
				m_number(p_number),
				m_act(std::move(p_act)) {}
		void default_action() override {
			if (m_act) {
				m_act(*this);
			}
		}
		using Situated::here;
		using Situated::look;
		using Situated::move_to;
		using Situated::random;
		using Situated::show;
		using Situated::space;
		using Situated::take_over;
		using Situated::turn;
		const int m_number;

	private:
		Act m_act;
	};

	// Calls a function after each turn
	struct Hooked final : cam::Environment {
		using Environment::Environment;
		void turn_finished(int) override {
			if (m_hook) {
				m_hook();
			}
		}
		std::function<void()> m_hook;
	};

	int number_at(const Field& p_field, const cam::Cell p_cell) {
		const Badge* const l_badge = p_field.view(p_cell);
		return l_badge ? l_badge->m_number : -1;
	}

} // namespace

TEST_CASE("one agent only takes a cell that many want") {
	for (int l_run = 0; l_run < 50; l_run++) {
		Hooked l_environment({.m_turns = 2});
		Field& l_field = l_environment.create_space<Field>(41, 1);
		std::atomic<int> l_winners{0};
		for (int i = 0; i < 40; i++) {
			l_field.add<Walker>({i, 0}, i, [&](Walker& p_walker) {
				if (p_walker.move_to({40, 0})) {
					l_winners++;
					CHECK_NOTHROW((void) p_walker.here());
				}
			});
		}
		l_environment.start();
		CHECK(l_winners == 1);
		CHECK(l_field.size() == 40);
		CHECK_FALSE(l_field.is_free({40, 0}));
		int l_free = 0;
		for (int i = 0; i < 40; i++) {
			l_free += l_field.is_free({i, 0}) ? 1 : 0;
		}
		CHECK(l_free == 1);  // the one that the winner left
	}
}

TEST_CASE("the others see an agent where it was when the turn began, and its cell stays taken until the next one") {
	cam::Environment l_environment({.m_turns = 4});
	Field& l_field = l_environment.create_space<Field>(10, 1);
	std::atomic<int> l_moved{-1};  // the last turn in which the first one moved
	std::atomic<int> l_wrong{0};
	std::atomic<int> l_looks{0};
	l_field.add<Walker>({0, 0}, 0, [&](Walker& p_walker) {
		p_walker.move_to({p_walker.turn(), 0});
		p_walker.show({100 + p_walker.turn()});
		l_wrong += p_walker.here() == cam::Cell{p_walker.turn(), 0} ? 0 : 1;  // it knows where it goes
		l_moved = p_walker.turn();
	});
	for (int i = 0; i < 20; i++) {
		l_environment.add<Walker>(1, [&](Walker& p_walker) {
			// After the first one, when its thread gets there in time
			(void) cam::test::wait_until([&] { return l_moved == p_walker.turn(); }, 100ms, 0ms);
			const int l_turn = p_walker.turn();
			const Field& l_grid = p_walker.space();
			l_wrong += number_at(l_grid, {l_turn - 1, 0}) == (l_turn == 1 ? 0 : 99 + l_turn) ? 0 : 1;
			l_wrong += l_grid.view({l_turn, 0}) ? 1 : 0;
			l_wrong += l_grid.is_free({l_turn - 1, 0}) ? 1 : 0;
			l_wrong += l_moved == l_turn && l_grid.is_free({l_turn, 0}) ? 1 : 0;
			l_wrong += p_walker.move_to({l_turn - 1, 0}) ? 1 : 0;
			l_looks++;
		});
	}
	l_environment.start();
	CHECK(l_wrong == 0);
	CHECK(l_looks == 60);
	CHECK(number_at(l_field, {3, 0}) == 103);
	CHECK(l_field.size() == 1);
}

TEST_CASE("an agent that changes its mind keeps its last cell only") {
	cam::Environment l_environment({.m_turns = 2});
	Field& l_field = l_environment.create_space<Field>(6, 2);
	std::atomic<int> l_wrong{0};
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {  // then back home
		l_wrong += p_walker.move_to({1, 0}) && p_walker.move_to({2, 0}) && p_walker.move_to({0, 0}) ? 0 : 1;
		l_wrong += p_walker.space().is_free({1, 0}) && p_walker.space().is_free({2, 0}) ? 0 : 1;
	});
	l_field.add<Walker>({5, 1}, 2, [&](Walker& p_walker) {  // then elsewhere, then nowhere it may go
		l_wrong += p_walker.move_to({4, 1}) && p_walker.move_to({3, 1}) && !p_walker.move_to({3, 2}) ? 0 : 1;
		l_wrong += p_walker.move_to({3, 1}) && !p_walker.move_to({0, 0}) ? 0 : 1;
	});
	l_environment.start();
	CHECK(l_wrong == 0);
	CHECK(number_at(l_field, {0, 0}) == 1);
	CHECK(number_at(l_field, {3, 1}) == 2);
	CHECK(l_field.size() == 2);
	for (const cam::Cell l_cell: {cam::Cell{1, 0}, cam::Cell{2, 0}, cam::Cell{4, 1}, cam::Cell{5, 1}}) {
		CHECK(l_field.is_free(l_cell));
	}
}

TEST_CASE("one agent only takes over another one, and two that take over each other are not both lost") {
	for (int l_run = 0; l_run < 100; l_run++) {
		cam::Environment l_environment({.m_turns = 2});
		Field& l_field = l_environment.create_space<Field>(12, 1);
		std::atomic<int> l_winners{0};
		std::atomic<int> l_duels{0};
		for (int i = 0; i < 8; i++) {
			l_field.add<Walker>({i, 0}, i, [&](Walker& p_walker) { l_winners += p_walker.take_over({8, 0}) ? 1 : 0; });
		}
		l_field.add<Walker>({8, 0}, 8);
		for (const int i: {10, 11}) {
			l_field.add<Walker>({i, 0}, i,
								[&, i](Walker& p_walker) { l_duels += p_walker.take_over({21 - i, 0}) ? 1 : 0; });
		}
		l_environment.start();
		CHECK(l_winners == 1);
		CHECK(l_duels == 1);
		CHECK(l_environment.agents_count() == 9);
		CHECK(l_field.size() == 9);
		CHECK(number_at(l_field, {8, 0}) < 8);
		CHECK((l_field.is_free({10, 0}) != l_field.is_free({11, 0})));
	}
}

TEST_CASE("two agents that take over each other at the same moment are one winner and one loser") {
	int l_wrong = 0;
	for (int l_run = 0; l_run < 1000; l_run++) {
		cam::Environment l_environment({.m_turns = 2});
		Field& l_field = l_environment.create_space<Field>(2, 1);
		std::atomic<int> l_ready{0};
		std::atomic<int> l_winners{0};
		for (const int i: {0, 1}) {
			l_field.add<Walker>({i, 0}, i, [&, i](Walker& p_walker) {
				l_ready++;
				// The other one is at the same point, unless one thread runs both
				const auto l_until = std::chrono::steady_clock::now() + 200us;
				while (l_ready < 2 && std::chrono::steady_clock::now() < l_until) {}
				l_winners += p_walker.take_over({1 - i, 0}) ? 1 : 0;
			});
		}
		l_environment.start();
		l_wrong += l_winners == 1 && l_field.size() == 1 ? 0 : 1;
	}
	CHECK(l_wrong == 0);
}

TEST_CASE("an agent that stops leaves its cell, and the one it was going to, at the next turn") {
	cam::Environment l_environment({.m_turns = 4});
	Field& l_field = l_environment.create_space<Field>(4, 1);
	std::vector<bool> l_entered;
	l_field.add<Walker>({0, 0}, 1, [](Walker& p_walker) {
		p_walker.move_to({1, 0});
		p_walker.stop();
	});
	l_field.add<Walker>({3, 0}, 2, [&](Walker& p_walker) {
		l_entered.push_back(p_walker.move_to({p_walker.turn() == 1 ? 0 : p_walker.turn() - 2, 0}));
	});
	l_environment.start();
	CHECK(l_entered == std::vector<bool>{false, true, true});
	CHECK(l_field.size() == 1);
	CHECK(number_at(l_field, {1, 0}) == 2);
}

TEST_CASE("the ground adds up the changes of a turn, and is read as it was when the turn began") {
	constexpr int c_agents = 200;
	Hooked l_environment({.m_turns = 11});
	Field& l_field = l_environment.create_space<Field>(20, 10, 0);
	std::atomic<int> l_wrong{0};
	l_environment.m_hook = [&] {
		l_field.change_ground({1, 1}, [](int& p_ground) { p_ground++; });  // between two turns, at once
		l_field.change_ground({2, 2}, [](int& p_ground) { p_ground++; });  // the agents change this one too
	};
	for (int i = 0; i < c_agents; i++) {
		l_field.add<Walker>({i % 20, i / 20}, i, [&](Walker& p_walker) {
			Field& l_grid = p_walker.space();
			const int l_before = (p_walker.turn() - 1) * c_agents;
			l_wrong += l_grid.ground({0, 0}) == l_before ? 0 : 1;
			const int l_after = l_grid.change_ground({0, 0}, [](int& p_ground) { return ++p_ground; });
			l_wrong += l_after > l_before && l_after <= l_before + c_agents ? 0 : 1;
			l_wrong += l_grid.ground({0, 0}) == l_before ? 0 : 1;
			l_wrong += l_grid.ground({1, 1}) == p_walker.turn() ? 0 : 1;
			l_grid.change_ground({2, 2}, [](int& p_ground) { p_ground++; });
		});
	}
	l_environment.start();
	CHECK(l_wrong == 0);
	CHECK(l_field.ground({0, 0}) == 10 * c_agents);
	CHECK(l_field.ground({1, 1}) == 11);
	CHECK(l_field.ground({2, 2}) == 11 + 10 * c_agents);
	l_field.change_all_ground([](int& p_ground) { p_ground = 0; });
	l_environment.continue_simulation(1);
	CHECK(l_field.ground({0, 0}) == c_agents);
}

TEST_CASE("the agents walk, eat, give birth and die: the grid holds the living ones, one per cell") {
	for (unsigned int l_seed = 1; l_seed <= 5; l_seed++) {
		CAPTURE(l_seed);
		Hooked l_environment({.m_turns = 60, .m_seed = l_seed});
		Field& l_field = l_environment.create_space<Field>(16, 16);
		l_field.share({0, 0});
		std::atomic<int> l_births{0};
		std::atomic<int> l_eaten{0};
		std::function<void(Walker&)> l_live = [&](Walker& p_walker) {
			cam::Random& l_random = p_walker.random();
			for (int i = 0; i < 2; i++) {
				if (const auto l_cell = l_random.pick(p_walker.space().free_beside(p_walker.here()))) {
					p_walker.move_to(*l_cell);
				}
			}
			std::size_t l_letters = 0;
			for (const auto& l_seen: p_walker.look(2)) {
				l_letters += l_seen.m_view.m_text.size();
			}
			p_walker.show({p_walker.m_number, std::string(40 + l_letters % 2, 'y')});
			if (l_random.chance(0.1)) {
				l_eaten += p_walker.take_over({l_random.below(16), l_random.below(16)}) ? 1 : 0;
			}
			if (l_random.chance(0.2)) {
				l_births += p_walker.space().add<Walker>({l_random.below(16), l_random.below(16)}, 1, l_live) ? 1 : 0;
			}
			if (l_random.chance(0.03)) {
				p_walker.stop();
			}
		};
		int l_wrong = 0;
		l_environment.m_hook = [&] {
			std::map<cam::Cell, int> l_cells;
			std::set<cam::AgentId> l_ids;
			for (const auto& l_seen: l_field.look({0, 0}, 16)) {
				l_wrong += ++l_cells[l_seen.m_cell] > 1 && l_seen.m_cell != cam::Cell{0, 0} ? 1 : 0;
				l_wrong += l_ids.insert(l_seen.m_id).second ? 0 : 1;
			}
			l_wrong += l_ids.size() == static_cast<std::size_t>(l_environment.agents_count()) ? 0 : 1;
		};
		for (int j = 0; j < 80; j++) {
			l_field.add<Walker>({j % 16, j / 16}, j, l_live);
		}
		l_environment.start();
		CHECK(l_wrong == 0);
		CHECK(l_births > 0);
		CHECK(l_eaten > 0);
	}
}

TEST_CASE("a window reads whole pictures while the simulation runs") {
	cam::Environment l_environment({.m_seed = 4});
	Field& l_field = l_environment.create_space<Field>(20, 20, 0);
	for (int i = 0; i < 100; i++) {
		l_field.add<Walker>({i % 20, i / 20}, i, [](Walker& p_walker) {
			if (const auto l_cell = p_walker.random().pick(p_walker.space().free_beside(p_walker.here()))) {
				p_walker.move_to(*l_cell);
			}
			p_walker.space().change_ground({0, 0}, [](int& p_ground) { p_ground++; });
		});
	}
	const cam::Run l_run = l_environment.start_in_background();
	int l_wrong = 0;
	int l_last = 0;
	REQUIRE(cam::test::wait_until([&] { return !l_field.picture()->m_agents.empty(); }, 20s, 0ms));
	REQUIRE(cam::test::wait_until(
		[&] {
			const auto l_picture = l_field.picture();
			std::set<cam::Cell> l_cells;
			for (const auto& l_agent: l_picture->m_agents) {
				l_cells.insert(l_agent.m_cell);
			}
			l_wrong += l_cells.size() == 100 ? 0 : 1;
			const int l_ground = l_picture->ground({0, 0});
			l_wrong += l_ground % 100 == 0 && l_ground >= l_last ? 0 : 1;  // of one turn, never of an earlier one
			l_last = l_ground;
			return l_ground > 30000;
		},
		20s, 0ms));
	CHECK(l_wrong == 0);
}

namespace {

	// Goes from one environment to the other, and takes there the cell it had
	class Traveller final : public cam::Situated<Field> {
	private:
		bool m_is_away = false;
		cam::Cell m_from;

	public:
		static inline std::atomic<int> s_arrived{0};
		static inline std::atomic<int> s_refused{0};
		static inline std::atomic<int> s_back{0};

		explicit Traveller(const std::string& p_name) : Situated(p_name) {}
		[[nodiscard]] json save_state() const override { return {{"x", here().m_x}, {"y", here().m_y}}; }
		void load_state(const json& p_state) override {
			m_is_away = true;
			m_from = {p_state["x"].get<int>(), p_state["y"].get<int>()};
		}
		void setup() override {
			if (m_is_away && move_to(m_from)) {
				s_arrived++;
			}
		}
		void default_action() override {
			if (m_is_away || turn() < 2 || m_from == here()) {
				return;
			}
			if (const auto l_there = find_environment("there"); l_there && move(*l_there)) {
				m_from = here();
			}
		}
		void move_failed(const cam::transport::Error&) override {
			s_refused++;
			s_back += space().view(here()) ? 1 : 0;  // in its cell again
		}
	};

	// Two environments and fifty agents that go from the first to the second
	void travel(const cam::EnvironmentMasMode p_mode, const bool p_is_welcome,
				const std::function<void(int, int)>& p_check) {
		Traveller::s_arrived = 0;
		Traveller::s_refused = 0;
		Traveller::s_back = 0;
		cam::Environment l_here({.m_mode = p_mode, .m_endpoint = {.m_name = "here"}, .m_stop_if_empty = false});
		cam::EnvironmentConfig l_config = {
			.m_mode = p_mode, .m_endpoint = {.m_name = "there"}, .m_stop_if_empty = false};
		if (!p_is_welcome) {
			l_config.m_accepted_agent_types = std::vector<std::string>{};  // nobody
		}
		cam::Environment l_there(l_config);
		if (p_is_welcome) {
			l_there.register_agent_type<Traveller>("GridTraveller");
		}
		Field& l_from = l_here.create_space<Field>(10, 10);
		Field& l_to = l_there.create_space<Field>(10, 10);
		for (int i = 0; i < 50; i++) {
			l_from.add<Traveller>({1 + i % 9, i / 9}, "traveller");
		}
		{
			const cam::Run l_second = l_there.start_in_background();
			const cam::Run l_first = l_here.start_in_background();
			CHECK(cam::test::wait_until(
				[&] { return (p_is_welcome ? Traveller::s_arrived : Traveller::s_refused) == 50; }, 40s));
			if (p_is_welcome) {
				CHECK(cam::test::wait_until([&] { return l_from.picture()->m_agents.empty(); }, 20s));
			}
		}
		p_check(l_from.size(), l_to.size());
	}

} // namespace

TEST_CASE("an agent that moves leaves its cell, and takes one where it arrives") {
	for (const auto l_mode: {cam::EnvironmentMasMode::Parallel, cam::EnvironmentMasMode::Sequential}) {
		travel(l_mode, true, [](const int p_from, const int p_to) {
			CHECK(p_from == 0);
			CHECK(p_to == 50);
		});
	}
}

TEST_CASE("an agent that its destination refuses is still in its cell") {
	travel(cam::EnvironmentMasMode::Parallel, false, [](const int p_from, const int p_to) {
		CHECK(p_from == 50);
		CHECK(p_to == 0);
		CHECK(Traveller::s_back == 50);
	});
}
