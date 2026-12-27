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


#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>

#include <CPPActressMAS/Space.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * A cell of a grid: its column and its row, from 0.
	 * @snippet 13-game-of-life/GameOfLife.hpp grid
	 **/
	struct Cell {
		/**
		 * The column.
		 **/
		int m_x = 0;

		/**
		 * The row.
		 **/
		int m_y = 0;

		/**
		 * Compare two cells: by column, then by row.
		 **/
		auto operator<=>(const Cell&) const = default;

		/**
		 * True for the same cell. Both numbers at once: two cells near each other have the same column half of the time,
		 * which the processor cannot guess.
		 **/
		bool operator==(const Cell& p_other) const {
			return std::bit_cast<std::uint64_t>(*this) == std::bit_cast<std::uint64_t>(p_other);
		}

		/**
		 * Write a cell in JSON, for a message or for the tools: {"x": 3, "y": 5}.
		 **/
		friend void to_json(json& p_json, const Cell& p_cell) { p_json = {{"x", p_cell.m_x}, {"y", p_cell.m_y}}; }
	};

	/**
	 * Some of the four cells beside another one: a list to go through, or to draw from (Random::pick).
	 * @snippet 14-predator-prey/PredatorPrey.hpp walk
	 **/
	class Cells {
	private:
		/**
		 * The cells, then unused ones.
		 **/
		std::array<Cell, 4> m_cells{};

		/**
		 * How many there are.
		 **/
		std::size_t m_size = 0;

	public:
		/**
		 * Add a cell, the fourth at most.
		 * @param p_cell The cell
		 * @snippet usages/grid.cpp cells
		 **/
		void push_back(const Cell p_cell) { m_cells.at(m_size++) = p_cell; }

		/**
		 * The first cell.
		 * @return Where the list begins
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] const Cell* begin() const { return m_cells.data(); }

		/**
		 * After the last cell.
		 * @return Where the list ends
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] const Cell* end() const { return m_cells.data() + m_size; }

		/**
		 * How many cells there are.
		 * @return 0 to 4
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] std::size_t size() const { return m_size; }

		/**
		 * True if there is none.
		 * @return True without a cell
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] bool empty() const { return m_size == 0; }
	};

	/**
	 * The geometry of a Grid: a box per cell, row after row, which holds one agent.
	 **/
	class GridMap {
	private:
		int m_width;
		int m_height;

	public:
		/**
		 * An agent stands in a cell.
		 **/
		using Place = Cell;

		/**
		 * It looks that many cells away, on each side: 1 for its cell and the eight around it.
		 **/
		using Distance = int;

		/**
		 * One agent in each cell.
		 **/
		static constexpr bool ONE_EACH = true;

		/**
		 * The cells of a grid.
		 * @param p_width Number of columns
		 * @param p_height Number of rows
		 * @throw std::invalid_argument without a cell
		 * @snippet usages/space.cpp maps
		 **/
		GridMap(const int p_width, const int p_height) : m_width(p_width), m_height(p_height) {
			if (p_width < 1 || p_height < 1) {
				throw std::invalid_argument("a grid has one cell at least");
			}
		}

		/**
		 * How many columns it has.
		 * @return The width
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] int width() const { return m_width; }

		/**
		 * How many rows it has.
		 * @return The height
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] int height() const { return m_height; }

		/**
		 * How many cells it has.
		 * @return The width times the height
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::size_t boxes() const { return row() * static_cast<std::size_t>(m_height); }

		/**
		 * How many cells from one to the next below it.
		 * @return The width
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::size_t row() const { return static_cast<std::size_t>(m_width); }

		/**
		 * The number of a cell.
		 * @param p_cell The cell
		 * @return Its rank, row after row
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::size_t box(const Cell p_cell) const {
			return static_cast<std::size_t>(p_cell.m_y) * row() + static_cast<std::size_t>(p_cell.m_x);
		}

		/**
		 * Whether a cell is in the grid.
		 * @param p_cell The cell
		 * @return The cell, or nothing beyond an edge
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::optional<Cell> accept(const Cell p_cell) const {
			if (p_cell.m_x < 0 || p_cell.m_x >= m_width || p_cell.m_y < 0 || p_cell.m_y >= m_height) {
				return std::nullopt;
			}
			return p_cell;
		}

		/**
		 * The cells around one.
		 * @param p_cell The cell
		 * @param p_distance How far
		 * @return Those of the grid, itself included, row after row
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] Block around(const Cell p_cell, const int p_distance) const {
			if (p_distance < 0) {
				return {};
			}
			const int l_distance = std::min(p_distance, std::max(m_width, m_height));
			const int l_left = std::max(0, p_cell.m_x - l_distance);
			const int l_right = std::min(m_width - 1, p_cell.m_x + l_distance);
			const int l_top = std::max(0, p_cell.m_y - l_distance);
			const int l_bottom = std::min(m_height - 1, p_cell.m_y + l_distance);
			return {box({l_left, l_top}), static_cast<std::size_t>(l_right - l_left + 1),
					static_cast<std::size_t>(l_bottom - l_top + 1), row()};
		}

		/**
		 * True: whoever is in one of these cells is seen.
		 * @return True
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] static constexpr bool reaches(const Cell, const Cell, const int) { return true; }
	};

	/**
	 * A grid of cells where agents stand (Situated), made by Environment::create_space: a Space whose places are cells. A
	 * cell holds one agent, unless the program allows many there.
	 * @tparam View What the others see of an agent
	 * @tparam Ground What a cell is made of, Nothing by default
	 * @snippet 13-game-of-life/GameOfLife.hpp grid
	 **/
	template<typename View, typename Ground = Nothing> class Grid final : public Space<View, GridMap, Ground> {
	public:
		/**
		 * Make a grid: call Environment::create_space, which gives the first two parameters.
		 * @param p_environment The environment
		 * @param p_commons What its agents have in common
		 * @param p_width Number of columns
		 * @param p_height Number of rows
		 * @param p_ground The ground of every cell to begin with
		 * @throw std::invalid_argument without a cell
		 * @snippet 13-game-of-life/GameOfLife.hpp grid
		 **/
		Grid(Environment& p_environment, const detail::Commons& p_commons, const int p_width, const int p_height,
			 const Ground& p_ground = {}) :
				Space<View, GridMap, Ground>(p_environment, p_commons, GridMap(p_width, p_height), p_ground) {}

		/**
		 * How many columns it has.
		 * @return The width
		 * @snippet 16-fire-patrol/FirePatrol.hpp plan
		 **/
		[[nodiscard]] int width() const { return this->map().width(); }

		/**
		 * How many rows it has.
		 * @return The height
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] int height() const { return this->map().height(); }

		/**
		 * The cells above, below, on the left and on the right of a cell that fit a condition.
		 * @param p_cell The cell
		 * @param p_fits The condition: given a cell of the grid, true to keep it
		 * @return Those cells, in this order
		 * @snippet 14-predator-prey/PredatorPrey.hpp eat
		 **/
		template<typename Fits> [[nodiscard]] Cells beside(const Cell p_cell, Fits&& p_fits) const {
			const auto [l_x, l_y] = p_cell;
			Cells l_cells;
			for (const Cell l_cell: {Cell{l_x, l_y - 1}, Cell{l_x, l_y + 1}, Cell{l_x - 1, l_y}, Cell{l_x + 1, l_y}}) {
				if (this->holds(l_cell) && p_fits(l_cell)) {
					l_cells.push_back(l_cell);
				}
			}
			return l_cells;
		}

		/**
		 * The free cells above, below, on the left and on the right of a cell.
		 * @param p_cell The cell
		 * @return Those cells, in this order
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		[[nodiscard]] Cells free_beside(const Cell p_cell) const {
			return beside(p_cell, [this](const Cell p_beside) { return this->is_free(p_beside); });
		}
	};

} // namespace cam
