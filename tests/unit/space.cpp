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

// What every space does (Space.h), whatever its geometry: the same tests for a grid, a plane and a board of hexagons
// (space_kinds.hpp), against a model that keeps a list of the agents and reads it whole. Then what a map must be, and the
// geometry of a plane (Plane.h). grid.cpp has what is of a grid alone; space_parallel.cpp the Parallel turns.

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "space_kinds.hpp"

namespace {

	using cam::Mode;
	using kinds::Badge;
	using kinds::draw;
	using kinds::Engine;
	using kinds::Walker;

	// The agents of a space in a list: what it should say, without a box
	template<typename Kind> struct Model {
		using Place = typename Kind::Space::Place;
		const Kind& m_kind;
		std::map<int, Place> m_places{};

		bool is_free(const Place& p_place) const {
			return m_kind.holds(p_place) &&
				   (!Kind::Space::Map::ONE_EACH ||
					std::ranges::none_of(m_places, [&](const auto& p_agent) { return p_agent.second == p_place; }));
		}
		std::multiset<int> look(const Place& p_place, const typename Kind::Space::Distance& p_distance,
								const int p_viewer = -1) const {
			std::multiset<int> l_numbers;
			for (const auto& [l_number, l_place]: m_places) {
				if (l_number != p_viewer && m_kind.holds(p_place) &&
					m_kind.sees(m_kind.kept(p_place), l_place, p_distance)) {
					l_numbers.insert(l_number);
				}
			}
			return l_numbers;
		}
	};

	template<typename Seen> std::multiset<int> numbers(const Seen& p_seen) {
		std::multiset<int> l_numbers;
		for (const auto& l_seen: p_seen) {
			l_numbers.insert(l_seen.m_view.m_number);
		}
		return l_numbers;
	}

}  // namespace

TEST_CASE_TEMPLATE("a space says the same as a list of its agents", Kind, kinds::Cells, kinds::Hexagons, kinds::Walled,
				   kinds::Joined) {
	using Space = typename Kind::Space;
	for (unsigned int l_seed = 1; l_seed <= 400; l_seed++) {
		CAPTURE(Kind::NAME);
		CAPTURE(l_seed);
		Engine l_engine(l_seed);
		const Kind l_kind(l_engine);
		cam::Environment l_environment(
			{.m_turns = 6, .m_mode = l_seed % 2 == 0 ? Mode::Sequential : Mode::SequentialRandom, .m_seed = l_seed});
		Space& l_space = l_kind.create(l_environment);
		Model<Kind> l_model{l_kind};
		int l_added = 0;
		std::vector<std::string> l_wrong;  // no check in an agent
		const auto l_expect = [&](const bool p_is_right, const char* p_what) {
			if (!p_is_right) {
				l_wrong.emplace_back(p_what);
			}
		};

		typename Walker<Space>::Act l_act;
		const auto l_add = [&] {
			const auto l_place = l_kind.place(l_engine);
			const bool l_is_free = l_model.is_free(l_place);
			l_expect(l_space.is_free(l_place) == l_is_free, "is_free");
			l_expect(l_space.template add<Walker<Space>>(l_place, l_added, l_act).has_value() == l_is_free, "add");
			if (l_is_free) {
				l_model.m_places[l_added] = l_kind.kept(l_place);
			}
			l_added++;
		};
		const auto l_read = [&] {
			const auto l_place = l_kind.place(l_engine);
			const auto l_distance = l_kind.distance(l_engine);
			l_expect(l_space.holds(l_place) == l_kind.holds(l_place), "holds");
			l_expect(numbers(l_space.look(l_place, l_distance)) == l_model.look(l_place, l_distance), "look");
			l_expect(l_space.size() == static_cast<int>(l_model.m_places.size()), "size");
			const Badge* const l_badge = l_space.view(l_place);
			const bool l_is_there = std::ranges::any_of(l_model.m_places, [&](const auto& p_agent) {
				return l_kind.holds(l_place) && p_agent.second == l_kind.kept(l_place);
			});
			l_expect((l_badge != nullptr) == l_is_there, "view");
			l_expect(!l_badge || l_model.m_places[l_badge->m_number] == l_kind.kept(l_place), "the agent of view");
		};
		l_act = [&](Walker<Space>& p_walker) {
			const int l_number = p_walker.m_number;
			const auto l_distance = l_kind.distance(l_engine);
			l_expect(p_walker.here() == l_model.m_places[l_number], "here");
			l_expect(numbers(p_walker.look(l_distance)) == l_model.look(p_walker.here(), l_distance, l_number),
					 "look of an agent");
			const auto l_place = l_kind.place(l_engine);
			switch (draw(l_engine, 0, 7)) {
				case 0:
					l_model.m_places.erase(l_number);
					p_walker.stop();
					break;
				case 1: l_add(); break;
				case 2: {
					std::set<int> l_there;
					for (const auto& [l_other, l_at]: l_model.m_places) {
						if (l_other != l_number && l_kind.holds(l_place) && l_at == l_kind.kept(l_place)) {
							l_there.insert(l_other);
						}
					}
					const bool l_took = p_walker.take_over(l_place);
					l_expect(l_took == !l_there.empty(), "take_over");
					if (l_took) {
						std::erase_if(l_there, [&](const int p_other) {
							return numbers(l_space.look(l_place, 50)).contains(p_other);
						});
						l_expect(l_there.size() == 1, "one agent taken over");
						if (!l_there.empty()) {
							l_model.m_places.erase(*l_there.begin());
						}
						l_model.m_places[l_number] = l_kind.kept(l_place);
					}
					break;
				}
				default: {
					const bool l_may =
						l_model.is_free(l_place) || (l_kind.holds(l_place) && l_place == l_model.m_places[l_number]);
					l_expect(p_walker.move_to(l_place) == l_may, "move_to");
					if (l_may) {
						l_model.m_places[l_number] = l_kind.kept(l_place);
					}
				}
			}
			l_read();
		};

		for (int i = draw(l_engine, 0, 30); i > 0; i--) {
			l_add();
			l_read();
		}
		l_environment.start();
		for (int i = 0; i < 10; i++) {
			l_read();
		}
		const auto l_picture = l_space.picture();
		l_expect(l_picture->m_agents.size() == l_model.m_places.size(), "picture");
		for (const auto& l_agent: l_picture->m_agents) {
			l_expect(l_agent.m_place == l_model.m_places[l_agent.m_view.m_number], "a place of the picture");
		}
		const std::string l_first = l_wrong.empty() ? "" : l_wrong.front();
		REQUIRE(l_first == "");
	}
}

