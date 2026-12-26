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

// The cells of Conway's game of life, one agent each. A cell shows whether it lives and looks at the cells around it,
// without a message. It looks in one turn and changes in the next: no cell changes while the others look, so all of
// them see the same generation.

#pragma once

#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace life {

	// The living cells: each cell writes its own, the window or the test reads them all
	class Board {
		private:
			mutable std::mutex m_mutex;
			int m_size;
			std::vector<bool> m_living;

		public:
			explicit Board(const int p_size) :
					m_size(p_size),
					m_living(static_cast<size_t>(p_size) * static_cast<size_t>(p_size), false) {}

			[[nodiscard]] int size() const { return m_size; }

			// The place of a cell in the board, row after row
			[[nodiscard]] size_t index(const int p_x, const int p_y) const {
				return static_cast<size_t>(p_y) * static_cast<size_t>(m_size) + static_cast<size_t>(p_x);
			}

			void set(const int p_x, const int p_y, const bool p_living) {
				const std::scoped_lock l_lock(m_mutex);
				m_living[index(p_x, p_y)] = p_living;
			}

			// A copy, row after row
			[[nodiscard]] std::vector<bool> living() const {
				const std::scoped_lock l_lock(m_mutex);
				return m_living;
			}
	};

	//! [cell]
	// What the other cells see of one
	struct State {
			int m_x;
			int m_y;
			bool m_living;
	};

	class Cell final : public cam::Agent {
		private:
			Board& m_board;
			int m_x;
			int m_y;
			bool m_living;
			bool m_next = false;
			bool m_looking = true;  // this turn it looks, the next it changes

			void set_living(const bool p_living) {
				m_living = p_living;
				show(State{m_x, m_y, m_living});
				m_board.set(m_x, m_y, m_living);
			}

			[[nodiscard]] int living_neighbours() const {
				int l_count = 0;
				for (const auto& l_seen: look<State>()) {
					const auto& [l_x, l_y, l_living] = l_seen.m_view;
					l_count += l_living && std::abs(l_x - m_x) <= 1 && std::abs(l_y - m_y) <= 1 ? 1 : 0;
				}
				return l_count;
			}

		public:
			Cell(const int p_x, const int p_y, const bool p_living, Board& p_board) :
					Agent("cell-" + std::to_string(p_x) + "-" + std::to_string(p_y)),
					m_board(p_board),
					m_x(p_x),
					m_y(p_y),
					m_living(p_living) {}

			void setup() override { set_living(m_living); }

			// No message comes: each turn, it looks or it changes
			void default_action() override {
				if (m_looking) {
					const int l_count = living_neighbours();
					m_next = l_count == 3 || (m_living && l_count == 2);
				} else {
					set_living(m_next);
				}
				m_looking = !m_looking;
			}
	};
	//! [cell]

	// One cell per square of the board, living where p_living says (row after row)
	inline void populate(cam::Environment& p_environment, Board& p_board, const std::vector<bool>& p_living) {
		for (int y = 0; y < p_board.size(); y++) {
			for (int x = 0; x < p_board.size(); x++) {
				p_environment.add<Cell>(x, y, p_living[p_board.index(x, y)], p_board);
			}
		}
	}

}  // namespace life
