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

// The explorers of the example 15-explorers, without their window: every sample reaches the base, nobody shares a cell
// away from it, and the rules of an explorer win in their order.

#include <doctest/doctest.h>

#include <map>
#include <string>
#include <utility>

#include <Explorers.hpp>

namespace {

	constexpr int c_turns = 20000;  // far more than they need

	// Looks at the map at the end of each turn
	class WatchedPlanet final : public mars::Planet {
		public:
			int m_turns = 0;
			int m_shared = 0;  // times two explorers were on one cell away from the base
			int m_lost = 0;  // times the samples on the ground, the returned ones among them, and the carried ones did
			// not add up

			explicit WatchedPlanet(const cam::EnvironmentMasMode p_mode) :
					Planet(11, 10, 5, {.m_turns = c_turns, .m_mode = p_mode, .m_seed = 1}) {}

			void turn_finished(const int p_turn) override {
				m_turns++;
				const mars::Map& l_map = space<mars::Map>();
				int l_samples = l_map.count([](const mars::Rover& p_rover) { return p_rover.m_carrying; });
				for (int i = 0; i < l_map.width() * l_map.height(); i++) {
					l_samples += l_map.ground({i % l_map.width(), i / l_map.width()}).m_samples;
				}
				m_lost += l_samples != 10 ? 1 : 0;
				std::map<cam::Cell, int> l_there;
				for (const auto& l_seen: l_map.look({0, 0}, l_map.width())) {
					if (l_seen.m_cell != shared<mars::Base>().m_cell && ++l_there[l_seen.m_cell] > 1) {
						m_shared++;
					}
				}
				Planet::turn_finished(p_turn);
			}
	};

	// A map of 11 by 11 with its base in 5, 5, to put one explorer in a situation
	struct Scene {
			cam::Environment m_environment{{.m_turns = 2, .m_seed = 1}};  // its setup, then one action
			mars::Map& m_map = m_environment.create_space<mars::Map>(11, 11);

			Scene() {
				m_environment.share(mars::Base{{5, 5}});
				m_map.share({5, 5});
			}
			void put_sample(const cam::Cell p_cell) {
				m_map.change_ground(p_cell, [](mars::Soil& p_soil) { p_soil.m_samples++; });
			}
			// Where the explorer is after one action, and whether it carries a sample
			std::pair<cam::Cell, bool> act(const cam::Cell p_from, const bool p_carrying) {
				const auto l_id = m_map.add<mars::Explorer>(p_from, "explorer", p_carrying);
				m_environment.start();
				for (const auto& l_seen: m_map.look(p_from, 11)) {
					if (l_seen.m_id == *l_id) {
						return {l_seen.m_cell, l_seen.m_view.m_carrying};
					}
				}
				return {{-1, -1}, false};
			}
	};

}  // namespace

TEST_CASE("every sample reaches the base, whatever the order of the agents of a turn") {
	for (const auto l_mode: {cam::EnvironmentMasMode::Parallel, cam::EnvironmentMasMode::Sequential,
							 cam::EnvironmentMasMode::SequentialRandom}) {
		CAPTURE(static_cast<int>(l_mode));
		WatchedPlanet l_planet(l_mode);
		l_planet.start();
		CHECK(l_planet.space<mars::Map>().ground({5, 5}).m_samples == 10);
		CHECK(l_planet.m_turns < c_turns);  // the planet ended it
		CHECK(l_planet.m_shared == 0);
		CHECK(l_planet.m_lost == 0);
	}
}

TEST_CASE("the first rule that fits wins") {
	using Result = std::pair<cam::Cell, bool>;
	SUBCASE("an obstacle on the way home, on a sample: it changes direction") {
		Scene l_scene;
		l_scene.put_sample({2, 4});
		l_scene.m_map.add<mars::Explorer>({3, 4}, "obstacle");
		const auto [l_cell, l_carrying] = l_scene.act({2, 4}, true);
		CHECK(l_carrying);
		CHECK(l_cell != cam::Cell{2, 4});
		CHECK(l_cell != cam::Cell{3, 4});
	}
	SUBCASE("at the base with a sample: it drops it, and takes none of those that are there") {
		Scene l_scene;
		l_scene.put_sample({5, 5});
		CHECK(l_scene.act({5, 5}, true) == Result{{5, 5}, false});
		CHECK(l_scene.m_map.ground({5, 5}).m_samples == 2);
	}
	SUBCASE("away with a sample, on another one: it goes home, along the longer way") {
		Scene l_scene;
		l_scene.put_sample({2, 4});
		CHECK(l_scene.act({2, 4}, true) == Result{{3, 4}, true});
		CHECK(l_scene.m_map.ground({2, 4}).m_samples == 1);
	}
	SUBCASE("the same, from the other side") {
		Scene l_scene;
		CHECK(l_scene.act({6, 9}, true) == Result{{6, 8}, true});
	}
	SUBCASE("on a sample: it takes it") {
		Scene l_scene;
		l_scene.put_sample({2, 4});
		CHECK(l_scene.act({2, 4}, false) == Result{{2, 4}, true});
		CHECK(l_scene.m_map.ground({2, 4}).m_samples == 0);
	}
	SUBCASE("nothing, or the samples of the base: it wanders") {
		for (const cam::Cell l_from: {cam::Cell{2, 4}, cam::Cell{5, 5}}) {
			Scene l_scene;
			l_scene.put_sample({5, 5});
			const auto [l_cell, l_carrying] = l_scene.act(l_from, false);
			CHECK_FALSE(l_carrying);
			CHECK(l_cell != l_from);
			CHECK(l_scene.m_map.ground({5, 5}).m_samples == 1);
		}
	}
}
