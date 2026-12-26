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
#include <cstdint>
#include <optional>
#include <ranges>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * Draws numbers at random: the same ones for the same seed, on every platform. An agent has those of its
	 * environment (Agent::random); one built apart draws a series of its own. Used by one thread at a time.
	 **/
	class Random final {
	private:
		/**
		 * Where the series is (SplitMix64).
		 **/
		std::uint64_t m_state;

	public:
		/**
		 * A series.
		 * @param p_seed The seed
		 * @param p_stream The number of the series among those of the seed
		 * @snippet usages/random.cpp own
		 **/
		explicit Random(const std::uint64_t p_seed = 0, const std::uint64_t p_stream = 0) :
				m_state((p_seed * 0x9E3779B97F4A7C15ULL) ^ ((p_stream + 1) * 0xD1B54A32D192ED03ULL)) {}

		/**
		 * The next 64 bits.
		 * @return Any number
		 * @snippet usages/random.cpp own
		 **/
		std::uint64_t next() {
			m_state += 0x9E3779B97F4A7C15ULL;
			std::uint64_t l_mixed = m_state;
			l_mixed = (l_mixed ^ (l_mixed >> 30)) * 0xBF58476D1CE4E5B9ULL;
			l_mixed = (l_mixed ^ (l_mixed >> 27)) * 0x94D049BB133111EBULL;
			return l_mixed ^ (l_mixed >> 31);
		}

		/**
		 * An integer.
		 * @param p_count How many values there are, at least one
		 * @return From 0 to p_count - 1
		 * @snippet usages/random.cpp draws
		 **/
		int below(const int p_count) {
			return static_cast<int>(((next() >> 32) * static_cast<std::uint64_t>(p_count)) >> 32);
		}

		/**
		 * A number.
		 * @param p_low The lowest value
		 * @param p_high The value it stays under
		 * @return From p_low, included, to p_high, excluded
		 * @snippet usages/random.cpp draws
		 **/
		double between(const double p_low, const double p_high) {
			return p_low + ((p_high - p_low) * (static_cast<double>(next() >> 11) * 0x1.0p-53));
		}

		/**
		 * True now and then.
		 * @param p_probability How often: 0 for never, 1 for always
		 * @return True or false
		 * @snippet usages/random.cpp draws
		 **/
		bool chance(const double p_probability) { return between(0.0, 1.0) < p_probability; }

		/**
		 * One of a list.
		 * @param p_list The list: a vector, an array
		 * @return A copy of one of them, or nothing when the list is empty
		 * @snippet usages/random.cpp draws
		 **/
		template<std::ranges::random_access_range List>
		std::optional<std::ranges::range_value_t<List>> pick(const List& p_list) {
			const auto l_size = static_cast<int>(std::ranges::size(p_list));
			if (l_size == 0) {
				return std::nullopt;
			}
			return std::ranges::begin(p_list)[below(l_size)];
		}
	};

} // namespace cam
