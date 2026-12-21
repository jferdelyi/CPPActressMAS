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

// Order of a ConcurrentDictionary<string, ...> of .NET, the order of the agents of a parallel environment in the C#:
// every hash and every scenario of tests/unit/vectors/order/concurrent-dictionary.txt, produced by
// Examples/tests/tools/csharp-ref (OrderVectors, the original EnvironmentMas on .NET 10, one run per processor count),
// is replayed and compared; then the names the C# refuses (duplicates, invalid UTF-8).

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <CPPActressMAS/detail/DotnetConcurrentOrder.h>

namespace {

	// One scenario of the vectors: its operations ("+name", "-name") and the expected order, on a machine of m_processors
	struct Scenario {
		std::size_t m_processors = 0;
		std::string m_title;
		std::vector<std::string> m_operations;
		std::vector<std::string> m_order;
	};

	// A hash of the vectors: name and value
	struct Hash {
		std::string m_name;
		std::int32_t m_value = 0;
	};

	struct Vectors {
		std::vector<Hash> m_hashes;
		std::vector<Scenario> m_scenarios;
	};

	// The UTF-8 of a name written by the vectors: \uXXXX are UTF-16 code units, a surrogate pair gives one code point
	std::string unescape(const std::string& p_text) {
		std::vector<std::uint32_t> l_units;
		for (std::size_t i = 0; i < p_text.size();) {
			if (p_text[i] == '\\') {
				l_units.push_back(static_cast<std::uint32_t>(std::stoul(p_text.substr(i + 2, 4), nullptr, 16)));
				i += 6;
			} else {
				l_units.push_back(static_cast<unsigned char>(p_text[i]));
				i++;
			}
		}
		std::string l_utf8;
		for (std::size_t i = 0; i < l_units.size(); i++) {
			std::uint32_t l_code = l_units[i];
			if (l_code >= 0xD800 && l_code < 0xDC00 && i + 1 < l_units.size()) {
				l_code = 0x10000 + ((l_code - 0xD800) << 10) + (l_units[++i] - 0xDC00);
			}
			if (l_code < 0x80) {
				l_utf8 += static_cast<char>(l_code);
			} else if (l_code < 0x800) {
				l_utf8 += static_cast<char>(0xC0 | (l_code >> 6));
				l_utf8 += static_cast<char>(0x80 | (l_code & 0x3F));
			} else if (l_code < 0x10000) {
				l_utf8 += static_cast<char>(0xE0 | (l_code >> 12));
				l_utf8 += static_cast<char>(0x80 | ((l_code >> 6) & 0x3F));
				l_utf8 += static_cast<char>(0x80 | (l_code & 0x3F));
			} else {
				l_utf8 += static_cast<char>(0xF0 | (l_code >> 18));
				l_utf8 += static_cast<char>(0x80 | ((l_code >> 12) & 0x3F));
				l_utf8 += static_cast<char>(0x80 | ((l_code >> 6) & 0x3F));
				l_utf8 += static_cast<char>(0x80 | (l_code & 0x3F));
			}
		}
		return l_utf8;
	}

	std::vector<std::string> words(const std::string& p_line) {
		std::istringstream l_stream(p_line);
		std::vector<std::string> l_words;
		for (std::string l_word; l_stream >> l_word;) {
			l_words.push_back(l_word);
		}
		return l_words;
	}

	Vectors read_vectors() {
		std::ifstream l_file(std::string(CAM_VECTORS_DIR) + "/order/concurrent-dictionary.txt");
		REQUIRE(l_file.good());
		Vectors l_vectors;
		std::size_t l_processors = 0;
		for (std::string l_line; std::getline(l_file, l_line);) {
			const std::vector<std::string> l_words = words(l_line);
			if (l_words.empty() || l_words[0] == "#") {
				continue;
			}
			if (l_words[0] == "procs") {
				l_processors = std::stoul(l_words[1]);
			} else if (l_words[0] == "hash") {
				l_vectors.m_hashes.push_back({unescape(l_words[1]), static_cast<std::int32_t>(std::stol(l_words[2]))});
			} else if (l_words[0] == "scenario") {
				l_vectors.m_scenarios.push_back({l_processors, l_words[1], {}, {}});
			} else if (l_words[0] == "ops") {
				l_vectors.m_scenarios.back().m_operations.assign(l_words.begin() + 1, l_words.end());
			} else if (l_words[0] == "order") {
				for (auto l_it = l_words.begin() + 1; l_it != l_words.end(); ++l_it) {
					l_vectors.m_scenarios.back().m_order.push_back(unescape(*l_it));
				}
			}
		}
		return l_vectors;
	}

