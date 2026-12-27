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

// A kind of space that CPPActressMAS does not have: a board of hexagons, one agent in each, with the six around it at the
// same distance. A map is all there is to write (Map.h); space.cpp plays on it.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <optional>

#include <CPPActressMAS/Space.h>

namespace usages {

	//! [map]
	// A hexagon: its column, and its row; each row is shifted by half a hexagon to the right of the one above
	struct Hex {
			int m_column = 0;
			int m_row = 0;
			bool operator==(const Hex&) const = default;
	};

	// For the tools, which then show where each agent stands
	inline void to_json(cam::json& p_json, const Hex& p_hex) {
		p_json = {{"x", p_hex.m_column}, {"y", p_hex.m_row}};
	}

	class HexMap {
		public:
			using Place = Hex;
			using Distance = int;  // in hexagons
			static constexpr bool ONE_EACH = true;

			HexMap(const int p_columns, const int p_rows) : m_columns(p_columns), m_rows(p_rows) {}

			// The boxes: one for each hexagon, row after row
			[[nodiscard]] std::size_t boxes() const { return row() * static_cast<std::size_t>(m_rows); }
			[[nodiscard]] std::size_t row() const { return static_cast<std::size_t>(m_columns); }
			[[nodiscard]] std::size_t box(const Hex p_hex) const {
				return static_cast<std::size_t>(p_hex.m_row) * row() + static_cast<std::size_t>(p_hex.m_column);
			}

			// Nothing beyond the edges
			[[nodiscard]] std::optional<Hex> accept(const Hex p_hex) const {
				const bool l_is_inside =
					p_hex.m_column >= 0 && p_hex.m_column < m_columns && p_hex.m_row >= 0 && p_hex.m_row < m_rows;
				return l_is_inside ? std::optional(p_hex) : std::nullopt;
			}

			// A rectangle that holds all the hexagons within that distance, and a few more: reaches() leaves them out
			[[nodiscard]] cam::Block around(const Hex p_hex, const int p_distance) const {
				if (p_distance < 0) {
					return {};
				}
				const int l_left = std::max(0, p_hex.m_column - p_distance);
				const int l_right = std::min(m_columns - 1, p_hex.m_column + p_distance);
				const int l_top = std::max(0, p_hex.m_row - p_distance);
				const int l_bottom = std::min(m_rows - 1, p_hex.m_row + p_distance);
				return {box({l_left, l_top}), static_cast<std::size_t>(l_right - l_left + 1),
						static_cast<std::size_t>(l_bottom - l_top + 1), row()};
			}

			// How many steps from one to the other
			[[nodiscard]] bool reaches(const Hex p_from, const Hex p_to, const int p_distance) const {
				const int l_columns = p_to.m_column - p_from.m_column;
				const int l_rows = p_to.m_row - p_from.m_row;
				return (std::abs(l_columns) + std::abs(l_rows) + std::abs(l_columns + l_rows)) / 2 <= p_distance;
			}

		private:
			int m_columns;
			int m_rows;
	};
	//! [map]

}  // namespace usages
