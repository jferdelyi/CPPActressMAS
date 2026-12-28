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

// A grid in the Sequential modes and between two turns (Grid.h): who stands where, who is seen, the cells left by the
// agents that stop, are removed or move to another environment, the ground, the picture. tests/unit/grid_parallel.cpp
// has what is of a Parallel turn alone.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Grid.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::Mode;

	struct Badge {
		int m_number = 0;
	};
	void to_json(cam::json& p_json, const Badge& p_badge) {
		p_json = {{"number", p_badge.m_number}};
	}

	using Field = cam::Grid<Badge, int>;

	static_assert(std::ranges::input_range<decltype(std::declval<const Field&>().look({}, 1))>);

	// Runs the function given by the test at each action
	struct Walker final : cam::Situated<Field> {
		using Act = std::function<void(Walker&)>;
		explicit Walker(const int p_number, Act p_act = {}) : Situated("walker", {p_number}), m_act(std::move(p_act)) {}
		void default_action() override {
			if (m_act) {
				m_act(*this);
			}
		}
		using Situated::environment;
		using Situated::here;
		using Situated::look;
		using Situated::move_to;
		using Situated::random;
		using Situated::show;
		using Situated::space;
		using Situated::take_over;
		using Situated::turn;

	private:
		Act m_act;
	};

	// The numbers around a cell, in the order of the loop
	std::vector<int> numbers(const Field& p_field, const cam::Cell p_cell, const int p_distance) {
		std::vector<int> l_numbers;
		for (const auto& l_seen: p_field.look(p_cell, p_distance)) {
			l_numbers.push_back(l_seen.m_view.m_number);
		}
		return l_numbers;
	}

	int number_at(const Field& p_field, const cam::Cell p_cell) {
		const Badge* const l_badge = p_field.view(p_cell);
		return l_badge ? l_badge->m_number : -1;
	}

} // namespace

TEST_CASE("two cells are the same with the same column and the same row") {
	CHECK(cam::Cell{3, 5} == cam::Cell{3, 5});
	CHECK(cam::Cell{3, 5} != cam::Cell{3, 6});
	CHECK(cam::Cell{3, 5} != cam::Cell{4, 5});
	CHECK(cam::Cell{3, 5} != cam::Cell{5, 3});
	CHECK(cam::Cell{3, 9} < cam::Cell{4, 0});
	CHECK(cam::Cell{3, 5} < cam::Cell{3, 6});
}

TEST_CASE("an agent has a cell to itself, whatever its environment does with it") {
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(4, 3);
	CHECK(&l_environment.space<Field>() == &l_field);
	CHECK(l_field.width() == 4);
	CHECK(l_field.height() == 3);
	const auto l_first = l_field.add<Walker>({1, 2}, 1);
	REQUIRE(l_first);
	CHECK_FALSE(l_field.add<Walker>({1, 2}, 2));  // taken
	for (const cam::Cell l_outside: {cam::Cell{4, 0}, cam::Cell{0, 3}, cam::Cell{-1, 0}, cam::Cell{0, -1}}) {
		CHECK_FALSE(l_field.holds(l_outside));
		CHECK_FALSE(l_field.is_free(l_outside));
		CHECK_FALSE(l_field.view(l_outside));
		CHECK_FALSE(l_field.add<Walker>(l_outside, 2));
	}
	CHECK(l_environment.agents_count() == 1);  // a refused agent is nowhere
	CHECK(l_field.size() == 1);
	CHECK(number_at(l_field, {1, 2}) == 1);
	CHECK(l_field.is_free({1, 1}));
	CHECK_FALSE(l_field.is_free({1, 2}));
	l_environment.remove(*l_first);
	CHECK(l_field.size() == 0);
	CHECK(l_field.is_free({1, 2}));
	CHECK(l_field.add<Walker>({1, 2}, 3));
}

TEST_CASE("a cell shared holds several agents") {
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(2, 1);
	l_field.allow_many({1, 0});
	std::vector<cam::AgentId> l_ids;
	for (const int l_number: {1, 2, 3}) {
		l_ids.push_back(*l_field.add<Walker>({1, 0}, l_number));
	}
	CHECK(l_field.size() == 3);
	CHECK(l_field.is_free({1, 0}));
	l_environment.remove(l_ids[1]);
	std::vector<int> l_numbers = numbers(l_field, {1, 0}, 0);
	std::ranges::sort(l_numbers);
	CHECK(l_numbers == std::vector<int>{1, 3});
	CHECK_THROWS_AS(l_field.allow_many({2, 0}), std::out_of_range);
}

