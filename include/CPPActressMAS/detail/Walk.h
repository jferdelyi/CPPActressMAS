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

#include <cstddef>
#include <ranges>

#include <CPPActressMAS/Map.h>

namespace cam {
	template<typename S> class Situated;
}

/**
 * CPPActressMAS
 **/
namespace cam::detail {

	/**
	 * Goes through the boxes that a map gave: the loop of a look, the hottest of all.
	 **/
	template<typename Boxes> class Walk {
	private:
		std::ranges::iterator_t<const Boxes> m_box{};
		std::ranges::sentinel_t<const Boxes> m_end{};

	public:
		/**
		 * Go to the first box.
		 * @param p_boxes The boxes, kept by the caller
		 * @return False if there is none
		 **/
		bool start(const Boxes& p_boxes) {
			m_box = std::ranges::begin(p_boxes);
			m_end = std::ranges::end(p_boxes);
			return !(m_box == m_end);
		}

		/**
		 * Go to the next box.
		 * @return False after the last one
		 **/
		bool next() { return !(++m_box == m_end); }

		/**
		 * The box.
		 * @return Its number
		 **/
		[[nodiscard]] std::size_t box() const { return static_cast<std::size_t>(*m_box); }
	};

	/**
	 * The same for a rectangle: one question for each box, and a second one only at the end of a row.
	 **/
	template<> class Walk<Block> {
	private:
		std::size_t m_box = 0;
		std::size_t m_row_end = 0;
		std::size_t m_rows = 0;
		std::size_t m_columns = 0;
		std::size_t m_row = 0;

	public:
		/**
		 * Go to the first box.
		 * @param p_block The rectangle
		 * @return False if it is empty
		 **/
		bool start(const Block& p_block) {
			m_box = p_block.m_first;
			m_row_end = p_block.m_first + p_block.m_columns;
			m_rows = p_block.m_rows;
			m_columns = p_block.m_columns;
			m_row = p_block.m_row;
			return m_rows != 0;
		}

		/**
		 * Go to the next box.
		 * @return False after the last one
		 **/
		bool next() {
			if (++m_box == m_row_end) {
				if (--m_rows == 0) {
					return false;
				}
				m_row_end += m_row;
				m_box = m_row_end - m_columns;
			}
			return true;
		}

		/**
		 * The box.
		 * @return Its number
		 **/
		[[nodiscard]] std::size_t box() const { return m_box; }
	};

	/**
	 * The space where agents of a class stand, from the Situated it derives from.
	 **/
	template<typename S> S* space_of(const Situated<S>*);

} // namespace cam::detail
