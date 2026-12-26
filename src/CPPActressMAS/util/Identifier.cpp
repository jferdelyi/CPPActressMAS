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

#include <CPPActressMAS/util/Identifier.h>

#include <array>
#include <bit>
#include <cstdint>
#include <random>
#include <string_view>

namespace {

	constexpr std::string_view HEX_DIGITS = "0123456789abcdef";
	constexpr std::string_view BASE62 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";

	// xoshiro256** (Blackman and Vigna, public domain): 256 bits of state, from 128 bits of the system entropy
	class Generator {
	private:
		std::array<std::uint64_t, 4> m_state{};

	public:
		Generator() {
			std::random_device l_device;
			const auto l_draw = [&] { return (static_cast<std::uint64_t>(l_device()) << 32) | l_device(); };
			const std::uint64_t l_first = l_draw();
			const std::uint64_t l_second = l_draw();
			m_state = {l_first, l_second, l_first ^ 0x9E3779B97F4A7C15ULL, ~l_second};  // never all zero
		}

		std::uint64_t operator()() {
			const std::uint64_t l_result = std::rotl(m_state[1] * 5, 7) * 9;
			const std::uint64_t l_shifted = m_state[1] << 17;
			m_state[2] ^= m_state[0];
			m_state[3] ^= m_state[1];
			m_state[1] ^= m_state[2];
			m_state[0] ^= m_state[3];
			m_state[2] ^= l_shifted;
			m_state[3] = std::rotl(m_state[3], 45);
			return l_result;
		}
	};

	// One generator per thread, seeded once (no random_device per character)
	Generator& generator() {
		thread_local Generator s_generator;
		return s_generator;
	}

} // namespace

std::uint64_t cam::random_bits() {
	return generator()();
}

std::string cam::generate_uuid() {
	auto& l_generator = generator();
	// Version 4 in the high nibble of the third group, variant 10xx at the top of the fourth (RFC 9562)
	const std::uint64_t l_high = (l_generator() & ~0xF000ULL) | 0x4000ULL;
	const std::uint64_t l_low = (l_generator() & ~(3ULL << 62)) | (2ULL << 62);
	std::string l_uuid;
	l_uuid.reserve(36);
	for (unsigned i = 0; i < 32; i++) {
		if (i == 8 || i == 12 || i == 16 || i == 20) {
			l_uuid.push_back('-');
		}
		const std::uint64_t l_word = i < 16 ? l_high : l_low;
		l_uuid.push_back(HEX_DIGITS[(l_word >> (60 - 4 * (i % 16))) & 0xF]);
	}
	return l_uuid;
}

std::string cam::generate_agent_id() {
	auto& l_generator = generator();
	std::string l_id;
	l_id.reserve(AGENT_ID_LENGTH);
	while (l_id.size() < AGENT_ID_LENGTH) {
		std::uint64_t l_bits = l_generator();
		for (int i = 0; i < 10 && l_id.size() < AGENT_ID_LENGTH; i++) {
			// Six bits give 0 to 63: 62 and 63 are dropped so that every character is equally likely
			const auto l_value = static_cast<std::size_t>(l_bits & 63);
			l_bits >>= 6;
			if (l_value < BASE62.size()) {
				l_id.push_back(BASE62[l_value]);
			}
		}
	}
	return l_id;
}