TEST_CASE("a loop goes through the agents around a cell, row after row, within the edges") {
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(5, 5);
	for (int i = 0; i < 25; i++) {
		if (i % 5 != 2) {  // the middle column stays empty
			l_field.add<Walker>({i % 5, i / 5}, i);
		}
	}
	CHECK(numbers(l_field, {1, 1}, 1) == std::vector<int>{0, 1, 5, 6, 10, 11});
	CHECK(numbers(l_field, {0, 0}, 1) == std::vector<int>{0, 1, 5, 6});
	CHECK(numbers(l_field, {4, 4}, 0) == std::vector<int>{24});
	CHECK(numbers(l_field, {2, 2}, 0).empty());
	CHECK(numbers(l_field, {2, 2}, 100).size() == 20);
	CHECK(numbers(l_field, {9, 9}, 1).empty());
	CHECK(numbers(l_field, {-3, 2}, 1).empty());
	CHECK(l_field.look({2, 2}, 0).empty());
	const auto l_cells = l_field.beside({0, 0}, [](cam::Cell) { return true; });
	CHECK(std::vector(l_cells.begin(), l_cells.end()) == std::vector<cam::Cell>{{0, 1}, {1, 0}});
	const auto l_free = l_field.free_beside({1, 1});
	CHECK(std::vector(l_free.begin(), l_free.end()) == std::vector<cam::Cell>{{2, 1}});
}

TEST_CASE("what an agent does is seen at once by those that run after it") {
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(5, 1);
	std::vector<std::vector<int>> l_seen;
	std::vector<bool> l_moved;
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
		l_moved.push_back(p_walker.move_to({3, 0}));  // the second one is there
		l_moved.push_back(p_walker.move_to({5, 0}));  // beyond the edge
		l_moved.push_back(p_walker.move_to({2, 0}));
		l_moved.push_back(p_walker.move_to(p_walker.here()));
		p_walker.show({7});
		CHECK_NOTHROW((void) p_walker.space());
	});
	l_field.add<Walker>({3, 0}, 2, [&](Walker& p_walker) {
		std::vector<int> l_around;
		for (const auto& l_other: p_walker.look(1)) {
			l_around.push_back(l_other.m_view.m_number);
		}
		l_seen.push_back(l_around);
		l_moved.push_back(p_walker.move_to({0, 0}));  // the cell just left
	});
	l_environment.start();
	CHECK(l_moved == std::vector<bool>{false, false, true, true, true});
	CHECK(l_seen == std::vector<std::vector<int>>{{7}});
	CHECK(number_at(l_field, {0, 0}) == 2);
	CHECK(number_at(l_field, {2, 0}) == 7);
	CHECK(l_field.size() == 2);
}

TEST_CASE("an agent that stops leaves its cell at once, and moves no more") {
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(3, 1);
	bool l_moved = true;
	bool l_taken = true;
	bool l_entered = false;
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
		p_walker.stop();
		l_moved = p_walker.move_to({1, 0});
		l_taken = p_walker.take_over({2, 0});
	});
	l_field.add<Walker>({2, 0}, 2, [&](Walker& p_walker) {
		l_entered = p_walker.space().is_free({0, 0}) && p_walker.space().size() == 1 && p_walker.move_to({0, 0});
	});
	l_environment.start();
	CHECK_FALSE(l_moved);
	CHECK_FALSE(l_taken);
	CHECK(l_entered);
	CHECK(number_at(l_field, {0, 0}) == 2);
	CHECK(l_field.size() == 1);
}

TEST_CASE("agents of a shared cell that stop in the middle of a loop do not hide the next one") {
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(2, 1);
	l_field.allow_many({1, 0});
	std::set<int> l_seen;
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
		for (const auto& l_other: p_walker.look(1)) {
			l_seen.insert(l_other.m_view.m_number);
			p_walker.environment()->remove(l_other.m_id);
		}
		CHECK(p_walker.space().size() == 1);
	});
	for (const int l_number: {2, 3, 4}) {
		l_field.add<Walker>({1, 0}, l_number);
	}
	l_environment.start();
	CHECK(l_seen == std::set<int>{2, 3, 4});
	CHECK(l_field.size() == 1);
}

