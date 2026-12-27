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
#include <iterator>

/**
 * CPPActressMAS
 **/
namespace cam::detail {

	/**
	 * Some boxes in a line of a plane: the first one, and how many. On joined edges, the line goes on at 0.
	 **/
	struct Line {
		std::size_t m_first = 0;
		std::size_t m_count = 0;
	};

	/**
	 * A rectangle of boxes that may go on beyond an edge.
	 **/
	class Window final {
	private:
		Line m_columns;
		Line m_rows;
		std::size_t m_width = 0;
		std::size_t m_height = 0;

	public:
		/**
		 * Goes through the boxes once, row after row.
		 **/
		class Iterator {
		private:
			Line m_columns;
			std::size_t m_width = 0;
			std::size_t m_height = 0;
			std::size_t m_x = 0;
			std::size_t m_y = 0;
			std::size_t m_columns_left = 0;
			std::size_t m_rows_left = 0;

		public:
			using iterator_concept = std::input_iterator_tag;
			using difference_type = std::ptrdiff_t;
			using value_type = std::size_t;

			Iterator() = default;
			explicit Iterator(const Window& p_window) :
					m_columns(p_window.m_columns),
					m_width(p_window.m_width),
					m_height(p_window.m_height),
					m_x(p_window.m_columns.m_first),
					m_y(p_window.m_rows.m_first),
					m_columns_left(p_window.m_columns.m_count),
					m_rows_left(p_window.m_rows.m_count) {}

			std::size_t operator*() const { return m_y * m_width + m_x; }
			Iterator& operator++() {
				if (--m_columns_left != 0) {
					m_x = m_x + 1 < m_width ? m_x + 1 : 0;
				} else {
					m_columns_left = m_columns.m_count;
					m_x = m_columns.m_first;
					m_y = m_y + 1 < m_height ? m_y + 1 : 0;
					m_rows_left--;
				}
				return *this;
			}
			void operator++(int) { ++*this; }
			bool operator==(std::default_sentinel_t) const { return m_rows_left == 0; }
		};

		Window() = default;
		Window(const Line p_columns, const Line p_rows, const std::size_t p_width, const std::size_t p_height) :
				m_columns(p_columns),
				m_rows(p_rows),
				m_width(p_width),
				m_height(p_height) {}

		[[nodiscard]] Iterator begin() const { return Iterator(*this); }
		[[nodiscard]] std::default_sentinel_t end() const { return {}; }
	};

} // namespace cam::detail
