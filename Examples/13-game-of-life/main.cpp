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

// The game of life in a window, in the same program as its agents (GameOfLife.hpp). The environment runs on its own
// thread; the window draws the board and drives the environment with the buttons of Window.hpp: Play and Pause run or
// hold its turns, Step runs one generation.

#include <random>
#include <thread>
#include <vector>

#include <Window.hpp>

#include "GameOfLife.hpp"

namespace {

	constexpr int c_size = 30;  // cells on a side
	constexpr int c_cell = 20;  // pixels on a side of a cell

} // namespace

int main() {
	// A soup of cells, one in three living, the same at each run
	life::Board l_board(c_size);
	std::vector<bool> l_living;
	l_living.reserve(static_cast<size_t>(c_size) * static_cast<size_t>(c_size));
	std::mt19937 l_random(1970);
	for (int i = 0; i < c_size * c_size; i++) {
		l_living.push_back(l_random() % 3 == 0);
	}
	//! [window]
	cam::Environment l_environment({.m_delay_after_turn = 50});  // milliseconds after each turn
	life::populate(l_environment, l_board, l_living);

	if (!window::open(c_size * c_cell, c_size * c_cell + window::c_toolbar, "CAM: game of life")) {
		return 1;
	}

	l_environment.step();  // the turn of the setups, then it holds until Play or Step
	std::thread l_simulation(&cam::Environment::start, &l_environment);
	while (!WindowShouldClose()) {
		BeginDrawing();
		ClearBackground(window::c_night);
		const std::vector<bool> l_cells = l_board.living();
		for (int y = 0; y < c_size; y++) {
			for (int x = 0; x < c_size; x++) {
				const bool l_alive = l_cells[l_board.index(x, y)];
				DrawRectangle(x * c_cell + 1, y * c_cell + 1, c_cell - 2, c_cell - 2,
							  l_alive ? window::c_orange : window::c_surface);
			}
		}
		window::controls(l_environment, c_size * c_cell, 2);  // a step is a generation: a turn to look, one to change
		EndDrawing();
	}
	CloseWindow();

	l_environment.stop();
	l_simulation.join();
	//! [window]
	return 0;
}
