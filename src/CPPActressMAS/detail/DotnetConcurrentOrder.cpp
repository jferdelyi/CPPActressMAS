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

#include <CPPActressMAS/detail/DotnetConcurrentOrder.h>

#include <array>
#include <bit>
#include <random>

namespace {
	// UTF-16 code units of a UTF-8 name, as .NET decodes it: a byte that starts no valid sequence becomes U+FFFD. Written
	// to p_units, room for p_name.size() units at least (never more units than bytes); returns their number
	std::size_t utf16_units(const std::string_view p_name, std::uint16_t* p_units) {
		std::size_t l_count = 0;
		const auto l_push = [&l_count, p_units](const std::uint32_t p_unit) {
			p_units[l_count++] = static_cast<std::uint16_t>(p_unit);
		};
		std::size_t l_index = 0;
		while (l_index < p_name.size()) {
			const auto l_byte = static_cast<unsigned char>(p_name[l_index]);
			std::size_t l_length = 0;
			std::uint32_t l_code = 0;
			std::uint32_t l_min = 0;
			if (l_byte < 0x80) {
				l_length = 1;
				l_code = l_byte;
			} else if (l_byte >= 0xC2 && l_byte < 0xE0) {
				l_length = 2;
				l_code = l_byte & 0x1Fu;
				l_min = 0x80;
			} else if (l_byte >= 0xE0 && l_byte < 0xF0) {
				l_length = 3;
				l_code = l_byte & 0x0Fu;
				l_min = 0x800;
			} else if (l_byte >= 0xF0 && l_byte < 0xF5) {
				l_length = 4;
				l_code = l_byte & 0x07u;
				l_min = 0x10000;
			}
			bool l_valid = l_length != 0 && l_index + l_length <= p_name.size();
			for (std::size_t i = 1; l_valid && i < l_length; i++) {
				const auto l_next = static_cast<unsigned char>(p_name[l_index + i]);
				l_valid = (l_next & 0xC0u) == 0x80u;
				l_code = (l_code << 6) | (l_next & 0x3Fu);
			}
			l_valid = l_valid && l_code >= l_min && l_code <= 0x10FFFF && (l_code < 0xD800 || l_code > 0xDFFF);
			if (!l_valid) {
				l_push(0xFFFD);
				l_index++;
				continue;
			}
			if (l_code >= 0x10000) {
				l_code -= 0x10000;
				l_push(0xD800 + (l_code >> 10));
				l_push(0xDC00 + (l_code & 0x3FFu));
			} else {
				l_push(l_code);
			}
			l_index += l_length;
		}
		return l_count;
	}

	// String.GetNonRandomizedHashCode: two djb2 accumulators over the 32-bit words of the units, read past the end up to
	// the terminating null of a .NET string
	std::uint32_t hash_units(const std::string_view p_name, const std::uint32_t p_start) {
		// On the stack for a usual name; the terminating null and the words read past it are zeros
		std::array<std::uint16_t, 68> l_stack{};
		std::vector<std::uint16_t> l_heap;
		std::uint16_t* l_units = l_stack.data();
		if (p_name.size() + 4 > l_stack.size()) {
			l_heap.assign(p_name.size() + 4, 0);
			l_units = l_heap.data();
		}
		const auto l_count = static_cast<std::ptrdiff_t>(utf16_units(p_name, l_units));
		std::uint32_t l_hash1 = p_start;
		std::uint32_t l_hash2 = p_start;
		std::size_t l_word = 0;
		const auto l_read = [l_units](const std::size_t p_word) {
			return static_cast<std::uint32_t>(l_units[2 * p_word]) |
				   (static_cast<std::uint32_t>(l_units[2 * p_word + 1]) << 16);
		};
		std::ptrdiff_t l_length = l_count;
		while (l_length > 2) {
			l_length -= 4;
			l_hash1 = (std::rotl(l_hash1, 5) + l_hash1) ^ l_read(l_word);
			l_hash2 = (std::rotl(l_hash2, 5) + l_hash2) ^ l_read(l_word + 1);
			l_word += 2;
		}
		if (l_length > 0) {
			l_hash2 = (std::rotl(l_hash2, 5) + l_hash2) ^ l_read(l_word);
		}
		return l_hash1 + l_hash2 * 1566083941u;
	}

	// The primes of HashHelpers
	constexpr std::array<std::size_t, 72> s_primes{
		3,      7,       11,      17,      23,      29,      37,      47,      59,      71,      89,      107,
		131,    163,     197,     239,     293,     353,     431,     521,     631,     761,     919,     1103,
		1327,   1597,    1931,    2333,    2801,    3371,    4049,    4861,    5839,    7013,    8419,    10103,
		12143,  14591,   17519,   21023,   25229,   30293,   36353,   43627,   52361,   62851,   75431,   90523,
		108631, 130363,  156437,  187751,  225307,  270371,  324449,  389357,  467237,  560689,  672827,  807403,
		968897, 1162687, 1395263, 1674319, 2009191, 2411033, 2893249, 3471899, 4166287, 4999559, 5999471, 7199369};

	// True if the number is prime, as HashHelpers.IsPrime of .NET
	bool is_prime(const std::size_t p_candidate) {
		if ((p_candidate & 1u) == 0) {
			return p_candidate == 2;
		}
		for (std::size_t l_divisor = 3; l_divisor * l_divisor <= p_candidate; l_divisor += 2) {
			if (p_candidate % l_divisor == 0) {
				return false;
			}
		}
		return true;
	}
}

std::uint32_t cam::dotnet_string_hash(const std::string_view p_name) {
	return hash_units(p_name, (5381u << 16) + 5381u);
}

std::uint32_t cam::dotnet_randomized_string_hash(const std::string_view p_name) {
	// Drawn once per process, as the seed of the randomized hash of .NET
	static const std::uint32_t s_seed = [] {
		std::random_device l_device;
		return static_cast<std::uint32_t>(l_device());
	}();
	return hash_units(p_name, s_seed);
}

std::size_t cam::dotnet_prime(const std::size_t p_min) {
	for (const std::size_t l_prime: s_primes) {
		if (l_prime >= p_min) {
			return l_prime;
		}
	}
	for (std::size_t l_candidate = p_min | 1u;; l_candidate += 2) {
		if (is_prime(l_candidate) && (l_candidate - 1) % 101 != 0) {
			return l_candidate;
		}
	}
}