TEST_CASE_TEMPLATE("the agents of a box are seen from the last one added to the first, wherever they come from", Kind,
				   kinds::Walled, kinds::Joined) {
	using Space = typename Kind::Space;
	cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
	Space& l_plane = l_environment.create_space<Space>(10.0, 10.0, 5.0);
	std::vector<cam::Point> l_starts{{1.0, 1.0}, {8.0, 8.0}, {2.0, 2.0}, {8.0, 1.0}};
	for (int i = 0; i < 4; i++) {
		l_plane.template add<Walker<Space>>(l_starts[static_cast<std::size_t>(i)], i,
											[](Walker<Space>& p_walker) { p_walker.move_to({3.0, 3.0}); });
	}
	l_environment.start();
	std::vector<int> l_numbers;
	for (const auto& l_seen: l_plane.look({3.0, 3.0}, 0.0)) {
		l_numbers.push_back(l_seen.m_view.m_number);
	}
	CHECK(l_numbers == std::vector<int>{3, 2, 1, 0});
}

namespace {

	// A line of seats, whose places have no JSON, or one that is no object
	template<typename Seat> struct Line {
		using Place = Seat;
		using Distance = int;
		static constexpr bool ONE_EACH = true;
		int m_seats = 4;
		[[nodiscard]] std::size_t boxes() const { return static_cast<std::size_t>(m_seats); }
		[[nodiscard]] std::size_t box(const Seat p_seat) const { return static_cast<std::size_t>(p_seat); }
		[[nodiscard]] std::optional<Seat> accept(const Seat p_seat) const {
			return static_cast<int>(p_seat) < 0 || static_cast<int>(p_seat) >= m_seats ? std::nullopt
																					   : std::optional(p_seat);
		}
		[[nodiscard]] std::vector<std::size_t> around(const Seat p_seat, int) const {
			std::vector<std::size_t> l_boxes;  // a list made for the call, and an empty box first
			for (std::size_t i = boxes(); i > 0; i--) {
				l_boxes.push_back(i - 1);
			}
			(void) p_seat;
			return l_boxes;
		}
		[[nodiscard]] bool reaches(const Seat p_from, const Seat p_to, const int p_distance) const {
			return std::abs(static_cast<int>(p_from) - static_cast<int>(p_to)) <= p_distance;
		}
	};

	struct Unknown {
		int m_at = 0;
		explicit operator int() const { return m_at; }
		explicit operator std::size_t() const { return static_cast<std::size_t>(m_at); }
		bool operator==(const Unknown&) const = default;
	};

	// Without reaches()
	struct Incomplete {
		using Place = int;
		using Distance = int;
		static constexpr bool ONE_EACH = true;
		[[nodiscard]] std::size_t boxes() const { return 1; }
		[[nodiscard]] std::size_t box(int) const { return 0; }
		[[nodiscard]] std::optional<int> accept(const int p_place) const { return p_place; }
		[[nodiscard]] std::vector<std::size_t> around(int, int) const { return {0}; }
	};

