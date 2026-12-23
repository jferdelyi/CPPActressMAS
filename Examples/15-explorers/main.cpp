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

// The planet of Explorers.hpp in a window: its base, its samples and its explorers. The window reads copies of the map;
// the environment runs on its own thread and ends once every sample is at the base; its buttons drive it (Window.hpp).

#include <string>
#include <thread>

#include <Window.hpp>

#include "Explorers.hpp"

namespace {

	constexpr int c_size = 21;  // cells on a side
	constexpr int c_cell = 28;  // pixels on a side of a cell
	constexpr int c_samples = 30;
	constexpr int c_explorers = 6;
	constexpr int c_width = c_size * c_cell;

	// The base is a blue square, a sample a small orange square, an explorer a disk, orange inside when it carries one
	void draw(const mars::Picture& p_picture) {
		const auto l_middle = [](const int p_cells) { return p_cells * c_cell + c_cell / 2; };
		for (int i = 0; i < c_size * c_size; i++) {
			DrawRectangle(i % c_size * c_cell + 1, i / c_size * c_cell + 1, c_cell - 2, c_cell - 2, window::c_surface);
		}
		DrawRectangle(p_picture.m_base.m_x * c_cell + 1, p_picture.m_base.m_y * c_cell + 1, c_cell - 2, c_cell - 2,
					  window::c_blue);
		for (const mars::Place& l_sample: p_picture.m_samples) {
			DrawRectangle(l_middle(l_sample.m_x) - 5, l_middle(l_sample.m_y) - 5, 10, 10, window::c_orange);
		}
		for (const auto& [l_name, l_rover]: p_picture.m_rovers) {
			const int l_x = l_middle(l_rover.m_place.m_x);
			const int l_y = l_middle(l_rover.m_place.m_y);
			DrawCircle(l_x, l_y, 11, window::c_text);
			DrawCircle(l_x, l_y, 7, l_rover.m_carrying ? window::c_orange : window::c_night);
		}
	}

}  // namespace

int main() {
	mars::Map l_map(c_size, c_samples, 1);
	cam::Environment l_environment({.m_delay_after_turn = 40});
	mars::populate(l_environment, l_map, c_explorers);

	if (!window::open(c_width, c_width + window::c_toolbar, "CAM: explorers")) {
		return 1;
	}

	l_environment.step();  // the turn of the setups, then it holds until Play or Step
	std::thread l_simulation(&cam::Environment::start, &l_environment);
	while (!WindowShouldClose()) {
		BeginDrawing();
		ClearBackground(window::c_night);
		const mars::Picture l_picture = l_map.picture();
		draw(l_picture);
		window::controls(l_environment, c_width, 2);  // a step: the explorers ask, the planet answers
		const std::string l_returned =
			"at the base: " + std::to_string(l_picture.m_returned) + " of " + std::to_string(c_samples);
		DrawText(l_returned.c_str(), 250, c_width + 15, 20, window::c_text);
		EndDrawing();
	}
	CloseWindow();

	l_environment.stop();
	l_simulation.join();
	return 0;
}
