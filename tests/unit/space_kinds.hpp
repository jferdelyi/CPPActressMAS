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

// Three geometries for the same tests (space.cpp, space_parallel.cpp): the cells of a grid, the points of a plane, with
// walls and with joined edges, and the hexagons of the usages, whose map is made with the public headers alone. Each one
// comes with a model: who sees whom, written without a box. To test a map of yours, add its kind here.

#pragma once

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <utility>

#include <CPPActressMAS/Grid.h>
#include <CPPActressMAS/Plane.h>

#include "HexMap.hpp"

namespace kinds {

	using Engine = std::mt19937;

	// The same draws with every standard library; the bias does not matter here
	inline int draw(Engine& p_engine, const int p_low, const int p_high) {
		return p_low + static_cast<int>(p_engine() % static_cast<std::uint32_t>(p_high - p_low + 1));
	}

	struct Badge {
		int m_number = 0;
	};
	inline void to_json(cam::json& p_json, const Badge& p_badge) {
		p_json = {{"number", p_badge.m_number}};
	}

	struct Cells {
		using Space = cam::Grid<Badge>;
		static constexpr const char* NAME = "grid";
		int m_width;
		int m_height;

		explicit Cells(Engine& p_engine) : m_width(draw(p_engine, 1, 9)), m_height(draw(p_engine, 1, 9)) {}
		Space& create(cam::Environment& p_environment) const {
			return p_environment.create_space<Space>(m_width, m_height);
		}
		// Sometimes outside
		cam::Cell place(Engine& p_engine) const { return {draw(p_engine, -1, m_width), draw(p_engine, -1, m_height)}; }
		static int distance(Engine& p_engine) { return draw(p_engine, -1, 11); }
		bool holds(const cam::Cell p_cell) const {
			return p_cell.m_x >= 0 && p_cell.m_y >= 0 && p_cell.m_x < m_width && p_cell.m_y < m_height;
		}
		cam::Cell kept(const cam::Cell p_cell) const { return p_cell; }
		static bool sees(const cam::Cell p_from, const cam::Cell p_to, const int p_distance) {
			return std::abs(p_from.m_x - p_to.m_x) <= p_distance && std::abs(p_from.m_y - p_to.m_y) <= p_distance;
		}
	};

	struct Hexagons {
		using Space = cam::Space<Badge, usages::HexMap>;
		static constexpr const char* NAME = "hexagons";
		int m_columns;
		int m_rows;

		explicit Hexagons(Engine& p_engine) : m_columns(draw(p_engine, 1, 9)), m_rows(draw(p_engine, 1, 9)) {}
		Space& create(cam::Environment& p_environment) const {
			return p_environment.create_space<Space>(usages::HexMap(m_columns, m_rows));
		}
		usages::Hex place(Engine& p_engine) const {
			return {draw(p_engine, -1, m_columns), draw(p_engine, -1, m_rows)};
		}
		static int distance(Engine& p_engine) { return draw(p_engine, -1, 11); }
		bool holds(const usages::Hex p_hex) const {
			return p_hex.m_column >= 0 && p_hex.m_row >= 0 && p_hex.m_column < m_columns && p_hex.m_row < m_rows;
		}
		usages::Hex kept(const usages::Hex p_hex) const { return p_hex; }
		// The steps of a walk: along the diagonal that saves some first, then straight on
		static bool sees(const usages::Hex p_from, const usages::Hex p_to, const int p_distance) {
			int l_columns = p_to.m_column - p_from.m_column;
			int l_rows = p_to.m_row - p_from.m_row;
			int l_steps = 0;
			for (; l_columns > 0 && l_rows < 0; l_columns--, l_rows++) {
				l_steps++;
			}
			for (; l_columns < 0 && l_rows > 0; l_columns++, l_rows--) {
				l_steps++;
			}
			return l_steps + std::abs(l_columns) + std::abs(l_rows) <= p_distance;
		}
	};

	// All in quarters: the sums and the squares are exact, and so is the model on the edge of a circle
	template<cam::Edges EDGES> struct Points {
		using Space = cam::Plane<Badge>;
		static constexpr const char* NAME = EDGES == cam::Edges::Joined ? "joined plane" : "walled plane";
		static constexpr bool IS_JOINED = EDGES == cam::Edges::Joined;
		double m_width;
		double m_height;
		double m_sight;

		explicit Points(Engine& p_engine) :
				m_width(draw(p_engine, 1, 48) / 4.0),
				m_height(draw(p_engine, 1, 48) / 4.0),
				m_sight(draw(p_engine, 1, 32) / 4.0) {}
		Space& create(cam::Environment& p_environment) const {
			return p_environment.create_space<Space>(m_width, m_height, m_sight, EDGES);
		}
		cam::Point place(Engine& p_engine) const {
			return {draw(p_engine, -4, static_cast<int>(m_width * 4.0) + 4) / 4.0,
					draw(p_engine, -4, static_cast<int>(m_height * 4.0) + 4) / 4.0};
		}
		static double distance(Engine& p_engine) { return draw(p_engine, -1, 60) / 4.0; }
		bool holds(const cam::Point p_point) const {
			return IS_JOINED ||
				   (p_point.m_x >= 0.0 && p_point.m_y >= 0.0 && p_point.m_x <= m_width && p_point.m_y <= m_height);
		}
		static double kept(double p_at, const double p_side) {
			while (IS_JOINED && p_at < 0.0) {
				p_at += p_side;
			}
			while (IS_JOINED && p_at >= p_side) {
				p_at -= p_side;
			}
			return p_at;
		}
		cam::Point kept(const cam::Point p_point) const {
			return {kept(p_point.m_x, m_width), kept(p_point.m_y, m_height)};
		}
		// With joined edges, the plane and the eight around it
		bool sees(const cam::Point p_from, const cam::Point p_to, const double p_distance) const {
			const int l_beyond = IS_JOINED ? 1 : 0;
			for (int i = -l_beyond; i <= l_beyond; i++) {
				for (int j = -l_beyond; j <= l_beyond; j++) {
					const double l_x = p_to.m_x + i * m_width - p_from.m_x;
					const double l_y = p_to.m_y + j * m_height - p_from.m_y;
					if (p_distance >= 0.0 && l_x * l_x + l_y * l_y <= p_distance * p_distance) {
						return true;
					}
				}
			}
			return false;
		}
	};
	using Walled = Points<cam::Edges::Walls>;
	using Joined = Points<cam::Edges::Joined>;

	// Runs the function given by the test at each action
	template<typename Space> struct Walker final : cam::Situated<Space> {
		using Base = cam::Situated<Space>;
		using Act = std::function<void(Walker&)>;
		explicit Walker(const int p_number, Act p_act = {}) :
				Base("walker", {p_number}),
				m_number(p_number),
				m_act(std::move(p_act)) {}
		void default_action() override {
			if (m_act) {
				m_act(*this);
			}
		}
		// All those that show a badge, wherever they stand
		auto all() const { return cam::Agent::look<Badge>(); }
		using Base::here;
		using Base::look;
		using Base::move_to;
		using Base::show;
		using Base::space;
		using Base::take_over;
		using Base::turn;
		const int m_number;

	private:
		Act m_act;
	};

}  // namespace kinds