	static_assert(cam::ConceptMap<cam::GridMap>);
	static_assert(cam::ConceptMap<cam::PlaneMap>);
	static_assert(cam::ConceptMap<usages::HexMap>);
	static_assert(cam::ConceptMap<Line<int>>);
	static_assert(cam::ConceptMap<Line<Unknown>>);
	static_assert(!cam::ConceptMap<Incomplete>);

	template<typename Space>
	concept MayAllowMany = requires(Space& p_space) { p_space.allow_many({}); };
	static_assert(MayAllowMany<cam::Grid<Badge>>);
	static_assert(!MayAllowMany<cam::Plane<Badge>>);  // it always does

}  // namespace

TEST_CASE("a ground, a box for several agents and a list of boxes made for each look: a map needs nothing more") {
	using Bench = cam::Space<Badge, Line<int>, double>;
	cam::Environment l_environment({.m_mode = Mode::Sequential});
	Bench& l_bench = l_environment.create_space<Bench>(Line<int>{5}, 0.5);
	CHECK(l_bench.map().m_seats == 5);
	CHECK(l_bench.add<Walker<Bench>>(3, 1));
	CHECK_FALSE(l_bench.add<Walker<Bench>>(3, 2));
	l_bench.allow_many(3);
	CHECK(l_bench.add<Walker<Bench>>(3, 2));
	CHECK(numbers(l_bench.look(1, 2)) == std::multiset<int>{1, 2});
	CHECK(numbers(l_bench.look(1, 1)).empty());
	CHECK(numbers(l_bench.look(7, 9)).empty());
	l_bench.change_ground(2, [](double& p_paint) { p_paint = 2.0; });
	CHECK(l_bench.ground(2) == doctest::Approx(2.0));
	CHECK(l_bench.ground(1) == doctest::Approx(0.5));
	CHECK(l_bench.picture()->ground(2) == doctest::Approx(2.0));
	CHECK_THROWS_WITH_AS((void) l_bench.ground(5), "there is no such place in this space: 5", std::out_of_range);
	CHECK_THROWS_AS(l_bench.allow_many(-1), std::out_of_range);
	CHECK_THROWS_AS((void) l_bench.picture()->ground(5), std::out_of_range);
}

TEST_CASE("a space without a box is refused, and one agent is made for one type of space") {
	using Bench = cam::Space<Badge, Line<int>>;
	using Cells = cam::Space<Badge, cam::GridMap>;
	cam::Environment l_environment;
	CHECK_THROWS_AS(l_environment.create_space<Bench>(Line<int>{0}), std::invalid_argument);
	Cells& l_cells = l_environment.create_space<Cells>(cam::GridMap(2, 2));
	CHECK_THROWS_AS(l_cells.add<Walker<cam::Grid<Badge>>>({0, 0}, 1), std::logic_error);
	CHECK(l_cells.add<Walker<Cells>>({0, 0}, 1));
	CHECK(l_environment.agents_count() == 1);
}

TEST_CASE("the edges of a plane") {
	const double l_nan = std::numeric_limits<double>::quiet_NaN();
	const double l_infinity = std::numeric_limits<double>::infinity();
	const cam::PlaneMap l_walls(10.0, 4.0, 1.0, cam::Edges::Walls);
	const cam::PlaneMap l_joined(10.0, 4.0, 1.0, cam::Edges::Joined);
	CHECK(l_walls.accept({10.0, 4.0}) == cam::Point{10.0, 4.0});  // against the walls
	CHECK_FALSE(l_walls.accept({10.5, 1.0}));
	CHECK_FALSE(l_walls.accept({1.0, -0.5}));
	CHECK(l_walls.offset({1.0, 1.0}, {9.0, 1.0}) == cam::Point{8.0, 0.0});
	CHECK(l_joined.accept({10.0, 4.0}) == cam::Point{0.0, 0.0});
	CHECK(l_joined.accept({-23.0, 9.0}) == cam::Point{7.0, 1.0});
	CHECK(l_joined.offset({1.0, 0.5}, {9.0, 3.5}) == cam::Point{-2.0, -1.0});
	CHECK(l_joined.offset({9.0, 3.5}, {1.0, 0.5}) == cam::Point{2.0, 1.0});
	const auto l_near_zero = l_joined.accept({-1e-300, -1e-300});  // rounded to the side, it is at 0
	REQUIRE(l_near_zero);
	CHECK(*l_near_zero == cam::Point{0.0, 0.0});
	for (const cam::PlaneMap& l_map: {l_walls, l_joined}) {
		for (const double l_wrong: {l_nan, l_infinity, -l_infinity}) {
			CHECK_FALSE(l_map.accept({l_wrong, 1.0}));
			CHECK_FALSE(l_map.accept({1.0, l_wrong}));
		}
	}
	for (const double l_wrong: {0.0, -1.0, l_nan, l_infinity}) {
		CHECK_THROWS_AS(cam::PlaneMap(l_wrong, 1.0, 1.0, cam::Edges::Walls), std::invalid_argument);
		CHECK_THROWS_AS(cam::PlaneMap(1.0, l_wrong, 1.0, cam::Edges::Walls), std::invalid_argument);
		CHECK_THROWS_AS(cam::PlaneMap(1.0, 1.0, l_wrong, cam::Edges::Joined), std::invalid_argument);
	}
}

