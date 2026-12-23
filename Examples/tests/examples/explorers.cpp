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

// The explorers of the example 15-explorers, without their window: every sample reaches the base, nobody shares a cell
// away from it, and the rules of an explorer win in their order.

#include <doctest/doctest.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

#include <Explorers.hpp>

namespace {

	constexpr int c_turns = 20000;  // far more than they need

	// Looks at the map at the end of each turn
	class WatchedEnvironment final : public cam::Environment {
		private:
			const mars::Map& m_map;
			int m_samples;

		public:
			int m_turns = 0;
			int m_shared = 0;  // times two explorers were on one cell away from the base
			int m_lost = 0;    // times the samples on the ground, carried and returned did not add up

			WatchedEnvironment(const mars::Map& p_map, const cam::EnvironmentMasMode p_mode) :
					Environment({.m_turns = c_turns, .m_mode = p_mode, .m_seed = 1}),
					m_map(p_map),
					m_samples(static_cast<int>(p_map.picture().m_samples.size())) {}

			void turn_finished(int) override {
				m_turns++;
				const mars::Picture l_picture = m_map.picture();
				std::map<mars::Place, int> l_there;
				int l_carried = 0;
				for (const auto& [l_name, l_rover]: l_picture.m_rovers) {
					l_carried += l_rover.m_carrying ? 1 : 0;
					if (l_rover.m_place != l_picture.m_base && ++l_there[l_rover.m_place] > 1) {
						m_shared++;
					}
				}
				if (static_cast<int>(l_picture.m_samples.size()) + l_carried + l_picture.m_returned != m_samples) {
					m_lost++;
				}
			}
	};

	// Plays the planet: gives an explorer what it perceives, one perception after the other, and keeps what it asks
	class Script final : public cam::Agent {
		private:
			std::vector<json> m_perceptions;
			std::vector<json>& m_asked;

		public:
			Script(std::vector<json> p_perceptions, std::vector<json>& p_asked) :
					Agent("planet"),
					m_perceptions(std::move(p_perceptions)),
					m_asked(p_asked) {}

			void action(const cam::MessagePointer& p_message) override {
				m_asked.push_back(p_message->as_json());
				if (m_asked.size() > m_perceptions.size()) {
					get_environment()->stop();
					return;
				}
				send(p_message->get_sender(), m_perceptions[m_asked.size() - 1]);
			}
	};

	json seen(const int p_x, const int p_y, const bool p_blocked, const bool p_carrying, const bool p_sample) {
		return {{"x", p_x}, {"y", p_y}, {"blocked", p_blocked}, {"carrying", p_carrying}, {"sample", p_sample}};
	}

} // namespace

TEST_CASE("every sample reaches the base, whatever the order of the agents of a turn") {
	for (const auto l_mode: {cam::EnvironmentMasMode::Parallel, cam::EnvironmentMasMode::Sequential,
							 cam::EnvironmentMasMode::SequentialRandom}) {
		CAPTURE(static_cast<int>(l_mode));
		mars::Map l_map(11, 10, 1);
		WatchedEnvironment l_environment(l_map, l_mode);
		mars::populate(l_environment, l_map, 5);
		l_environment.start();
		CHECK(l_map.picture().m_returned == 10);
		CHECK(l_map.picture().m_samples.empty());
		CHECK(l_environment.m_turns < c_turns);  // the planet ended it
		CHECK(l_environment.m_shared == 0);
		CHECK(l_environment.m_lost == 0);
	}
}

TEST_CASE("the first rule that fits wins") {
	std::vector<json> l_asked;
	cam::Environment l_environment({.m_turns = 100});
	l_environment.set_global_data("base", json{{"x", 5}, {"y", 5}});
	l_environment.add<Script>(
		std::vector<json>{
			seen(5, 5, true, true, true),    // an obstacle, at the base with a sample: it changes direction
			seen(5, 5, false, true, true),   // at the base with a sample: it drops it
			seen(2, 4, false, true, true),  // away with a sample, on another one: it goes home, along the longer way
			seen(6, 9, false, true, false),  // the same, from the other side
			seen(2, 4, false, false, true),  // on a sample: it takes it
			seen(2, 4, false, false, false)  // nothing: it wanders
		},
		l_asked);
	l_environment.add<mars::Explorer>("explorer", 1u);
	l_environment.start();
	REQUIRE(l_asked.size() == 7);
	CHECK(l_asked[0]["do"] == "go");
	CHECK(l_asked[1]["do"] == "go");
	CHECK(l_asked[2] == json{{"do", "drop"}});
	CHECK(l_asked[3] == json{{"do", "go"}, {"dx", 1}, {"dy", 0}});
	CHECK(l_asked[4] == json{{"do", "go"}, {"dx", 0}, {"dy", -1}});
	CHECK(l_asked[5] == json{{"do", "take"}});
	CHECK(l_asked[6]["do"] == "go");
}
