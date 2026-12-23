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

// What the examples with a window share, so that each shows only its own idea: the colours of the art direction, the
// opening of the window, and the buttons that drive an environment. Included by one source file per program: it holds
// the implementation of raygui.

#pragma once

#include <raylib.h>
#define RAYGUI_IMPLEMENTATION
#include <raygui.h>

#include <CPPActressMAS/Environment.h>

namespace window {

	constexpr int c_toolbar = 50;  // pixels of the row of the buttons

	// The dark theme of the art direction of the tools (tools/theme/tokens.json)
	constexpr Color c_night{0x0b, 0x12, 0x22, 0xff};
	constexpr Color c_surface{0x18, 0x23, 0x3b, 0xff};
	constexpr Color c_border{0x5d, 0x6c, 0x88, 0xff};
	constexpr Color c_text{0xe8, 0xed, 0xf6, 0xff};
	constexpr Color c_blue{0x60, 0xa5, 0xfa, 0xff};
	constexpr Color c_orange{0xfb, 0x92, 0x3c, 0xff};

	// Opens the window, its buttons in the colours of the theme; false without a display: raylib has said why
	inline bool open(const int p_width, const int p_height, const char* p_title) {
		InitWindow(p_width, p_height, p_title);
		if (!IsWindowReady()) {
			return false;
		}
		SetTargetFPS(30);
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
		return true;
	}

	//! [controls]
	// Play runs the turns of the environment, Pause holds them, Step runs a few and holds again
	inline void controls(cam::Environment& p_environment, const int p_top, const int p_turns_of_a_step) {
		const float l_top = static_cast<float>(p_top) + 10;
		if (GuiButton({10, l_top, 100, 30}, p_environment.is_paused() ? "Play" : "Pause")) {
			if (p_environment.is_paused()) {
				p_environment.resume();
			} else {
				p_environment.pause();
			}
		}
		if (GuiButton({120, l_top, 100, 30}, "Step")) {
			p_environment.step(p_turns_of_a_step);
		}
	}
	//! [controls]

}  // namespace window
