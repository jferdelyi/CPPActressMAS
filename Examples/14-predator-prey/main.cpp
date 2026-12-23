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

// The prey and the predators of PredatorPrey.hpp in a window: the grid, and under it both populations over time. The
// window reads copies of the world, which runs on its own thread; its buttons drive it (Window.hpp).

#include <algorithm>
#include <cstddef>
#include <string>
#include <thread>
#include <vector>

#include <Window.hpp>

#include "PredatorPrey.hpp"

namespace {

	constexpr int c_size = 40;    // cells on a side
	constexpr int c_cell = 14;    // pixels on a side of a cell
	constexpr int c_curve = 140;  // pixels of the curve, under the grid
	constexpr int c_width = c_size * c_cell;

	// A prey is a blue disk, a predator an orange square
	void draw_grid(const std::vector<wild::Cell>& p_cells) {
		for (int i = 0; i < c_size * c_size; i++) {
			const int l_x = i % c_size * c_cell;
			const int l_y = i / c_size * c_cell;
			const wild::Kind l_kind = p_cells[static_cast<std::size_t>(i)].m_kind;
			if (l_kind == wild::Kind::Prey) {
				DrawCircle(l_x + c_cell / 2, l_y + c_cell / 2, c_cell / 2.0f - 2, window::c_blue);
			} else if (l_kind == wild::Kind::Predator) {
				DrawRectangle(l_x + 1, l_y + 1, c_cell - 2, c_cell - 2, window::c_orange);
			}
		}
	}

	// The last turns, one per 2 pixels; the numbers of the last one above
	void draw_populations(const std::vector<wild::Population>& p_populations) {
		DrawRectangle(0, c_width, c_width, c_curve, window::c_surface);
		if (p_populations.empty()) {
			return;
		}
		const auto [l_prey, l_predators] = p_populations.back();
		DrawText(("turn " + std::to_string(p_populations.size())).c_str(), 10, c_width + 8, 20, window::c_text);
		DrawText(("prey " + std::to_string(l_prey)).c_str(), 150, c_width + 8, 20, window::c_blue);
		DrawText(("predators " + std::to_string(l_predators)).c_str(), 300, c_width + 8, 20, window::c_orange);

		const auto l_height = [](const int p_count) {
			return static_cast<float>(c_width + c_curve - 6) -
				   static_cast<float>(p_count) * (c_curve - 42) / (c_size * c_size);
		};
		const std::size_t l_first = p_populations.size() - std::min<std::size_t>(p_populations.size(), c_width / 2);
		for (std::size_t i = l_first + 1; i < p_populations.size(); i++) {
			const float l_x = static_cast<float>(i - l_first) * 2;
			const wild::Population& l_from = p_populations[i - 1];
			const wild::Population& l_to = p_populations[i];
			DrawLineEx({l_x - 2, l_height(l_from.m_prey)}, {l_x, l_height(l_to.m_prey)}, 2, window::c_blue);
			DrawLineEx({l_x - 2, l_height(l_from.m_predators)}, {l_x, l_height(l_to.m_predators)}, 2, window::c_orange);
		}
	}

} // namespace

int main() {
	// The agents of a turn act one after the other, in a random order; the same run for the same seed. The world goes on
	// once everyone is dead, until the window closes
	wild::World l_world(c_size, {.m_mode = cam::EnvironmentMasMode::SequentialRandom,
								 .m_delay_after_turn = 100,
								 .m_seed = 1,
								 .m_stop_if_empty = false});
	l_world.populate(300, 20);

	if (!window::open(c_width, c_width + c_curve + window::c_toolbar, "CAM: predators and prey")) {
		return 1;
	}

	l_world.step();  // the turn of the setups, then it holds until Play or Step
	std::thread l_simulation(&wild::World::start, &l_world);
	while (!WindowShouldClose()) {
		BeginDrawing();
		ClearBackground(window::c_night);
		draw_grid(l_world.cells());
		draw_populations(l_world.populations());
		window::controls(l_world, c_width + c_curve, 1);
		EndDrawing();
	}
	CloseWindow();

	l_world.stop();
	l_simulation.join();
	return 0;
}
