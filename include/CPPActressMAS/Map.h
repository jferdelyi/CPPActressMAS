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

#include <concepts>
#include <cstddef>
#include <iterator>
#include <optional>
#include <ranges>
#include <type_traits>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * What a map gives to go through the boxes around a place: a list of their numbers, such as a vector or a Block.
	 **/
	template<typename Boxes>
	concept ConceptBoxes = std::ranges::input_range<const Boxes> &&
						   std::convertible_to<std::ranges::range_reference_t<const Boxes>, std::size_t> &&
						   std::default_initializable<std::ranges::iterator_t<const Boxes>> && std::movable<Boxes>;

	/**
	 * A map: the geometry of a Space, and all that a new kind of space has to write. It knows nothing of the agents, the
	 * turns nor the threads. It cuts the space in boxes, numbered from 0, where the agents are kept: whoever looks around
	 * reads a few boxes, never all the agents. It never changes.
	 * - `Place`: where an agent stands, a small value that can be compared; with a to_json(), the tools read it;
	 * - `Distance`: how far an agent looks;
	 * - `ONE_EACH`: true if a box holds one agent, which nobody else may enter; false if it holds any number;
	 * - `boxes()`: how many boxes there are;
	 * - `box(place)`: the box of a place;
	 * - `accept(place)`: the place as an agent will have it, or nothing if it is outside. The other functions are only given
	 *   places that come from it;
	 * - `around(place, distance)`: the boxes to read to see that far, each one once (ConceptBoxes). They may hold more than
	 *   what is seen, never less;
	 * - `reaches(from, to, distance)`: true if one sees the other, which stands in one of these boxes.
	 *
	 * It may have a `row()`: how many boxes there are from one to the next below it, if they lie in rows. A turn then reads
	 * the memory ahead.
	 * @snippet usages/HexMap.hpp map
	 **/
	template<typename Map>
	concept ConceptMap =
		std::copy_constructible<Map> && std::copyable<typename Map::Place> &&
		std::default_initializable<typename Map::Place> && std::equality_comparable<typename Map::Place> &&
		std::copyable<typename Map::Distance> && std::default_initializable<typename Map::Distance> &&
		requires(const Map p_map, const typename Map::Place p_place, const typename Map::Distance p_distance) {
			{ std::bool_constant<Map::ONE_EACH>() };
			{ p_map.boxes() } -> std::convertible_to<std::size_t>;
			{ p_map.box(p_place) } -> std::convertible_to<std::size_t>;
			{ p_map.accept(p_place) } -> std::same_as<std::optional<typename Map::Place>>;
			{ p_map.around(p_place, p_distance) } -> ConceptBoxes;
			{ p_map.reaches(p_place, p_place, p_distance) } -> std::convertible_to<bool>;
		};

	class Block;

	namespace detail {
		/**
		 * Goes through the boxes of a look (detail/Walk.h).
		 **/
		template<typename Boxes> class Walk;
	} // namespace detail

	/**
	 * A rectangle of boxes that lie in rows, to go through row after row: what `around` of a map may give (ConceptMap).
	 * @snippet usages/HexMap.hpp map
	 **/
	class Block {
		friend detail::Walk<Block>;

	private:
		std::size_t m_first = 0;
		std::size_t m_columns = 0;
		std::size_t m_rows = 0;
		std::size_t m_row = 0;

	public:
		/**
		 * Goes through the boxes.
		 **/
		class Iterator {
		private:
			std::size_t m_box = 0;
			std::size_t m_row_end = 0;
			std::size_t m_last_end = 0;
			std::size_t m_gap = 0;
			std::size_t m_row = 0;

		public:
			/**
			 * Goes through them once.
			 **/
			using iterator_concept = std::input_iterator_tag;
			/**
			 * Between two boxes.
			 **/
			using difference_type = std::ptrdiff_t;
			/**
			 * The number of a box.
			 **/
			using value_type = std::size_t;

			/**
			 * After the last box.
			 **/
			Iterator() = default;

			/**
			 * The first box.
			 * @param p_first Its number
			 * @param p_columns How many boxes in each row
			 * @param p_rows How many rows
			 * @param p_row How many boxes from one to the next below it
			 **/
			Iterator(const std::size_t p_first, const std::size_t p_columns, const std::size_t p_rows,
					 const std::size_t p_row) :
					m_box(p_first),
					m_row_end(p_first + p_columns),
					m_last_end(p_first + p_columns + p_rows * p_row),
					m_gap(p_row - p_columns),
					m_row(p_row) {}

			/**
			 * The box.
			 * @return Its number
			 **/
			std::size_t operator*() const { return m_box; }

			/**
			 * Go to the next box.
			 * @return This iterator
			 **/
			Iterator& operator++() {
				if (++m_box == m_row_end) {
					m_box += m_gap;
					m_row_end += m_row;
				}
				return *this;
			}

			/**
			 * Go to the next box.
			 **/
			void operator++(int) { ++*this; }

			/**
			 * True after the last box.
			 **/
			bool operator==(std::default_sentinel_t) const { return m_row_end == m_last_end; }
		};

		/**
		 * No box.
		 **/
		Block() = default;

		/**
		 * A rectangle.
		 * @param p_first The number of its first box
		 * @param p_columns How many boxes in each of its rows
		 * @param p_rows How many rows
		 * @param p_row How many boxes from one to the next below it: the length of a row of the map
		 * @snippet usages/HexMap.hpp map
		 **/
		Block(const std::size_t p_first, const std::size_t p_columns, const std::size_t p_rows,
			  const std::size_t p_row) :
				m_first(p_first),
				m_columns(p_columns),
				m_rows(p_columns == 0 ? 0 : p_rows),
				m_row(p_row) {}

		/**
		 * The first box.
		 * @return Where the loop begins
		 * @snippet usages/space.cpp block
		 **/
		[[nodiscard]] Iterator begin() const { return {m_first, m_columns, m_rows, m_row}; }

		/**
		 * After the last box.
		 * @return Where the loop ends
		 * @snippet usages/space.cpp block
		 **/
		[[nodiscard]] std::default_sentinel_t end() const { return {}; }
	};

} // namespace cam
