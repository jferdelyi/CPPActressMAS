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

// Prey and predators on a grid, one agent each. Agents are born and die while the simulation runs: a prey that lived
// long enough has a young beside it; a predator eats the prey beside it, and starves without one.
// The environment holds the grid, which gives a cell to one agent only, and counts both populations at the end of each
// turn.

#pragma once

#include <cstdint>
#include <vector>

#include <CPPActressMAS/Grid.h>

namespace wild {

	// What an animal shows
	enum class Kind : std::uint8_t { Prey, Predator };

	using Field = cam::Grid<Kind>;

	constexpr int c_prey_breeds_after = 3;      // turns
	constexpr int c_predator_breeds_after = 8;  // turns
	constexpr int c_predator_starves_after = 3;  // turns without a prey

	class Animal : public cam::Situated<Field> {
		private:
			int m_age = 0;  // turns since its birth, or since its last young

		protected:
			using Situated::Situated;

			//! [walk]
			// Goes to a free cell beside, drawn at random, if there is one
			void walk() {
				if (const auto l_cell = random().pick(space().free_beside(here()))) {
					move_to(*l_cell);
				}
			}
			//! [walk]

			//! [birth]
			// Once old enough, has a young in a free cell beside; the young acts from the next turn
			template<class T> void breed(const int p_after) {
				if (++m_age < p_after) {
					return;
				}
				if (const auto l_cell = random().pick(space().free_beside(here())); l_cell && space().add<T>(*l_cell)) {
					m_age = 0;
				}
			}
			//! [birth]
	};

	class Prey final : public Animal {
		public:
			Prey() : Animal("prey", Kind::Prey) {}

			void default_action() override {
				walk();
				breed<Prey>(c_prey_breeds_after);
			}
	};

	class Predator final : public Animal {
		private:
			int m_hunger = 0;  // turns since its last prey

			//! [eat]
			// Takes the cell of a prey beside it: the prey is removed, it does not act any more
			bool eat() {
				const cam::Cells l_prey = space().beside(here(), [this](const cam::Cell p_cell) {
					const Kind* const l_kind = space().view(p_cell);
					return l_kind && *l_kind == Kind::Prey;
				});
				const auto l_cell = random().pick(l_prey);
				return l_cell && take_over(*l_cell);
			}
			//! [eat]

		public:
			Predator() : Animal("predator", Kind::Predator) {}

			void default_action() override {
				if (eat()) {
					m_hunger = 0;
				} else if (++m_hunger == c_predator_starves_after) {
					stop();
					return;
				} else {
					walk();
				}
				breed<Predator>(c_predator_breeds_after);
			}
	};

	struct Population {
			int m_prey = 0;
			int m_predators = 0;
	};

	// One per turn
	using Populations = std::vector<Population>;

	class World : public cam::Environment {
		private:
			Field& m_field;

			// In a cell drawn at random among the free ones
			template<class T> void settle(const int p_count) {
				for (int i = 0; i < p_count;) {
					const int l_x = random().below(m_field.width());
					i += m_field.add<T>({l_x, random().below(m_field.height())}) ? 1 : 0;
				}
			}

		public:
			World(const int p_size, const cam::EnvironmentConfig& p_config) :
					Environment(p_config),
					m_field(create_space<Field>(p_size, p_size)) {
				share(Populations());
			}

			// The prey and the predators of the start
			void populate(const int p_prey, const int p_predators) {
				settle<Prey>(p_prey);
				settle<Predator>(p_predators);
			}

			//! [count]
			// Called by the environment at the end of each turn
			void turn_finished(int) override {
				const int l_prey = m_field.count([](const Kind p_kind) { return p_kind == Kind::Prey; });
				change<Populations>(
					[&](Populations& p_populations) { p_populations.push_back({l_prey, m_field.size() - l_prey}); });
			}
			//! [count]
	};

}  // namespace wild