TEST_CASE("an agent stopped by another thread during a turn is seen no more, and leaves its cell") {
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(2, 1);
	bool l_entered = false;
	const auto l_other = l_field.add<Walker>({1, 0}, 2);
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
		if (p_walker.turn() == 1) {
			std::thread([&] { l_environment.remove(*l_other); }).join();
			l_entered = p_walker.space().size() == 1 && p_walker.look(1).empty() && p_walker.move_to({1, 0});
		}
	});
	l_environment.start();
	CHECK(l_entered);
	CHECK(l_field.size() == 1);
	CHECK(number_at(l_field, {1, 0}) == 1);
}

TEST_CASE("an agent that stops before its first turn is not counted any more") {
	// It leaves its cell at once, or at the next boundary only where a cell is open to many
	for (const bool l_is_sharing: {false, true}) {
		CAPTURE(l_is_sharing);
		cam::Environment l_environment({.m_turns = 4, .m_mode = Mode::Sequential});
		Field& l_field = l_environment.create_space<Field>(3, 1);
		if (l_is_sharing) {
			l_field.allow_many({2, 0});
		}
		std::vector<int> l_sizes;
		l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
			if (p_walker.turn() == 1) {
				const auto l_young = std::make_shared<Walker>(2);
				p_walker.environment()->add(l_young);
				CHECK(l_young->move_to({1, 0}));
				l_sizes.push_back(p_walker.space().size());
				l_young->stop();
			}
			l_sizes.push_back(p_walker.space().size());
		});
		l_environment.start();
		CHECK(l_sizes == std::vector<int>{2, 1, 1, 1});
		CHECK(l_field.is_free({1, 0}));
	}
}

TEST_CASE("an agent takes over the cell of another one, which leaves the environment") {
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(4, 1);
	l_field.allow_many({3, 0});
	std::vector<bool> l_taken;
	bool l_acted = false;
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
		for (const cam::Cell l_cell: {cam::Cell{2, 0}, cam::Cell{0, 0}, cam::Cell{3, 0}, cam::Cell{4, 0}}) {
			l_taken.push_back(p_walker.take_over(l_cell));  // nobody, itself, a shared cell, beyond the edge
		}
		l_taken.push_back(p_walker.take_over({1, 0}));
	});
	l_field.add<Walker>({1, 0}, 2, [&](Walker&) { l_acted = true; });
	l_field.add<Walker>({3, 0}, 3);
	l_environment.start();
	CHECK(l_taken == std::vector<bool>{false, false, false, false, true});
	CHECK_FALSE(l_acted);
	CHECK(number_at(l_field, {1, 0}) == 1);
	CHECK(l_environment.agents_count() == 2);
	CHECK(l_field.size() == 2);
}

TEST_CASE("the ground changes at once, and holds any type, a bool too") {
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(2, 2, 5);
	CHECK(l_field.ground({1, 1}) == 5);
	CHECK(l_field.change_ground({1, 1}, [](int& p_ground) { return ++p_ground; }) == 6);
	CHECK(l_field.ground({1, 1}) == 6);
	l_field.change_all_ground([](int& p_ground) { p_ground *= 2; });
	CHECK(l_field.ground({1, 1}) == 12);
	CHECK(l_field.ground({0, 0}) == 10);
	CHECK_THROWS_AS((void) l_field.ground({2, 0}), std::out_of_range);
	CHECK_THROWS_AS(l_field.change_ground({0, -1}, [](int&) {}), std::out_of_range);
	auto& l_flags = l_environment.create_space<cam::Grid<Badge, bool>>(2, 1);
	l_flags.change_ground({0, 0}, [](bool& p_flag) { p_flag = true; });
	CHECK(l_flags.ground({0, 0}));
	CHECK_FALSE(l_flags.ground({1, 0}));
}

TEST_CASE("a space is made once, before the agents run, and asked for by its type") {
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	CHECK_THROWS_AS((void) l_environment.space<Field>(), std::logic_error);
	CHECK_THROWS_AS(l_environment.create_space<Field>(0, 3), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.create_space<Field>(3, -1), std::invalid_argument);
	Field& l_field = l_environment.create_space<Field>(2, 1);
	CHECK_THROWS_AS(l_environment.create_space<Field>(2, 1), std::logic_error);
	int l_refused = 0;
	l_field.add<Walker>({0, 0}, 1, [&](Walker& p_walker) {
		const auto l_refuses = [&](const std::function<void()>& p_call) {
			try {
				p_call();
			} catch (const std::logic_error&) { l_refused++; }
		};
		l_refuses([&] { p_walker.environment()->create_space<cam::Grid<int>>(2, 1); });
		l_refuses([&] { p_walker.space().allow_many({0, 0}); });
		l_refuses([&] { p_walker.space().change_all_ground([](int&) {}); });
	});
	l_environment.start();
	CHECK(l_refused == 3);
}

