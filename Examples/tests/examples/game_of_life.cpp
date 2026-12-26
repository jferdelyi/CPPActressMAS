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

// The cells of the example 13-game-of-life, without its window: known patterns after a few generations, whatever the
// order in which the threads of a turn run them.

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <GameOfLife.hpp>

namespace {

	// A board drawn as rows: x for a living cell, . for a dead one
	using Rows = std::vector<std::string>;

	std::vector<bool> living_of(const Rows& p_rows) {
		std::vector<bool> l_living;
		for (const auto& l_row: p_rows) {
			for (const char l_cell: l_row) {
				l_living.push_back(l_cell == 'x');
			}
		}
		return l_living;
	}

	Rows rows_of(const life::Board& p_board) {
		Rows l_rows(static_cast<size_t>(p_board.height()));
		for (int y = 0; y < p_board.height(); y++) {
			for (int x = 0; x < p_board.width(); x++) {
				l_rows[static_cast<size_t>(y)] += p_board.view({x, y})->m_living ? 'x' : '.';
			}
		}
		return l_rows;
	}

	// The board after some generations: one turn for the setup, then one per generation
	Rows run(const Rows& p_start, const int p_generations) {
		cam::Environment l_environment({.m_turns = 1 + p_generations});
		const life::Board* const l_board =
			&life::populate(l_environment, static_cast<int>(p_start.size()), living_of(p_start));
		l_environment.start();
		return rows_of(*l_board);
	}

	constexpr int c_runs = 20;  // the threads never take the cells in the same order

} // namespace

TEST_CASE("a blinker turns a quarter turn at each generation") {
	const Rows l_start = {".....", "..x..", "..x..", "..x..", "....."};
	const Rows l_turned = {".....", ".....", ".xxx.", ".....", "....."};
	for (int i = 0; i < c_runs; i++) {
		CAPTURE(i);
		CHECK(run(l_start, 1) == l_turned);
		CHECK(run(l_start, 2) == l_start);
	}
}

TEST_CASE("a glider moves one cell down and to the right every four generations") {
	const Rows l_start = {".x......", "..x.....", "xxx.....", "........",
						  "........", "........", "........", "........"};
	const Rows l_moved = {"........", "..x.....", "...x....", ".xxx....",
						  "........", "........", "........", "........"};
	for (int i = 0; i < c_runs; i++) {
		CAPTURE(i);
		CHECK(run(l_start, 4) == l_moved);
	}
}
