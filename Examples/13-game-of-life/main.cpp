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
// thread; the window draws the board and drives the environment: Play and Pause run or hold its turns, Step runs one
// generation.

#include <random>
#include <thread>
#include <vector>

#include <raylib.h>
#define RAYGUI_IMPLEMENTATION
#include <raygui.h>

#include "GameOfLife.hpp"

namespace {

	constexpr int c_size = 30;     // cells on a side
	constexpr int c_cell = 20;     // pixels on a side of a cell
	constexpr int c_toolbar = 50;  // pixels under the board, for the buttons

	// The dark theme of the art direction of the tools (tools/theme/tokens.json)
	constexpr Color c_night{0x0b, 0x12, 0x22, 0xff};
	constexpr Color c_surface{0x18, 0x23, 0x3b, 0xff};
	constexpr Color c_border{0x5d, 0x6c, 0x88, 0xff};
	constexpr Color c_text{0xe8, 0xed, 0xf6, 0xff};
	constexpr Color c_blue{0x60, 0xa5, 0xfa, 0xff};
	constexpr Color c_orange{0xfb, 0x92, 0x3c, 0xff};

	// The buttons in the colours of the theme
	void apply_theme() {
		GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
		GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, ColorToInt(c_surface));
		GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, ColorToInt(c_border));
		GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, ColorToInt(c_text));
		GuiSetStyle(DEFAULT, BASE_COLOR_FOCUSED, ColorToInt(c_surface));
		GuiSetStyle(DEFAULT, BORDER_COLOR_FOCUSED, ColorToInt(c_blue));
		GuiSetStyle(DEFAULT, TEXT_COLOR_FOCUSED, ColorToInt(c_text));
		GuiSetStyle(DEFAULT, BASE_COLOR_PRESSED, ColorToInt(c_blue));
		GuiSetStyle(DEFAULT, BORDER_COLOR_PRESSED, ColorToInt(c_blue));
		GuiSetStyle(DEFAULT, TEXT_COLOR_PRESSED, ColorToInt(c_night));
	}

} // namespace

int main() {
	// A soup of cells, one in three living, the same at each run
	life::Board l_board(c_size);
	std::vector<bool> l_living;
	std::mt19937 l_random(1970);
	for (int i = 0; i < c_size * c_size; i++) {
		l_living.push_back(l_random() % 3 == 0);
	}
	//! [window]
	cam::Environment l_environment({.m_delay_after_turn = 50});  // milliseconds after each turn
	life::populate(l_environment, l_board, l_living);

	InitWindow(c_size * c_cell, c_size * c_cell + c_toolbar, "CAM: game of life");
	if (!IsWindowReady()) {
		return 1;  // no display: raylib has said why
	}
	SetTargetFPS(30);
	apply_theme();

	l_environment.step();  // the turn of the setups, then it holds until Play or Step
	std::thread l_simulation(&cam::Environment::start, &l_environment);
	while (!WindowShouldClose()) {
		BeginDrawing();
		ClearBackground(c_night);
		const std::vector<bool> l_cells = l_board.living();
		for (int y = 0; y < c_size; y++) {
			for (int x = 0; x < c_size; x++) {
				const bool l_alive = l_cells[static_cast<size_t>(y * c_size + x)];
				DrawRectangle(x * c_cell + 1, y * c_cell + 1, c_cell - 2, c_cell - 2, l_alive ? c_orange : c_surface);
			}
		}
		const float l_top = c_size * c_cell + 10;
		if (GuiButton({10, l_top, 100, 30}, l_environment.is_paused() ? "Play" : "Pause")) {
			if (l_environment.is_paused()) {
				l_environment.resume();
			} else {
				l_environment.pause();
			}
		}
		if (GuiButton({120, l_top, 100, 30}, "Step")) {
			l_environment.step(2);  // one generation: a turn to look, a turn to change
		}
		EndDrawing();
	}
	CloseWindow();

	l_environment.stop();
	l_simulation.join();
	//! [window]
	return 0;
}