TEST_CASE("an agent added without a cell stands nowhere until it goes to one") {
	cam::Environment l_environment({.m_turns = 3, .m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(3, 1);
	std::vector<int> l_sizes;
	l_environment.add<Walker>(1, [&](Walker& p_walker) {
		l_sizes.push_back(p_walker.space().size());
		p_walker.move_to({p_walker.turn(), 0});
	});
	l_environment.start();
	CHECK(l_sizes == std::vector<int>{0, 1});
	CHECK(number_at(l_field, {2, 0}) == 1);
	// Outside an environment
	Walker l_alone(1);
	CHECK_THROWS_AS(l_alone.move_to({0, 0}), std::logic_error);
	CHECK(l_alone.here() == cam::Cell{0, 0});
	// Without such a grid
	cam::Environment l_flat({.m_turns = 2, .m_mode = Mode::Sequential});
	bool l_thrown = false;
	l_flat.add<Walker>(1, [&](Walker& p_walker) {
		try {
			p_walker.move_to({0, 0});
		} catch (const std::logic_error&) { l_thrown = true; }
	});
	l_flat.start();
	CHECK(l_thrown);
}

TEST_CASE("the agents of a grid are seen by look() too, and read from outside with their cell") {
	const auto l_named = [](const std::string& p_name) {
		return cam::EnvironmentConfig{.m_mode = Mode::Sequential,
									  .m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = "grid-seen"},
									  .m_endpoint = {.m_name = p_name},
									  .m_stop_if_empty = false};
	};
	cam::Environment l_environment(l_named("field"));
	Field& l_field = l_environment.create_space<Field>(3, 3);
	l_field.add<Walker>({2, 1}, 4);
	int l_sum = 0;
	for (const auto& l_seen: l_environment.look<Badge>()) {
		l_sum += l_seen.m_view.m_number;
	}
	CHECK(l_sum == 4);
	cam::Environment l_tool(l_named("tool"));
	const cam::Run l_run = l_environment.start_in_background();
	const cam::Run l_tool_run = l_tool.start_in_background();
	REQUIRE(l_tool.wait_for_environment("field", 20s));
	const auto l_answer =
		l_tool
			.ask_environment(l_environment.id(), cam::json{{"cam-admin", 1}, {"op", "agents"}, {"observables", true}},
							 20s)
			.get();
	REQUIRE(l_answer);
	CHECK(l_answer.value()->as_json()["agents"][0]["observables"] == cam::json{{"number", 4}, {"x", 2}, {"y", 1}});
}

TEST_CASE("an agent kept after its environment stands nowhere, and enters another one") {
	const auto l_walker = std::make_shared<Walker>(1, [](Walker& p_walker) { p_walker.move_to({1, 0}); });
	{
		cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
		Field& l_field = l_environment.create_space<Field>(2, 1);
		l_environment.add(l_walker);
		l_environment.start();
		CHECK(number_at(l_field, {1, 0}) == 1);
	}
	cam::Environment l_other({.m_turns = 2, .m_mode = Mode::Sequential});
	Field& l_field = l_other.create_space<Field>(2, 1);
	l_other.add(l_walker);
	l_other.start();
	CHECK(number_at(l_field, {1, 0}) == 1);
	CHECK(l_field.size() == 1);
}

TEST_CASE("a grid holds the living agents, and the same seed gives the same run") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom}) {
		CAPTURE(static_cast<int>(l_mode));
		std::vector<std::vector<std::pair<cam::Cell, int>>> l_runs;
		for (int i = 0; i < 2; i++) {
			cam::Environment l_environment({.m_turns = 60, .m_mode = l_mode, .m_seed = 5});
			Field& l_field = l_environment.create_space<Field>(8, 8);
			// They walk, eat, give birth and die at random
			std::function<void(Walker&)> l_live = [&](Walker& p_walker) {
				cam::Random& l_random = p_walker.random();
				if (const auto l_cell = l_random.pick(p_walker.space().free_beside(p_walker.here()))) {
					p_walker.move_to(*l_cell);
				}
				if (l_random.chance(0.1)) {
					p_walker.take_over({l_random.below(8), l_random.below(8)});
				}
				if (l_random.chance(0.3)) {
					p_walker.space().add<Walker>({l_random.below(8), l_random.below(8)}, 1, l_live);
				}
				if (l_random.chance(0.05)) {
					p_walker.stop();
				}
			};
			for (int j = 0; j < 20; j++) {
				l_field.add<Walker>({j % 8, j / 8}, j, l_live);
			}
			l_environment.start();
			std::map<cam::Cell, int> l_cells;
			std::vector<std::pair<cam::Cell, int>> l_run;
			for (const auto& l_seen: l_field.look({0, 0}, 8)) {
				CHECK(++l_cells[l_seen.m_place] == 1);
				l_run.emplace_back(l_seen.m_place, l_seen.m_view.m_number);
			}
			CHECK(l_field.size() == static_cast<int>(l_environment.agents_count()));
			CHECK(l_field.size() == static_cast<int>(l_run.size()));
			l_runs.push_back(std::move(l_run));
		}
		CHECK(l_runs[0] == l_runs[1]);
		CHECK_FALSE(l_runs[0].empty());
	}
}