	// The order of the table after the operations of a scenario
	std::vector<std::string> replay(const Scenario& p_scenario, bool* p_randomized = nullptr) {
		cam::DotnetConcurrentOrder<int> l_table(p_scenario.m_processors);
		for (const std::string& l_operation: p_scenario.m_operations) {
			const std::string l_name = unescape(l_operation.substr(1));
			if (l_operation[0] == '+') {
				l_table.add(l_name, 0);
			} else {
				CHECK(l_table.remove(l_name, [](int) { return true; }));
			}
		}
		std::vector<std::string> l_order;
		l_table.for_each([&l_order](const std::string& p_name, int) { l_order.push_back(p_name); });
		CHECK(l_order.size() == l_table.size());
		if (p_randomized) {
			*p_randomized = l_table.is_randomized();
		}
		return l_order;
	}

	// The first p_count names "agent<n>" of one bucket of a table of 37 buckets
	std::vector<std::string> same_bucket(const std::size_t p_count) {
		std::vector<std::vector<std::string>> l_buckets(37);
		for (int i = 0;; i++) {
			std::string l_name = "agent" + std::to_string(i);
			auto& l_names = l_buckets[cam::dotnet_string_hash(l_name) % 37];
			l_names.push_back(std::move(l_name));
			if (l_names.size() == p_count) {
				return l_names;
			}
		}
	}

	// The values of a table, in its order
	std::vector<int> values(const cam::DotnetConcurrentOrder<int>& p_table) {
		std::vector<int> l_values;
		p_table.for_each([&l_values](const std::string&, const int p_value) { l_values.push_back(p_value); });
		return l_values;
	}

	// Remove the entry of this value, keeping its place
	cam::DotnetConcurrentOrder<int>::Place take(cam::DotnetConcurrentOrder<int>& p_table, const std::string& p_name,
												const int p_value) {
		cam::DotnetConcurrentOrder<int>::Place l_place;
		const auto l_is = [p_value](const int p_entry) { return p_entry == p_value; };
		CHECK(p_table.remove(p_name, cam::dotnet_string_hash(p_name), l_is, nullptr, &l_place));
		return l_place;
	}
}

TEST_CASE("the hash of a name is the non-randomized string hash of .NET") {
	const Vectors l_vectors = read_vectors();
	REQUIRE(l_vectors.m_hashes.size() == 56);
	for (const Hash& l_hash: l_vectors.m_hashes) {
		CAPTURE(l_hash.m_name);
		CHECK(static_cast<std::int32_t>(cam::dotnet_string_hash(l_hash.m_name)) == l_hash.m_value);
	}
}

TEST_CASE("the order of the dictionary of the C# for every scenario and every processor count") {
	const Vectors l_vectors = read_vectors();
	REQUIRE(l_vectors.m_scenarios.size() == 24);
	for (const Scenario& l_scenario: l_vectors.m_scenarios) {
		CAPTURE(l_scenario.m_title);
		CAPTURE(l_scenario.m_processors);
		bool l_randomized = false;
		std::vector<std::string> l_order = replay(l_scenario, &l_randomized);
		if (l_scenario.m_title == "collide-random") {
			// More than 100 nodes in a bucket: .NET falls back to a hash drawn per process, only the set is common
			CHECK(l_randomized);
			std::vector<std::string> l_expected = l_scenario.m_order;
			std::sort(l_order.begin(), l_order.end());
			std::sort(l_expected.begin(), l_expected.end());
			CHECK(l_order == l_expected);
		} else {
			CHECK_FALSE(l_randomized);
			CHECK(l_order == l_scenario.m_order);
		}
	}
}

TEST_CASE("the table starts with 37 buckets and grows as the dictionary") {
	CHECK(cam::dotnet_prime(31) == 37);
	CHECK(cam::dotnet_prime(2 * 7199369) == 14398753);  // beyond the table: computed, (p - 1) % 101 != 0
}

