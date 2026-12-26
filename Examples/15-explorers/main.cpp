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

// The planet of Explorers.hpp in a window: its base, its samples and its explorers. The window reads pictures of the map;
// the environment runs on its own thread and ends once every sample is at the base; its buttons drive it (Window.hpp).

#include <string>

#include <Window.hpp>

#include "Explorers.hpp"

namespace {

	constexpr int c_size = 21;  // cells on a side
	constexpr int c_cell = 28;  // pixels on a side of a cell
	constexpr int c_samples = 30;
	constexpr int c_explorers = 6;
	constexpr int c_width = c_size * c_cell;

	//! [window]
	// The base is a blue square, a sample a small orange square, an explorer a disk, orange inside when it carries one
	void draw(const mars::Map::Picture& p_picture, const cam::Cell p_base) {
		const auto l_middle = [](const int p_cells) { return p_cells * c_cell + c_cell / 2; };
		for (int i = 0; i < c_size * c_size; i++) {
			const cam::Cell l_cell{i % c_size, i / c_size};
			DrawRectangle(l_cell.m_x * c_cell + 1, l_cell.m_y * c_cell + 1, c_cell - 2, c_cell - 2,
						  l_cell == p_base ? window::c_blue : window::c_surface);
			if (l_cell != p_base && p_picture.ground(l_cell).m_samples > 0) {
				DrawRectangle(l_middle(l_cell.m_x) - 5, l_middle(l_cell.m_y) - 5, 10, 10, window::c_orange);
			}
		}
		for (const auto& [l_cell, l_rover, l_id]: p_picture.m_agents) {
			const int l_x = l_middle(l_cell.m_x);
			const int l_y = l_middle(l_cell.m_y);
			DrawCircle(l_x, l_y, 11, window::c_text);
			DrawCircle(l_x, l_y, 7, l_rover.m_carrying ? window::c_orange : window::c_night);
		}
	}
	//! [window]

}  // namespace

int main() {
	mars::Planet l_planet(c_size, c_samples, c_explorers, {.m_delay_after_turn = 80, .m_seed = 1});
	const cam::Cell l_base = l_planet.shared<mars::Base>().m_cell;

	if (!window::open(c_width, c_width + window::c_toolbar, "CAM: explorers")) {
		return 1;
	}

	l_planet.step();  // the turn of the setups, then it holds until Play or Step
	const cam::Run l_simulation = l_planet.start_in_background();
	while (!WindowShouldClose()) {
		BeginDrawing();
		ClearBackground(window::c_night);
		const auto l_picture = l_planet.space<mars::Map>().picture();
		draw(*l_picture, l_base);
		window::controls(l_planet, c_width, 1);
		const std::string l_returned =
			"at the base: " + std::to_string(l_picture->ground(l_base).m_samples) + " of " + std::to_string(c_samples);
		DrawText(l_returned.c_str(), 250, c_width + 15, 20, window::c_text);
		EndDrawing();
	}
	CloseWindow();

	return 0;
}
