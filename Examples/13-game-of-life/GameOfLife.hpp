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

// The cells of Conway's game of life, one agent each, on a grid. A cell shows whether it lives and looks at the cells
// around it, without a message. The agents of a Parallel turn all see the board as it was when the turn began: a turn is
// a generation.

#pragma once

#include <cstddef>
#include <vector>

#include <CPPActressMAS/Grid.h>

namespace life {

	//! [cell]
	// What the other cells see of one
	struct State {
			bool m_living = false;
	};

	using Board = cam::Grid<State>;

	class Cell final : public cam::Situated<Board> {
		private:
			bool m_living;

		public:
			explicit Cell(const bool p_living) : Situated("cell", {p_living}), m_living(p_living) {}

			// No message comes: at each turn, it counts the living cells around it
			void default_action() override {
				int l_count = 0;
				for (const auto& l_seen: look(1)) {
					l_count += l_seen.m_view.m_living ? 1 : 0;
				}
				m_living = l_count == 3 || (m_living && l_count == 2);
				show({m_living});
			}
	};
	//! [cell]

	//! [grid]
	// One agent per square of the board, living where p_living says (row after row)
	inline Board& populate(cam::Environment& p_environment, const int p_size, const std::vector<bool>& p_living) {
		Board& l_board = p_environment.create_space<Board>(p_size, p_size);
		std::size_t i = 0;
		for (int y = 0; y < p_size; y++) {
			for (int x = 0; x < p_size; x++) {
				l_board.add<Cell>({x, y}, p_living[i++]);
			}
		}
		return l_board;
	}
	//! [grid]

}  // namespace life
