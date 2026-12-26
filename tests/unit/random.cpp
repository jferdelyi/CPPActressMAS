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

// The draws of a simulation (Random, Environment::random, Agent::random): the same ones for the same seed on every
// platform, each value within its bounds and as often as the others, the same run again in the Sequential modes, a
// series per thread in Parallel mode.

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	using Mode = cam::EnvironmentMasMode;

	// Draws once per turn, and keeps what it drew
	struct Drawer final : cam::Agent {
		explicit Drawer(const std::string& p_name) : Agent(p_name) {}
		void default_action() override { m_drawn.push_back(random().next()); }
		std::uint64_t draw_now() { return random().next(); }
		std::vector<std::uint64_t> m_drawn;
	};

	// What ten agents draw in ten turns
	std::vector<std::uint64_t> drawn(const Mode p_mode, const unsigned int p_seed) {
		cam::Environment l_environment({.m_turns = 11, .m_mode = p_mode, .m_seed = p_seed});
		std::vector<std::shared_ptr<Drawer>> l_agents;
		for (int i = 0; i < 10; i++) {
			l_agents.push_back(std::make_shared<Drawer>("d" + std::to_string(i)));
			l_environment.add(l_agents.back());
		}
		l_environment.start();
		std::vector<std::uint64_t> l_drawn;
		for (const auto& l_agent: l_agents) {
			l_drawn.insert(l_drawn.end(), l_agent->m_drawn.begin(), l_agent->m_drawn.end());
		}
		return l_drawn;
	}

} // namespace

TEST_CASE("the same numbers on every platform") {
	cam::Random l_first(42);
	cam::Random l_second(42, 1);
	CHECK(l_first.next() == 11435142195415794306ULL);
	CHECK(l_first.next() == 16973795844016449921ULL);
	CHECK(l_second.next() == 2785648228622105171ULL);
	CHECK(cam::Random(42).below(1000) == 619);
	CHECK(cam::Random(42).between(0.0, 1.0) == doctest::Approx(0.61990030054752321).epsilon(1e-15));
}

TEST_CASE("each value is within its bounds, and comes as often as the others") {
	cam::Random l_random(3);
	std::array<int, 6> l_faces{};
	int l_true = 0;
	for (int i = 0; i < 60000; i++) {
		const int l_face = l_random.below(6);
		REQUIRE(l_face >= 0);
		REQUIRE(l_face < 6);
		l_faces[static_cast<std::size_t>(l_face)]++;
		const double l_number = l_random.between(-2.0, 3.0);
		REQUIRE(l_number >= -2.0);
		REQUIRE(l_number < 3.0);
		l_true += l_random.chance(0.25) ? 1 : 0;
		REQUIRE_FALSE(l_random.chance(0.0));
		REQUIRE(l_random.chance(1.0));
		REQUIRE(l_random.below(1) == 0);
	}
	for (const int l_count: l_faces) {
		CHECK(l_count > 9500);
		CHECK(l_count < 10500);
	}
	CHECK(l_true > 14400);
	CHECK(l_true < 15600);
}

TEST_CASE("one of a list, or nothing") {
	cam::Random l_random(5);
	CHECK_FALSE(l_random.pick(std::vector<int>{}));
	const std::vector<std::string> l_names = {"a", "b", "c"};
	std::set<std::string> l_picked;
	for (int i = 0; i < 100; i++) {
		l_picked.insert(l_random.pick(l_names).value());
	}
	CHECK(l_picked.size() == 3);
}

TEST_CASE("the Sequential modes draw the same again for the same seed, and others for another seed") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom}) {
		CHECK(drawn(l_mode, 1) == drawn(l_mode, 1));
		CHECK(drawn(l_mode, 1) != drawn(l_mode, 2));
	}
}

TEST_CASE("in Parallel mode no draw comes twice, whatever the thread") {
	const std::vector<std::uint64_t> l_drawn = drawn(Mode::Parallel, 1);
	CHECK(l_drawn.size() == 100);
	CHECK(std::set<std::uint64_t>(l_drawn.begin(), l_drawn.end()).size() == 100);
}

TEST_CASE("an agent that is in no environment yet has no draws, and is told so") {
	Drawer l_agent("early");
	CHECK_THROWS_AS((void) l_agent.draw_now(), std::logic_error);
}
