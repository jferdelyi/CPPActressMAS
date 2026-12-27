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

// Every space in a Parallel turn (Space.h), whatever its geometry: the same tests for a grid, a plane and a board of
// hexagons (space_kinds.hpp). Each agent sees what was there when the turn began, in an order that does not depend on the
// threads; a box that holds one agent has one winner. The agents run on several threads.

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "space_kinds.hpp"

namespace {

	using kinds::draw;
	using kinds::Engine;
	using kinds::Walker;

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

}  // namespace

TEST_CASE_TEMPLATE("in a Parallel turn, each agent sees those that were there at its beginning, in the same order",
				   Kind, kinds::Cells, kinds::Hexagons, kinds::Walled, kinds::Joined) {
	using Space = typename Kind::Space;
	using Place = typename Space::Place;
	constexpr int AGENTS = 60;
	constexpr int TURNS = 12;
	for (unsigned int l_seed = 1; l_seed <= 60; l_seed++) {
		CAPTURE(Kind::NAME);
		CAPTURE(l_seed);
		Engine l_engine(l_seed);
		const Kind l_kind(l_engine);
		Hooked l_environment({.m_turns = TURNS});
		Space& l_space = l_kind.create(l_environment);

		// What each agent knows of itself, in a slot of its own; a birth has the slot of its parent plus AGENTS
		struct Slot {
			Place m_place{};
			bool m_is_there = false;
			std::string m_wrong;
			Engine m_engine;
		};
		std::vector<Slot> l_slots(2 * AGENTS);
		for (std::size_t i = 0; i < l_slots.size(); i++) {
			l_slots[i].m_engine.seed(l_seed * 1000 + static_cast<unsigned int>(i));
		}
		std::vector<Place> l_places(l_slots.size());  // when the turn began
		std::size_t l_shown = 0;
		const auto l_remember = [&] {
			std::ranges::transform(l_slots, l_places.begin(), &Slot::m_place);
			l_shown = 0;
			for (const auto& l_seen: l_environment.template look<kinds::Badge>()) {
				(void) l_seen;
				l_shown++;
			}
		};

		typename Walker<Space>::Act l_act = [&](Walker<Space>& p_walker) {
			const int l_number = p_walker.m_number;
			Slot& l_slot = l_slots[static_cast<std::size_t>(l_number)];
			{
				// The agents when the turn began, in the order of their insertion, which look<View>() gives
				std::vector<std::pair<int, Place>> l_before;
				for (const auto& l_seen: p_walker.all()) {
					l_before.emplace_back(l_seen.m_view.m_number,
										  l_places[static_cast<std::size_t>(l_seen.m_view.m_number)]);
				}
				const auto l_distance = l_kind.distance(l_slot.m_engine);
				// Box after box, and in each one from the last agent added to the first
				std::vector<int> l_expected;
				for (const std::size_t l_box: l_space.map().around(l_slot.m_place, l_distance)) {
					for (auto l_it = l_before.rbegin(); l_it != l_before.rend(); ++l_it) {
						if (l_it->first != l_number && l_space.map().box(l_it->second) == l_box &&
							l_kind.sees(l_slot.m_place, l_it->second, l_distance)) {
							l_expected.push_back(l_it->first);
						}
					}
				}
				std::vector<int> l_seen;
				for (const auto& l_other: p_walker.look(l_distance)) {
					l_seen.push_back(l_other.m_view.m_number);
				}
				if (l_seen != l_expected) {
					l_slot.m_wrong = "look";
				}
			}
			for (int i = draw(l_slot.m_engine, 0, 3); i > 0; i--) {  // it may change its mind
				const Place l_place = l_kind.place(l_slot.m_engine);
				const bool l_moved = p_walker.move_to(l_place);
				if (l_moved) {
					l_slot.m_place = l_kind.kept(l_place);
				}
				if (!(p_walker.here() == l_slot.m_place)) {
					l_slot.m_wrong = "here";
				}
				if (l_moved != l_kind.holds(l_place) && !(Space::Map::ONE_EACH && !l_moved)) {
					l_slot.m_wrong = "move_to";
				}
			}
			if (l_number < AGENTS && p_walker.turn() == 3) {
				const Place l_place = l_kind.place(l_slot.m_engine);
				Slot& l_child = l_slots[static_cast<std::size_t>(l_number + AGENTS)];
				if (l_space.template add<Walker<Space>>(l_place, l_number + AGENTS, l_act)) {
					l_child.m_place = l_kind.kept(l_place);
					l_child.m_is_there = true;
				}
			}
			if (draw(l_slot.m_engine, 0, 30) == 0) {
				l_slot.m_is_there = false;
				p_walker.stop();
			}
		};
		for (int i = 0; i < AGENTS; i++) {
			const Place l_place = l_kind.place(l_engine);
			if (l_space.template add<Walker<Space>>(l_place, i, l_act)) {
				l_slots[static_cast<std::size_t>(i)].m_place = l_kind.kept(l_place);
				l_slots[static_cast<std::size_t>(i)].m_is_there = true;
			}
		}
		l_remember();
		std::string l_wrong;
		l_environment.m_hook = [&] {
			l_remember();
			std::map<std::size_t, int> l_boxes;
			int l_living = 0;
			for (const Slot& l_slot: l_slots) {
				if (!l_slot.m_wrong.empty()) {
					l_wrong = l_slot.m_wrong;
				}
				if (l_slot.m_is_there) {
					l_living++;
					l_boxes[l_space.map().box(l_slot.m_place)]++;
				}
			}
			if (l_space.size() != l_living || static_cast<int>(l_shown) != l_living) {
				l_wrong = "size";
			}
			if (Space::Map::ONE_EACH &&
				std::ranges::any_of(l_boxes, [](const auto& p_box) { return p_box.second > 1; })) {
				l_wrong = "two agents in a box";
			}
		};
		l_environment.start();
		REQUIRE(l_wrong == "");
	}
}