TEST_CASE("names the dictionary of the C# refuses") {
	SUBCASE("a name added twice gives two entries, the last added first in their bucket") {
		cam::DotnetConcurrentOrder<int> l_table(4);
		l_table.add("worker", 1);
		l_table.add("other", 0);
		l_table.add("worker", 2);
		std::vector<int> l_workers;
		l_table.for_each([&l_workers](const std::string& p_name, const int p_value) {
			if (p_name == "worker") {
				l_workers.push_back(p_value);
			}
		});
		CHECK(l_workers == std::vector<int>{2, 1});
		CHECK(l_table.remove("worker", [](const int p_value) { return p_value == 1; }));
		CHECK_FALSE(l_table.remove("worker", [](const int p_value) { return p_value == 1; }));
		CHECK(l_table.size() == 2);
	}
	SUBCASE("an invalid UTF-8 byte counts as U+FFFD") {
		CHECK(cam::dotnet_string_hash("a\xFF"
									  "b") == cam::dotnet_string_hash("a\xEF\xBF\xBD"
																	  "b"));
		CHECK(cam::dotnet_string_hash("\xC3") == cam::dotnet_string_hash("\xEF\xBF\xBD"));
	}
}

TEST_CASE("an entry removed with its place and given back takes it again") {
	const std::vector<std::string> l_names = same_bucket(4);
	const auto l_restore = [](cam::DotnetConcurrentOrder<int>& p_table, const std::string& p_name, const int p_value,
							  const cam::DotnetConcurrentOrder<int>::Place& p_place) {
		p_table.restore(p_name, cam::dotnet_string_hash(p_name), p_value, p_place);
	};
	cam::DotnetConcurrentOrder<int> l_table(4);
	for (int i = 0; i < 3; i++) {
		l_table.add(l_names[i], i + 1);
	}
	REQUIRE(values(l_table) == std::vector<int>{3, 2, 1});  // one bucket, the last added first
	SUBCASE("in the middle of its bucket") {
		const auto l_place = take(l_table, l_names[1], 2);
		l_restore(l_table, l_names[1], 2, l_place);
		CHECK(values(l_table) == std::vector<int>{3, 2, 1});
	}
	SUBCASE("the head of its bucket: an entry added meanwhile stays before it") {
		const auto l_place = take(l_table, l_names[2], 3);
		l_table.add(l_names[3], 4);
		l_restore(l_table, l_names[2], 3, l_place);
		CHECK(values(l_table) == std::vector<int>{4, 3, 2, 1});  // add() would give 3 4 2 1
	}
	SUBCASE("the last of its bucket: after the entry before it") {
		const auto l_place = take(l_table, l_names[0], 1);
		l_table.add(l_names[3], 4);
		l_restore(l_table, l_names[0], 1, l_place);
		CHECK(values(l_table) == std::vector<int>{4, 3, 2, 1});  // add() would give 1 4 3 2
	}
	SUBCASE("the node of its neighbour filled by another entry is not taken for it") {
		const auto l_place = take(l_table, l_names[1], 2);  // between 3 and 1
		CHECK(l_table.remove(l_names[0], [](const int p_entry) { return p_entry == 1; }));
		l_table.add(l_names[3], 4);  // in the node of 1
		l_restore(l_table, l_names[1], 2, l_place);
		CHECK(values(l_table) == std::vector<int>{4, 3, 2});  // after 3, not before the node of 1
	}
	SUBCASE("its neighbours gone: at the head, as add()") {
		const auto l_place = take(l_table, l_names[1], 2);
		CHECK(l_table.remove(l_names[0], [](int) { return true; }));
		CHECK(l_table.remove(l_names[2], [](int) { return true; }));
		l_table.add(l_names[3], 4);
		l_restore(l_table, l_names[1], 2, l_place);
		CHECK(values(l_table) == std::vector<int>{2, 4});
	}
	SUBCASE("the buckets made again since: as add()") {
		cam::DotnetConcurrentOrder<int> l_twin(4);
		for (int i = 0; i < 3; i++) {
			l_twin.add(l_names[i], i + 1);
		}
		const auto l_place = take(l_table, l_names[1], 2);
		CHECK(l_twin.remove(l_names[1], [](int) { return true; }));
		for (int i = 0; i < 200; i++) {  // more than 37 entries for one of the 4 locks: the table grows
			l_table.add("fill" + std::to_string(i), 100 + i);
			l_twin.add("fill" + std::to_string(i), 100 + i);
		}
		l_restore(l_table, l_names[1], 2, l_place);
		l_twin.add(l_names[1], 2);
		CHECK(values(l_table) == values(l_twin));
		CHECK(l_table.size() == 203);
	}
}
