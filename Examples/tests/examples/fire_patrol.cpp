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

// The patrol of the example 16-fire-patrol, without its window: the fires it puts out, the plan it makes, and the fires
// lit from outside.

#include <doctest/doctest.h>

#include <chrono>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <FirePatrol.hpp>

namespace {

	// The fires left after some turns, where the patrol went and what it did
	struct Outcome {
			std::set<int> m_fires;
			std::vector<int> m_places;  // one after the other, each time it moved
			std::vector<std::string> m_actions;
			fire::Mind m_mind;
	};

	// Follows the patrol at the end of each turn
	class WatchedEnvironment final : public cam::Environment {
		public:
			std::vector<int> m_places = {0};
			std::vector<std::string> m_actions;
			fire::Mind m_mind;

			using Environment::Environment;

			void turn_finished(int) override {
				const auto& l_terrain = space<fire::Terrain>();
				for (const auto& l_seen: l_terrain.look({0, 0}, l_terrain.width())) {
					const int l_from = m_places.back();
					const int l_to = l_seen.m_cell.m_x;
					if (l_to != l_from) {
						m_places.push_back(l_to);
						m_actions.push_back(l_to > l_from ? "right" : "left");
					} else if (l_seen.m_view.m_has_water != m_mind.m_has_water) {
						m_actions.push_back(m_mind.m_has_water ? "pour" : "fill");
					}
					m_mind = l_seen.m_view;
				}
			}
	};

	Outcome patrol(const int p_size, const std::set<int>& p_fires, const int p_turns) {
		WatchedEnvironment l_environment({.m_turns = p_turns});
		const fire::Terrain& l_terrain = fire::populate(l_environment, p_size, p_fires);
		l_environment.start();
		Outcome l_outcome{{}, l_environment.m_places, l_environment.m_actions, l_environment.m_mind};
		for (int i = 0; i < p_size; i++) {
			if (l_terrain.ground({i, 0}) == fire::Ground::Fire) {
				l_outcome.m_fires.insert(i);
			}
		}
		return l_outcome;
	}

}  // namespace

TEST_CASE("the patrol puts out the fires, wherever they are") {
	CHECK(patrol(15, {4}, 100).m_fires.empty());
	CHECK(patrol(15, {3, 4}, 100).m_fires.empty());  // side by side: the second one is still in sight
	CHECK(patrol(15, {14}, 100).m_fires.empty());  // the right end
	CHECK(patrol(15, {1}, 100).m_fires.empty());  // beside the water
	CHECK(patrol(15, {2, 7, 8, 14}, 200).m_fires.empty());
}

TEST_CASE("without a fire, the patrol walks from one end to the other, and back") {
	Outcome l_outcome = patrol(4, {}, 50);
	REQUIRE(l_outcome.m_places.size() > 8);
	l_outcome.m_places.resize(8);
	CHECK(l_outcome.m_places == std::vector<int>{0, 1, 2, 3, 2, 1, 0, 1});
}

TEST_CASE("a fire in sight changes the intention: water first, then the fire, then the patrol again") {
	// The setup, then ten actions: it sees the fire of 3 from 2, and goes back to the water
	const Outcome l_outcome = patrol(6, {3}, 11);
	CHECK(l_outcome.m_actions == std::vector<std::string>{"right", "right", "left", "left", "fill", "right", "right",
														  "right", "pour", "right"});
	CHECK(l_outcome.m_mind.m_intention == "patrol");
	CHECK(l_outcome.m_mind.m_fires.empty());
}

TEST_CASE("a fire is lit from outside, on grass only") {
	cam::Environment l_environment;
	auto& l_terrain = l_environment.create_space<fire::Terrain>(6, 1);  // without a patrol
	l_terrain.change_ground({0, 0}, [](fire::Ground& p_ground) { p_ground = fire::Ground::Water; });
	l_environment.add<fire::Weather>();
	std::vector<bool> l_lit;
	{
		const cam::Run l_simulation = l_environment.start_in_background();
		for (const int l_place: {3, 3, 0, 6, -1}) {  // grass, the same on fire, the water, beyond both ends
			auto l_reply = l_environment
							   .ask_by_name("weather", std::make_shared<const cam::json>(cam::json{{"light", l_place}}),
											std::chrono::seconds(20))
							   .get();
			l_lit.push_back(l_reply && l_reply.value()->as_json()["lit"].get<bool>());
		}
	}
	CHECK(l_lit == std::vector<bool>{true, false, false, false, false});
	CHECK(l_terrain.ground({3, 0}) == fire::Ground::Fire);
}