TEST_CASE("the same flock flies the same way with any number of threads") {
	using Sky = cam::Plane<double>;
	constexpr std::size_t BIRDS = 300;
	constexpr int TURNS = 20;

	// Takes the mean speed of those around it: a sum of numbers with a point changes with their order
	struct Bird final : cam::Situated<Sky> {
		explicit Bird(const double p_speed) : Situated("bird", p_speed), m_speed(p_speed) {}
		void default_action() override {
			double l_sum = m_speed;
			int l_count = 1;
			for (const auto& l_seen: look(5.0)) {
				l_sum += l_seen.m_view;
				l_count++;
			}
			m_speed = l_sum / l_count;
			show(m_speed);
			move_to({here().m_x + m_speed, here().m_y});
		}
		double m_speed;
	};

	cam::Environment l_environment({.m_turns = TURNS + 1});  // the first turn is their setup
	Sky& l_sky = l_environment.create_space<Sky>(40.0, 40.0, 5.0, cam::Edges::Joined);
	const cam::PlaneMap l_map = l_sky.map();
	Engine l_engine(5);
	std::vector<std::pair<cam::Point, double>> l_birds;
	for (std::size_t i = 0; i < BIRDS; i++) {
		l_birds.push_back(
			{{draw(l_engine, 0, 3999) / 100.0, draw(l_engine, 0, 3999) / 100.0}, draw(l_engine, -99, 99) / 70.0});
		l_sky.add<Bird>(l_birds.back().first, l_birds.back().second);
	}
	l_environment.start();

	// The same on one thread, without a space
	for (int l_turn = 0; l_turn < TURNS; l_turn++) {
		const std::vector<std::pair<cam::Point, double>> l_before = l_birds;
		for (std::size_t i = 0; i < BIRDS; i++) {
			double l_sum = l_before[i].second;
			int l_count = 1;
			for (const std::size_t l_box: l_map.around(l_before[i].first, 5.0)) {
				for (std::size_t j = BIRDS; j-- > 0;) {
					if (j != i && l_map.box(l_before[j].first) == l_box &&
						l_map.reaches(l_before[i].first, l_before[j].first, 5.0)) {
						l_sum += l_before[j].second;
						l_count++;
					}
				}
			}
			const double l_speed = l_sum / l_count;
			l_birds[i] = {l_map.accept({l_before[i].first.m_x + l_speed, l_before[i].first.m_y}).value(), l_speed};
		}
	}
	std::size_t l_same = 0;
	for (const auto& [l_point, l_speed]: l_birds) {
		const double* const l_seen = l_sky.view(l_point);
		l_same += l_seen && *l_seen == l_speed ? 1 : 0;  // to the last bit
	}
	CHECK(l_same == BIRDS);
}
