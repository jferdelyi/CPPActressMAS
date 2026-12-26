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

// Flockers as bench_Flockers (Flockers.cpp: the model, its source, its options), written with the grid of the framework
// (Grid.h) instead of a map kept by hand. A bird shows its last move, and looks at the birds in the 8 cells around it.

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>

#include <CPPActressMAS/Grid.h>
#include <CPPActressMAS/util/DotnetRandom.h>

#include "common.hpp"

namespace {

	constexpr int c_turns = 200;
	constexpr double c_cohesion = 0.8;
	constexpr double c_avoidance = 1.0;
	constexpr double c_randomness = 1.1;
	constexpr double c_consistency = 0.7;
	constexpr double c_momentum = 1.0;
	constexpr double c_jump = 0.7;

	struct Vector {
		double m_x = 0.0;
		double m_y = 0.0;

		Vector operator+(const Vector p_other) const { return {m_x + p_other.m_x, m_y + p_other.m_y}; }
		Vector operator*(const double p_factor) const { return {m_x * p_factor, m_y * p_factor}; }
		Vector operator/(const double p_divisor) const { return {m_x / p_divisor, m_y / p_divisor}; }
		[[nodiscard]] double length() const { return std::sqrt(m_x * m_x + m_y * m_y); }
	};

	// What the others see of a bird: its last move
	using Sky = cam::Grid<Vector>;

	std::unique_ptr<cam::DotnetRandom> s_random;  // the draws of the birds, those of the C#

	cam::Cell cell_of(const Vector p_place) {
		return {static_cast<int>(std::floor(p_place.m_x)), static_cast<int>(std::floor(p_place.m_y))};
	}

	class Bird final : public cam::Situated<Sky> {
	private:
		Vector m_place;
		Vector m_last;

		// Its next move, from the birds around it, as published: consistency divided twice by their number, avoidance
		// divided by an integer
		[[nodiscard]] Vector steer() const {
			Vector l_avoidance;
			Vector l_cohesion;
			Vector l_consistency;
			int l_count = 0;
			const cam::Cell l_center = cell_of(m_place);
			for (const auto& [l_cell, l_move, l_id]: space().look(l_center, 1)) {
				if (l_cell == l_center) {
					continue;
				}
				l_count++;
				const Vector l_away{m_place.m_x - l_cell.m_x, m_place.m_y - l_cell.m_y};
				const double l_square = l_away.m_x * l_away.m_x + l_away.m_y * l_away.m_y;
				l_avoidance = l_avoidance + l_away / static_cast<int>(l_square * l_square + 1.0);
				l_cohesion = l_cohesion + l_away;
				l_consistency = l_consistency + l_move;
			}
			if (l_count > 0) {
				l_avoidance = l_avoidance / l_count;
				l_cohesion = l_cohesion / l_count;
				l_consistency = l_consistency / l_count / l_count;
			}

			Vector l_random;
			l_random.m_x = s_random->next_double() * 2.0 - 1.0;
			l_random.m_y = s_random->next_double() * 2.0 - 1.0;
			l_random = l_random * 0.05 / l_random.length();

			const Vector l_move = l_cohesion * (-0.1 * c_cohesion) + l_avoidance * (400.0 * c_avoidance) +
								  l_consistency * c_consistency + l_random * c_randomness + m_last * c_momentum;
			const double l_length = l_move.length();
			return l_length > 0.0 ? l_move / l_length * c_jump : l_move;
		}

		// Back from the far edges, stopped by the near ones
		[[nodiscard]] static double bounded(const double p_from, const double p_move, const int p_size) {
			return std::max(0.0, p_from + p_move > p_size ? p_from - p_move : p_from + p_move);
		}

		// Rounded half to even, as the C#
		[[nodiscard]] static int rounded(const double p_value, const int p_size) {
			return std::min(static_cast<int>(std::nearbyint(p_value)), p_size - 1);
		}

		// The cell of its place, or the next free one; never the one it has
		void settle() {
			const int l_size = space().width();
			cam::Cell l_cell{rounded(m_place.m_x, l_size), rounded(m_place.m_y, l_size)};
			while (l_cell == here() || !move_to(l_cell)) {
				if (l_cell.m_x <= l_cell.m_y) {
					l_cell.m_x = l_cell.m_x + 1 < l_size ? l_cell.m_x + 1 : 0;
				} else {
					l_cell.m_y = l_cell.m_y + 1 < l_size ? l_cell.m_y + 1 : 0;
				}
			}
		}

	public:
		Bird(const std::string& p_name, const Vector p_place) : Situated(p_name, {}), m_place(p_place) {}

		void default_action() override {
			m_last = steer();
			show(m_last);
			m_place = {bounded(m_place.m_x, m_last.m_x, space().width()),
					   bounded(m_place.m_y, m_last.m_y, space().height())};
			settle();
		}
	};

	class World final : public cam::Environment {
	private:
		const Sky& m_sky;
		std::ofstream m_file{"world-state.txt"};

	public:
		World(const int p_size, const unsigned int p_seed) :
				Environment(
					{.m_turns = c_turns, .m_mode = cam::EnvironmentMasMode::SequentialRandom, .m_seed = p_seed}),
				m_sky(create_space<Sky>(p_size, p_size)) {
			m_file << "Ants\n";
		}

		void turn_finished(const int p_turn) override {
			const int l_birds = m_sky.size();
			std::cout << "Turn " << p_turn + 1 << ": " << l_birds << " ants\n";
			m_file << "\t" << l_birds << "\n" << std::flush;
		}
	};

}  // namespace

int main(int argc, char** argv) {
	const bench::Options l_options = bench::parse(argc, argv, 1000);
	const int l_size = static_cast<int>(std::floor(std::sqrt(10.0 * l_options.m_agents)));
	s_random = std::make_unique<cam::DotnetRandom>(l_options.m_seed + 1);
	cam::DotnetRandom l_random(l_options.m_seed + 2);
	World l_world(l_size, static_cast<unsigned int>(l_options.m_seed + 3));
	auto& l_sky = l_world.space<Sky>();

	const bench::Stopwatch l_stopwatch;
	for (int i = 0; i < l_options.m_agents;) {
		Vector l_place;
		l_place.m_x = l_random.next_double() * l_size;
		l_place.m_y = l_random.next_double() * l_size;
		i += l_sky.add<Bird>(cell_of(l_place), "a" + std::to_string(i), l_place) ? 1 : 0;
	}
	l_world.start();
	const long long l_elapsed_us = l_stopwatch.elapsed_us();
	std::cout << std::fixed << std::setprecision(3) << static_cast<double>(l_elapsed_us) / 1000.0 << " ms\n";
	return 0;
}
