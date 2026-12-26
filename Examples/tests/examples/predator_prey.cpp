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

// The world of the example 14-predator-prey, without its window: who eats, who starves, where the young are born, and
// a grid that always holds the agents of the environment, no more, no less.

#include <doctest/doctest.h>

#include <vector>

#include <PredatorPrey.hpp>

namespace {

	cam::EnvironmentConfig config(const int p_turns, const unsigned int p_seed = 1) {
		return {.m_turns = p_turns, .m_mode = cam::EnvironmentMasMode::SequentialRandom, .m_seed = p_seed};
	}

	// Notes, at the end of each turn, how many cells are taken and how many agents live
	class WatchedWorld final : public wild::World {
		public:
			using World::World;
			std::vector<int> m_taken;
			std::vector<int> m_alive;

			void turn_finished(const int p_turn) override {
				World::turn_finished(p_turn);
				const wild::Field& l_field = space<wild::Field>();
				int l_taken = 0;
				for (int i = 0; i < l_field.width() * l_field.height(); i++) {
					l_taken += l_field.view({i % l_field.width(), i / l_field.width()}) ? 1 : 0;
				}
				m_taken.push_back(l_taken);
				m_alive.push_back(static_cast<int>(agents_count()));
			}
	};

	wild::Populations populations(const wild::World& p_world) {
		return p_world.shared<wild::Populations>();
	}
	int prey(const wild::World& p_world) {
		return populations(p_world).back().m_prey;
	}
	int predators(const wild::World& p_world) {
		return populations(p_world).back().m_predators;
	}

} // namespace

TEST_CASE("a predator eats one prey beside it, which does not act any more") {
	// A full grid of 2 by 2: until the predator eats, nobody can walk away
	wild::World l_world(2, config(2));
	auto& l_field = l_world.space<wild::Field>();
	l_field.add<wild::Predator>({0, 0});
	for (const cam::Cell l_cell: {cam::Cell{1, 0}, cam::Cell{0, 1}, cam::Cell{1, 1}}) {
		l_field.add<wild::Prey>(l_cell);
	}
	l_world.start();
	CHECK(populations(l_world).front().m_prey == 3);
	CHECK(prey(l_world) == 2);
	CHECK(predators(l_world) == 1);
	const wild::Kind* const l_there = l_field.view({0, 0});
	CHECK((!l_there || *l_there == wild::Kind::Prey));  // it took the cell of the prey
	CHECK(l_world.agents_count() == 3);
}

TEST_CASE("a predator without a prey starves after three turns") {
	wild::World l_world(5, config(20));
	l_world.space<wild::Field>().add<wild::Predator>({2, 2});
	l_world.start();
	const wild::Populations l_populations = populations(l_world);
	REQUIRE(l_populations.size() == 4);  // its setup, two hungry turns, its last one; then the world is empty and ends
	CHECK(l_populations[2].m_predators == 1);
	CHECK(l_populations[3].m_predators == 0);
	CHECK(l_world.agents_count() == 0);
}

TEST_CASE("a prey has a young every three turns, as long as a cell beside it is empty") {
	wild::World l_alone(5, config(7));
	l_alone.space<wild::Field>().add<wild::Prey>({2, 2});
	l_alone.start();
	std::vector<int> l_prey;
	for (const wild::Population& l_population: populations(l_alone)) {
		l_prey.push_back(l_population.m_prey);
	}
	// The young of turn 3 is set up at turn 4, and is old enough one turn after its parent has its second one
	CHECK(l_prey == std::vector<int>{1, 1, 1, 2, 2, 2, 3});

	wild::World l_full(2, config(50));  // four cells: it fills them, then nobody is born
	l_full.space<wild::Field>().add<wild::Prey>({0, 0});
	l_full.start();
	CHECK(prey(l_full) == 4);
	CHECK(l_full.agents_count() == 4);
}

TEST_CASE("the grid holds the living agents, at each turn of a whole world") {
	for (const unsigned int l_seed: {1u, 2u, 3u}) {
		CAPTURE(l_seed);
		WatchedWorld l_world(20, config(150, l_seed));
		l_world.populate(100, 10);
		l_world.start();
		CHECK(l_world.m_taken == l_world.m_alive);
		CHECK(l_world.m_alive.front() == 110);
	}
}
