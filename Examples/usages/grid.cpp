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

// How to read and fill a grid from the program (Grid.h): each passage is quoted by the reference. The examples 13 to 16
// have the agents that live in one.

#include <doctest/doctest.h>

#include <vector>

#include <CPPActressMAS/Grid.h>

namespace {

	struct Sheep final : cam::Situated<cam::Grid<int, double>> {
			explicit Sheep(const int p_weight) : Situated("sheep", p_weight) {}
	};

}  // namespace

TEST_CASE("cells") {
	//! [cells]
	cam::Cells l_cells;  // what Grid::beside gives
	l_cells.push_back({3, 1});
	l_cells.push_back({2, 0});
	int l_columns = 0;
	for (const auto& [l_x, l_y]: l_cells) {  // begin() and end()
		l_columns += l_x;
	}
	//! [cells]
	CHECK(l_columns == 5);
	CHECK(l_cells.size() == 2);
	CHECK_FALSE(l_cells.empty());
}

TEST_CASE("a grid") {
	cam::Environment l_environment;
	//! [grid]
	auto& l_meadow = l_environment.create_space<cam::Grid<int, double>>(8, 6, 0.5);  // the grass is half grown
	const auto l_id = l_meadow.add<Sheep>({2, 3}, 40);
	int l_weight = 0;
	for (const auto& [l_cell, l_view, l_sheep]: l_meadow.look({3, 3}, 1)) {
		l_weight += l_view;
	}
	const bool l_is_free = l_meadow.is_free({2, 3});
	const int l_cells = l_meadow.width() * l_meadow.height();
	const int l_sheep = l_meadow.size();
	//! [grid]
	CHECK(l_id);
	CHECK(l_weight == 40);
	CHECK_FALSE(l_is_free);
	CHECK(l_cells == 48);
	CHECK(l_sheep == 1);
	//! [ground]
	l_meadow.change_all_ground([](double& p_grass) { p_grass += 0.1; });  // the grass grows everywhere
	l_meadow.change_ground({2, 3}, [](double& p_grass) { p_grass = 0; });  // the sheep ate it here
	//! [ground]
	CHECK(l_meadow.ground({2, 3}) == doctest::Approx(0.0));
	CHECK(l_meadow.ground({0, 0}) == doctest::Approx(0.6));
}
