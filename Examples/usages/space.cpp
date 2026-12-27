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

// Spaces other than a grid: a plane, where agents stand at any point (Plane.h), and a board of hexagons made for this
// file from its map alone (Space.h, HexMap.hpp). Each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <cstddef>
#include <vector>

#include <CPPActressMAS/Grid.h>
#include <CPPActressMAS/Plane.h>
#include <CPPActressMAS/Space.h>

#include "HexMap.hpp"

namespace {

	using usages::HexMap;

	//! [space]
	// A piece shows its colour, and steps to the next hexagon of its row, if nobody is there
	using Board = cam::Space<char, HexMap>;

	class Piece final : public cam::Situated<Board> {
		public:
			explicit Piece(const char p_colour) : Situated("piece", p_colour) {}
			void default_action() override { move_to({here().m_column + 1, here().m_row}); }
	};
	//! [space]

	using Sky = cam::Plane<double>;  // a bird shows its speed

	//! [plane agent]
	class Bird final : public cam::Situated<Sky> {
		public:
			explicit Bird(const double p_speed) : Situated("bird", p_speed) {}

			// As fast as those within 5 around it
			void default_action() override {
				double l_sum = 0.0;
				int l_count = 0;
				for (const auto& [l_point, l_speed, l_id]: look(5.0)) {
					l_sum += l_speed;
					l_count++;
				}
				if (l_count > 0) {
					show(l_sum / l_count);
				}
				move_to({here().m_x + 1.0, here().m_y});
			}
	};
	//! [plane agent]

}  // namespace

TEST_CASE("a space from its map") {
	//! [create]
	cam::Environment l_environment({.m_turns = 3, .m_mode = cam::Mode::Sequential});  // the first turn is their setup
	auto& l_board = l_environment.create_space<Board>(HexMap(6, 4));
	l_board.add<Piece>({0, 1}, 'w');
	l_board.add<Piece>({5, 1}, 'b');  // against the edge: it stays there
	l_environment.start();
	const char* const l_piece = l_board.view({2, 1});
	const std::size_t l_hexagons = l_board.map().boxes();
	//! [create]
	REQUIRE(l_piece);
	CHECK(*l_piece == 'w');
	CHECK(l_hexagons == 24);
	CHECK(l_board.view({5, 1}));
	CHECK(l_board.size() == 2);
}

TEST_CASE("a rectangle of boxes") {
	//! [block]
	std::vector<std::size_t> l_boxes;
	for (const std::size_t l_box:
		 cam::Block(12, 3, 2, 10)) {  // 3 columns and 2 rows from the box 12, 10 boxes in a row
		l_boxes.push_back(l_box);
	}
	//! [block]
	CHECK(l_boxes == std::vector<std::size_t>{12, 13, 14, 22, 23, 24});
}

TEST_CASE("the maps of the grid and the plane") {
	//! [maps]
	const cam::GridMap l_cells(8, 6);
	const cam::PlaneMap l_points(100.0, 60.0, 5.0, cam::Edges::Joined);
	const std::size_t l_all = l_cells.boxes();  // one for each cell, l_cells.width() by l_cells.height()
	const std::size_t l_below = l_cells.box({2, 3}) + l_cells.row();  // the box of {2, 4}
	const auto l_outside = l_cells.accept({8, 0});  // nothing
	const auto l_back = l_points.accept({101.0, 32.0});  // {1, 32}: it came back by the other side
	std::size_t l_read = 0;
	for ([[maybe_unused]] const std::size_t l_box: l_points.around({1.0, 32.0}, 5.0)) {
		l_read++;  // a few of the l_points.boxes()
	}
	const bool l_sees = l_points.reaches({1.0, 32.0}, {98.0, 32.0}, 5.0);  // l_points.offset() is {-3, 0}
	//! [maps]
	CHECK(l_all == 48);
	CHECK(l_below == l_cells.box({2, 4}));
	CHECK_FALSE(l_outside);
	CHECK(l_back == cam::Point{1.0, 32.0});
	CHECK(l_read == 9);
	CHECK(l_read < l_points.boxes());
	CHECK(l_sees);
}

TEST_CASE("a plane") {
	//! [plane]
	cam::Environment l_environment({.m_turns = 2});  // their setup, then one move
	// 100 wide, 60 high; its birds look 5 around them; whoever leaves by one side comes back by the other
	auto& l_sky = l_environment.create_space<Sky>(100.0, 60.0, 5.0, cam::Edges::Joined);
	l_sky.add<Bird>({99.5, 30.0}, 2.0);
	l_sky.add<Bird>({1.5, 30.0}, 4.0);  // 2 from the other, across the edge
	const cam::Point l_way = l_sky.offset({99.5, 30.0}, {1.5, 30.0});
	const double l_distance = l_sky.distance({99.5, 30.0}, {1.5, 30.0});
	l_environment.start();
	const double* const l_speed = l_sky.view({0.5, 30.0});  // the first one, which flew over the edge
	const double l_area = l_sky.width() * l_sky.height();
	//! [plane]
	CHECK(l_way == cam::Point{2.0, 0.0});
	CHECK(l_distance == doctest::Approx(2.0));
	REQUIRE(l_speed);
	CHECK(*l_speed == doctest::Approx(4.0));
	CHECK(l_area == doctest::Approx(6000.0));
}
