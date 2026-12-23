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

// The patrol of the example 16-fire-patrol, without its window: the fires it puts out, the plan it makes, and the fires
// lit from outside.

#include <doctest/doctest.h>

#include <chrono>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <FirePatrol.hpp>

namespace {

	// The fires left after some turns, and where the patrol went
	struct Outcome {
			std::set<int> m_fires;
			std::vector<int> m_places;  // one after the other, each time it moved
	};

	class WatchedEnvironment final : public cam::Environment {
		private:
			const fire::Scene& m_scene;

		public:
			std::vector<int> m_places;

			WatchedEnvironment(const fire::Scene& p_scene, const int p_turns) :
					Environment({.m_turns = p_turns, .m_mode = cam::EnvironmentMasMode::Sequential}),
					m_scene(p_scene) {}

			void turn_finished(int) override {
				const int l_place = m_scene.mind().m_place;
				if (m_places.empty() || m_places.back() != l_place) {
					m_places.push_back(l_place);
				}
			}
	};

	Outcome patrol(const int p_size, const std::set<int>& p_fires, const int p_turns) {
		fire::Scene l_scene(p_size, p_fires);
		WatchedEnvironment l_environment(l_scene, p_turns);
		l_environment.add<fire::Terrain>(l_scene);
		l_environment.add<fire::Patrol>(l_scene);
		l_environment.start();
		Outcome l_outcome{{}, l_environment.m_places};
		for (int i = 0; i < p_size; i++) {
			if (l_scene.at(i) == "fire") {
				l_outcome.m_fires.insert(i);
			}
		}
		return l_outcome;
	}

	// Plays the terrain: gives the patrol what it sees, one perception after the other, and keeps the actions it asks
	class Script final : public cam::Agent {
		private:
			std::vector<json> m_perceptions;
			std::vector<std::string>& m_actions;

		public:
			Script(std::vector<json> p_perceptions, std::vector<std::string>& p_actions) :
					Agent("terrain"),
					m_perceptions(std::move(p_perceptions)),
					m_actions(p_actions) {}

			void action(const cam::MessagePointer& p_message) override {
				m_actions.push_back(p_message->as_json()["do"].get<std::string>());
				if (m_actions.size() > m_perceptions.size()) {
					get_environment()->stop();
					return;
				}
				send(p_message->get_sender(), m_perceptions[m_actions.size() - 1]);
			}
	};

	json seen(const int p_place, const bool p_water, const std::string& p_left, const std::string& p_here,
			  const std::string& p_right) {
		return {{"place", p_place}, {"water", p_water}, {"sees", {p_left, p_here, p_right}}};
	}

}  // namespace

TEST_CASE("the patrol puts out the fires, wherever they are") {
	CHECK(patrol(15, {4}, 200).m_fires.empty());
	CHECK(patrol(15, {3, 4}, 200).m_fires.empty());  // side by side: the second one is still in sight
	CHECK(patrol(15, {14}, 200).m_fires.empty());  // the right end
	CHECK(patrol(15, {1}, 200).m_fires.empty());  // beside the water
	CHECK(patrol(15, {2, 7, 8, 14}, 400).m_fires.empty());
}

TEST_CASE("without a fire, the patrol walks from one end to the other, and back") {
	Outcome l_outcome = patrol(4, {}, 100);
	REQUIRE(l_outcome.m_places.size() > 8);
	l_outcome.m_places.resize(8);
	CHECK(l_outcome.m_places == std::vector<int>{0, 1, 2, 3, 2, 1, 0, 1});
}

TEST_CASE("a fire in sight changes the intention: water first, then the fire, then the patrol again") {
	fire::Scene l_scene(6);
	std::vector<std::string> l_actions;
	cam::Environment l_environment({.m_turns = 100, .m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<Script>(
		std::vector<json>{
			seen(1, false, "water", "grass", "grass"),  // patrols to the right
			seen(2, false, "grass", "grass", "fire"),  // sees the fire of 3: back to the water
			seen(1, false, "water", "grass", "grass"), seen(0, false, "none", "water", "grass"),
			seen(0, true, "none", "water", "grass"), seen(1, true, "water", "grass", "grass"),
			seen(2, true, "grass", "grass", "fire"), seen(3, true, "grass", "fire", "grass"),
			seen(3, false, "grass", "grass", "grass")  // the fire is out
		},
		l_actions);
	l_environment.add<fire::Patrol>(l_scene);
	l_environment.start();
	CHECK(l_actions == std::vector<std::string>{"look", "right", "left", "left", "fill", "right", "right", "right",
												"pour", "right"});
	CHECK(l_scene.mind().m_intention == "patrol");
	CHECK(l_scene.mind().m_fires.empty());
}

TEST_CASE("a fire is lit from outside, on grass only") {
	fire::Scene l_scene(6);
	cam::Environment l_environment({.m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<fire::Terrain>(l_scene);
	std::thread l_simulation(&cam::Environment::start, &l_environment);
	std::vector<bool> l_lit;
	for (const int l_place: {3, 3, 0, 6, -1}) {  // grass, the same on fire, the water, beyond both ends
		auto l_reply = l_environment
						   .ask_by_name("terrain", std::make_shared<const json>(json{{"light", l_place}}),
										std::chrono::seconds(20))
						   .get();
		l_lit.push_back(l_reply && l_reply.value()->as_json()["lit"].get<bool>());
	}
	l_environment.stop();
	l_simulation.join();
	CHECK(l_lit == std::vector<bool>{true, false, false, false, false});
	CHECK(l_scene.at(3) == "fire");
}