TEST_CASE("a look in a plane reads each box once, and every box that it may touch") {
	Engine l_engine(7);
	const auto l_unit = [](Engine& p_engine) { return static_cast<double>(p_engine()) / 4294967296.0; };
	for (int l_draw = 0; l_draw < 20000; l_draw++) {
		CAPTURE(l_draw);
		const double l_width = 0.1 + 50.0 * l_unit(l_engine);
		const double l_height = 0.1 + 50.0 * l_unit(l_engine);
		const auto l_edges = l_draw % 2 == 0 ? cam::Edges::Walls : cam::Edges::Joined;
		const cam::PlaneMap l_map(l_width, l_height, 0.05 + 10.0 * l_unit(l_engine), l_edges);
		const cam::Point l_from{l_width * l_unit(l_engine), l_height * l_unit(l_engine)};
		const cam::Point l_to{l_width * l_unit(l_engine), l_height * l_unit(l_engine)};
		// The other one is right on the circle, or anywhere
		const cam::Point l_way = l_map.offset(l_from, l_to);
		const double l_distance = l_draw % 4 < 2 ? std::hypot(l_way.m_x, l_way.m_y) : 20.0 * l_unit(l_engine);
		std::vector<std::size_t> l_boxes;
		for (const std::size_t l_box: l_map.around(l_from, l_distance)) {
			l_boxes.push_back(l_box);
		}
		const std::set<std::size_t> l_once(l_boxes.begin(), l_boxes.end());
		REQUIRE(l_once.size() == l_boxes.size());
		REQUIRE(*l_once.rbegin() < l_map.boxes());
		REQUIRE(l_once.contains(l_map.box(l_from)));
		if (l_map.reaches(l_from, l_to, l_distance)) {
			REQUIRE(l_once.contains(l_map.box(l_to)));
		}
	}
	const cam::PlaneMap l_vast(1e9, 1e9, 1e-3, cam::Edges::Joined);  // no memory for boxes that small
	CHECK(l_vast.boxes() < 10'000'000);
}

TEST_CASE("a plane tells its sides, and the shortest way between two points") {
	cam::Environment l_environment;
	const auto& l_plane = l_environment.create_space<cam::Plane<Badge>>(10.0, 4.0, 1.5, cam::Edges::Joined);
	CHECK(l_plane.width() == 10.0);
	CHECK(l_plane.height() == 4.0);
	CHECK(l_plane.map().width() == 10.0);
	CHECK(l_plane.map().height() == 4.0);
	CHECK(l_plane.offset({1.0, 0.5}, {8.0, 0.5}) == cam::Point{-3.0, 0.0});  // across the edge
	CHECK(l_plane.offset({1.0, 0.5}, {5.0, 3.5}) == cam::Point{4.0, -1.0});
	CHECK(l_plane.distance({1.0, 0.5}, {8.0, 0.5}) == 3.0);
	CHECK(l_plane.distance({0.0, 0.0}, {3.0, 0.0}) == 3.0);
	struct Walled {
		int m_number = 0;
	};
	const auto& l_walled = l_environment.create_space<cam::Plane<Walled>>(10.0, 8.0, 1.5);
	CHECK(l_walled.offset({1.0, 0.5}, {8.0, 0.5}) == cam::Point{7.0, 0.0});
	CHECK(l_walled.distance({1.0, 1.0}, {4.0, 5.0}) == 5.0);
}

TEST_CASE("a row of a map is what separates a box from the one below") {
	const cam::PlaneMap l_plane(9.0, 6.0, 1.5, cam::Edges::Walls);
	CHECK(l_plane.box({4.0, 5.0}) == l_plane.box({4.0, 3.5}) + l_plane.row());
	const cam::GridMap l_grid(7, 3);
	CHECK(l_grid.width() == 7);
	CHECK(l_grid.height() == 3);
	CHECK(l_grid.box({2, 2}) == l_grid.box({2, 1}) + l_grid.row());
}