TEST_CASE("a picture is the grid at the end of a turn, and nothing changes it") {
	cam::Environment l_environment({.m_mode = Mode::Sequential, .m_stop_if_empty = false});
	Field& l_field = l_environment.create_space<Field>(3, 1, 4);
	l_field.add<Walker>({0, 0}, 1, [](Walker& p_walker) {
		p_walker.move_to({1, 0});
		p_walker.space().change_ground({2, 0}, [](int& p_ground) { p_ground = 9; });
	});
	const auto l_before = l_field.picture();
	REQUIRE(l_before->m_agents.size() == 1);
	CHECK(l_before->m_agents[0].m_place == cam::Cell{0, 0});
	CHECK(l_before->m_agents[0].m_view.m_number == 1);
	CHECK(l_field.count([](const Badge& p_badge) { return p_badge.m_number == 1; }) == 1);
	CHECK(l_field.count([](const Badge& p_badge) { return p_badge.m_number == 2; }) == 0);
	CHECK(l_before->ground({2, 0}) == 4);
	CHECK_THROWS_AS((void) l_before->ground({3, 0}), std::out_of_range);
	CHECK_THROWS_AS((void) l_before->ground({0, 1}), std::out_of_range);
	l_environment.step(2);
	{
		const cam::Run l_run = l_environment.start_in_background();
		CHECK(cam::test::wait_until([&] { return l_field.picture()->ground({2, 0}) == 9; }, 20s));
		CHECK(l_field.picture()->m_agents.at(0).m_place == cam::Cell{1, 0});
	}
	CHECK(l_before->m_agents[0].m_place == cam::Cell{0, 0});
	CHECK(l_field.picture()->m_agents.size() == 1);
}

TEST_CASE("a first picture asked of a simulation on hold comes without a turn") {
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	Field& l_field = l_environment.create_space<Field>(3, 1, 4);
	std::atomic<int> l_turns{0};
	l_field.add<Walker>({0, 0}, 1, [&](Walker&) { l_turns++; });
	l_environment.step(2);
	const cam::Run l_run = l_environment.start_in_background();
	REQUIRE(cam::test::wait_until([&] { return l_turns == 1; }, 20s));
	std::this_thread::sleep_for(50ms);  // on hold by now, most of the time
	CHECK(l_field.picture()->ground({2, 0}) >= 0);  // blank or not, it has its cells
	CHECK(cam::test::wait_until([&] { return l_field.picture()->m_agents.size() == 1; }, 20s));
	CHECK(l_field.picture()->ground({2, 0}) == 4);
	CHECK(l_turns == 1);
}

TEST_CASE("the cells beside a cell: none on a board of one cell") {
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	const auto& l_alone = l_environment.create_space<cam::Grid<Badge, bool>>(1, 1);
	CHECK(l_alone.free_beside({0, 0}).empty());
	const Field& l_field = l_environment.create_space<Field>(3, 3);
	const cam::Cells l_corner = l_field.beside({0, 0}, [](const cam::Cell p_cell) { return p_cell.m_x == 0; });
	CHECK_FALSE(l_corner.empty());
	CHECK(*l_corner.begin() == cam::Cell{0, 1});
	CHECK(std::distance(l_corner.begin(), l_corner.end()) == static_cast<std::ptrdiff_t>(l_corner.size()));
}
