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

// Wolf, Sheep and Grass as bench_Wsg (Wsg.cpp: the model, its source, its options), written with the grid of the
// framework (Grid.h) instead of a map kept by hand. Same seed, same draws in the same order: the same populations at
// every turn.

#include <array>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Grid.h>
#include <CPPActressMAS/util/DotnetRandom.h>

#include "common.hpp"

namespace {

	constexpr int c_turns = 200;
	constexpr int c_grown = 20;  // turns before the grass can be eaten again

	enum class Kind : std::uint8_t { Sheep, Wolf };

	// The ground is the age of the grass
	using Field = cam::Grid<Kind, int>;

	std::unique_ptr<cam::DotnetRandom> s_random;  // the draws of the agents, those of the C#
	int s_names = 0;

	class Animal : public cam::Situated<Field> {
	protected:
		int m_energy;

		// One step up, down, left or right, if nobody is there
		void walk() {
			const auto [l_x, l_y] = here();
			const std::array<cam::Cell, 4> l_beside = {
				{{l_x, l_y - 1}, {l_x, l_y + 1}, {l_x - 1, l_y}, {l_x + 1, l_y}}};
			move_to(l_beside[static_cast<std::size_t>(s_random->next(4))]);
		}

		static std::optional<cam::Cell> one_of(const cam::Cells& p_cells) {
			if (p_cells.empty()) {
				return std::nullopt;
			}
			return p_cells.begin()[s_random->next(static_cast<std::int32_t>(p_cells.size()))];
		}

		// Half its energy for the young, half kept
		template<class T> void breed() {
			const auto l_cell = one_of(space().free_beside(here()));
			if (l_cell && s_random->next_double() < 0.4) {
				space().add<T>(*l_cell, m_energy / 2);
				m_energy /= 2;
			}
		}

	public:
		Animal(const std::string& p_name, const Kind p_kind, const int p_energy) :
				Situated(p_name, p_kind),
				m_energy(p_energy) {}
	};

	class Sheep final : public Animal {
	public:
		explicit Sheep(const int p_energy) : Animal("a" + std::to_string(s_names++), Kind::Sheep, p_energy) {}

		// A sheep that dies still eats and breeds in the same action, as in the C#
		void default_action() override {
			walk();
			if (--m_energy <= 0) {
				stop();
			}
			if (space().ground(here()) >= c_grown) {
				space().change_ground(here(), [](int& p_grass) { p_grass = 0; });
				m_energy += 4;
			}
			breed<Sheep>();
		}
	};

	class Wolf final : public Animal {
	public:
		explicit Wolf(const int p_energy) : Animal("d" + std::to_string(s_names++), Kind::Wolf, p_energy) {}

		void default_action() override {
			walk();
			m_energy--;
			const auto l_sheep = one_of(space().beside(here(), [this](const cam::Cell p_cell) {
				const Kind* const l_kind = space().view(p_cell);
				return l_kind && *l_kind == Kind::Sheep;
			}));
			if (l_sheep && take_over(*l_sheep)) {
				m_energy += 20;
			}
			breed<Wolf>();
			if (m_energy <= 0) {
				stop();
			}
		}
	};

	class World final : public cam::Environment {
	private:
		Field& m_field;
		std::ofstream m_file{"world-state.txt"};

	public:
		World(const int p_size, const unsigned int p_seed) :
				Environment(
					{.m_turns = c_turns, .m_mode = cam::EnvironmentMasMode::SequentialRandom, .m_seed = p_seed}),
				m_field(create_space<Field>(p_size, p_size)) {
			m_file << "Doodlebugs\tAnts\n";
		}

		void turn_finished(const int p_turn) override {
			// Both in one go, as the original
			int l_wolves = 0;
			const int l_animals = m_field.count([&](const Kind p_kind) {
				l_wolves += p_kind == Kind::Wolf ? 1 : 0;
				return true;
			});
			const int l_sheep = l_animals - l_wolves;
			std::cout << "Turn " << p_turn + 1 << ": " << l_wolves << " wolves, " << l_sheep << " sheeps\n";
			m_file << l_wolves << "\t" << l_sheep << "\n" << std::flush;
			m_field.change_all_ground([](int& p_grass) { p_grass++; });
		}
	};

}  // namespace

int main(int argc, char** argv) {
	const bench::Options l_options = bench::parse(argc, argv, 1000);
	const int l_size = static_cast<int>(std::floor(std::sqrt(10.0 * l_options.m_agents)));
	const int l_wolves = l_options.m_agents * 2 / 5;
	cam::DotnetRandom l_grass(l_options.m_seed);
	s_random = std::make_unique<cam::DotnetRandom>(l_options.m_seed + 1);
	cam::DotnetRandom l_random(l_options.m_seed + 2);

	World l_world(l_size, static_cast<unsigned int>(l_options.m_seed + 3));
	auto& l_field = l_world.space<Field>();
	l_field.change_all_ground(
		[&](int& p_grass) { p_grass = l_grass.next_double() < 0.5 ? c_grown : l_grass.next(c_grown); });

	// The cells in a random order (Fisher-Yates)
	std::vector<int> l_places(static_cast<std::size_t>(l_size) * static_cast<std::size_t>(l_size));
	for (std::size_t i = 0; i < l_places.size(); i++) {
		l_places[i] = static_cast<int>(i);
	}
	for (std::size_t n = l_places.size(); n > 1;) {
		const auto l_k = static_cast<std::size_t>(l_random.next(static_cast<std::int32_t>(n--)));
		std::swap(l_places[n], l_places[l_k]);
	}

	const bench::Stopwatch l_stopwatch;
	for (int i = 0; i < l_options.m_agents; i++) {
		const int l_place = l_places[static_cast<std::size_t>(i)];
		const cam::Cell l_cell{l_place % l_size, l_place / l_size};
		if (i < l_wolves) {
			l_field.add<Wolf>(l_cell, l_random.next(20));
		} else {
			l_field.add<Sheep>(l_cell, l_random.next(8));
		}
	}
	l_world.start();
	const long long l_elapsed_us = l_stopwatch.elapsed_us();
	std::cout << std::fixed << std::setprecision(3) << static_cast<double>(l_elapsed_us) / 1000.0 << " ms\n";
	return 0;
}
