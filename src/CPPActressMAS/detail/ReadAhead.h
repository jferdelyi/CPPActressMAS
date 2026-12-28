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
#include <initializer_list>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#endif

namespace cam {

	/**
	 * Ask the processor to load the start of an object that is used soon, without waiting for it: with many agents
	 * the next one is seldom in the cache, and its turn would begin by waiting for the memory. A hint: it changes no
	 * value, never fails, and does nothing on an unknown compiler.
	 * @param p_object The object
	 * @param p_bytes How many bytes to load
	 **/
	inline void read_ahead(const void* p_object, const std::size_t p_bytes) {
		constexpr std::size_t l_line = 64;
		const auto* l_start = static_cast<const char*>(p_object);
		for (std::size_t l_offset = 0; l_offset < p_bytes; l_offset += l_line) {
#if defined(__GNUC__) || defined(__clang__)
			__builtin_prefetch(l_start + l_offset);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
			_mm_prefetch(l_start + l_offset, _MM_HINT_T0);
#elif defined(_MSC_VER) && defined(_M_ARM64)
			__prefetch(l_start + l_offset);
#else
			(void) l_start;
#endif
		}
	}

	/**
	 * Ask the processor to load what is around a place in a space: its row, the one before and the one after. The first
	 * and the last rows have no neighbour there: an address outside is ignored by the processor.
	 * @param p_place The place
	 * @param p_row_bytes How many bytes from a row to the next one
	 **/
	inline void read_ahead_around(const void* p_place, const std::size_t p_row_bytes) {
		const auto l_place = reinterpret_cast<std::uintptr_t>(p_place);
		for (const std::uintptr_t l_near: {l_place - p_row_bytes, l_place, l_place + p_row_bytes}) {
			// NOLINTNEXTLINE(performance-no-int-to-ptr): an address that may be outside the space, never read
			read_ahead(reinterpret_cast<const void*>(l_near), 1);
		}
	}

} // namespace cam
