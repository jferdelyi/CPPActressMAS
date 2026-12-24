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
// The world is the environment itself: it holds the grid, and counts both populations at the end of each turn. The
// agents of a turn act one after the other, in a random order, so that two of them never take the same cell.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace wild {

	enum class Kind : std::uint8_t { Nobody, Prey, Predator };

	constexpr int c_prey_breeds_after = 3;      // turns
	constexpr int c_predator_breeds_after = 8;  // turns
	constexpr int c_predator_starves_after = 3;  // turns without a prey

	struct Cell {
			Kind m_kind = Kind::Nobody;
			cam::AgentId m_agent;
	};

	struct Population {
			int m_prey = 0;
			int m_predators = 0;
	};

	class World : public cam::Environment {
		private:
			int m_size;
			std::mt19937 m_random;
			std::vector<Cell> m_cells;             // row after row
			std::vector<Population> m_populations;  // one per turn
			mutable std::mutex m_mutex;            // the window reads while the simulation writes

			[[nodiscard]] Population count() const {
				Population l_population;
				for (const Cell& l_cell: m_cells) {
					l_population.m_prey += l_cell.m_kind == Kind::Prey ? 1 : 0;
					l_population.m_predators += l_cell.m_kind == Kind::Predator ? 1 : 0;
				}
				return l_population;
			}

			// False outside the grid
			[[nodiscard]] bool holds(const int p_x, const int p_y, const Kind p_kind) const {
				return p_x >= 0 && p_x < m_size && p_y >= 0 && p_y < m_size &&
					   m_cells[static_cast<std::size_t>(p_y) * static_cast<std::size_t>(m_size) +
							   static_cast<std::size_t>(p_x)]
							   .m_kind == p_kind;
			}

		public:
			World(const int p_size, const cam::EnvironmentConfig& p_config) :
					Environment(p_config),
					m_size(p_size),
					m_random(p_config.m_seed.value_or(0)),
					m_cells(static_cast<std::size_t>(p_size * p_size)) {}

			//! [birth]
			// A new agent in an empty cell; it acts from the next turn
			template<class T> void settle(const int p_place) {
				const cam::AgentId l_agent = add<T>(p_place);
				const std::scoped_lock l_lock(m_mutex);
				m_cells[static_cast<std::size_t>(p_place)] = {T::c_kind, l_agent};
			}
			//! [birth]

			// The prey and the predators of the start, in cells drawn at random
			void populate(int p_prey, int p_predators);

			// One of the four cells beside a place that holds this kind, drawn at random
			std::optional<int> beside(const int p_place, const Kind p_kind) {
				const int l_x = p_place % m_size;
				const int l_y = p_place / m_size;
				std::vector<int> l_places;
				for (const auto& [l_to_x, l_to_y]: {std::array{l_x, l_y - 1}, std::array{l_x, l_y + 1},
													std::array{l_x - 1, l_y}, std::array{l_x + 1, l_y}}) {
					if (holds(l_to_x, l_to_y, p_kind)) {
						l_places.push_back(l_to_y * m_size + l_to_x);
					}
				}
				if (l_places.empty()) {
					return std::nullopt;
				}
				return l_places[m_random() % l_places.size()];
			}

			//! [eat]
			// An agent goes to another cell; the prey found there is eaten: removed, it does not act any more
			void move(const int p_from, const int p_to) {
				const Cell l_eaten = m_cells[static_cast<std::size_t>(p_to)];
				if (l_eaten.m_kind == Kind::Prey) {
					remove(l_eaten.m_agent);
				}
				const std::scoped_lock l_lock(m_mutex);
				m_cells[static_cast<std::size_t>(p_to)] = m_cells[static_cast<std::size_t>(p_from)];
				m_cells[static_cast<std::size_t>(p_from)] = {};
			}
			//! [eat]

			// The cell of an agent that dies
			void clear(const int p_place) {
				const std::scoped_lock l_lock(m_mutex);
				m_cells[static_cast<std::size_t>(p_place)] = {};
			}

			//! [count]
			// Called by the environment at the end of each turn
			void turn_finished(int) override {
				const std::scoped_lock l_lock(m_mutex);
				m_populations.push_back(count());
			}
			//! [count]

			// Copies, for the window and the test
			[[nodiscard]] std::vector<Cell> cells() const {
				const std::scoped_lock l_lock(m_mutex);
				return m_cells;
			}
			[[nodiscard]] std::vector<Population> populations() const {
				const std::scoped_lock l_lock(m_mutex);
				return m_populations;
			}
	};

	class Animal : public cam::Agent {
		protected:
			int m_place;
			int m_age = 0;  // turns since its birth, or since its last young

			[[nodiscard]] World& world() const { return *static_cast<World*>(get_environment()); }

			void go(const int p_to) {
				world().move(m_place, p_to);
				m_place = p_to;
			}

			// Walks into an empty cell beside, if there is one
			void walk() {
				if (const std::optional<int> l_empty = world().beside(m_place, Kind::Nobody)) {
					go(*l_empty);
				}
			}

			// Once old enough, has a young in an empty cell beside
			template<class T> void breed(const int p_after) {
				if (++m_age < p_after) {
					return;
				}
				if (const std::optional<int> l_empty = world().beside(m_place, Kind::Nobody)) {
					world().settle<T>(*l_empty);
					m_age = 0;
				}
			}

		public:
			Animal(const std::string& p_name, const int p_place) : Agent(p_name), m_place(p_place) {}
	};

	class Prey final : public Animal {
		public:
			static constexpr Kind c_kind = Kind::Prey;

			explicit Prey(const int p_place) : Animal("prey", p_place) {}

			void default_action() override {
				walk();
				breed<Prey>(c_prey_breeds_after);
			}
	};

	class Predator final : public Animal {
		private:
			int m_hunger = 0;  // turns since its last prey

		public:
			static constexpr Kind c_kind = Kind::Predator;

			explicit Predator(const int p_place) : Animal("predator", p_place) {}

			void default_action() override {
				if (const std::optional<int> l_prey = world().beside(m_place, Kind::Prey)) {
					go(*l_prey);
					m_hunger = 0;
				} else if (++m_hunger == c_predator_starves_after) {
					world().clear(m_place);
					stop();
					return;
				} else {
					walk();
				}
				breed<Predator>(c_predator_breeds_after);
			}
	};

	inline void World::populate(const int p_prey, const int p_predators) {
		for (int i = 0; i < p_prey + p_predators; i++) {
			int l_place = 0;
			do {
				l_place = static_cast<int>(m_random() % m_cells.size());
			} while (m_cells[static_cast<std::size_t>(l_place)].m_kind != Kind::Nobody);
			if (i < p_prey) {
				settle<Prey>(l_place);
			} else {
				settle<Predator>(l_place);
			}
		}
	}

}  // namespace wild
