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

// A BDI agent (beliefs, desires, intentions): a patrol walks along a terrain and puts out the fires it meets, with
// water taken from the left end. At each turn it revises its beliefs from what it sees around it, weighs its desires,
// holds or changes its intention, makes a plan when it needs one, and does the next action of its plan. The terrain is a
// grid of one row; the patrol shows what it has in mind.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <set>
#include <string>
#include <utility>

#include <CPPActressMAS/Grid.h>

namespace fire {

	// What a cell is made of: water at the left end, elsewhere grass, that may burn
	enum class Ground : std::uint8_t { Grass, Water, Fire };

	// What the patrol has in mind
	struct Mind {
			bool m_has_water = false;
			std::set<int> m_fires;  // beliefs: where it saw a fire, until it sees it out
			std::set<std::string> m_desires;
			std::string m_intention;
			std::deque<std::string> m_plan;  // the actions still to do: left, right, fill, pour
	};

	using Terrain = cam::Grid<Mind, Ground>;

	//! [patrol]
	class Patrol final : public cam::Situated<Terrain> {
		private:
			Mind m_mind;

			[[nodiscard]] int place() const { return here().m_x; }

			//! [look]
			// Beliefs: what it sees corrects what it believed; the fires out of its sight stay as it last saw them
			void revise_beliefs() {
				for (int i = place() - 1; i <= place() + 1; i++) {
					if (space().holds({i, 0}) && space().ground({i, 0}) == Ground::Fire) {
						m_mind.m_fires.insert(i);
					} else {
						m_mind.m_fires.erase(i);
					}
				}
			}
			//! [look]

			// Desires: all that it would like to do, given what it believes
			void weigh_desires() {
				m_mind.m_desires = {"patrol"};
				if (!m_mind.m_fires.empty()) {
					m_mind.m_desires.insert("put out the fire");
				}
			}

			// Intention: the one desire it commits to; a fire comes before the patrol. True when it changes its mind
			bool choose_intention() {
				const std::string l_chosen =
					m_mind.m_desires.contains("put out the fire") ? "put out the fire" : "patrol";
				return std::exchange(m_mind.m_intention, l_chosen) != l_chosen;
			}

			// Adds the walk from one place to another to the plan
			void plan_walk(const int p_from, const int p_to) {
				const auto l_steps = static_cast<std::size_t>(std::abs(p_to - p_from));
				m_mind.m_plan.insert(m_mind.m_plan.end(), l_steps, p_from < p_to ? "right" : "left");
			}

			//! [plan]
			// Plan: the actions that fulfil the intention, from here
			void make_plan() {
				m_mind.m_plan.clear();
				const int l_last = space().width() - 1;
				if (m_mind.m_intention == "patrol") {
					plan_walk(place(), place() == l_last ? 0 : l_last);
					return;
				}
				int l_from = place();
				if (!m_mind.m_has_water) {
					plan_walk(l_from, 0);
					m_mind.m_plan.emplace_back("fill");
					l_from = 0;
				}
				plan_walk(l_from, *m_mind.m_fires.begin());  // the fire nearest to the water
				m_mind.m_plan.emplace_back("pour");
			}
			//! [plan]

			//! [act]
			// Action: the next one of the plan
			void act() {
				const std::string l_action = m_mind.m_plan.front();
				m_mind.m_plan.pop_front();
				if (l_action == "left") {
					move_to({place() - 1, 0});
				} else if (l_action == "right") {
					move_to({place() + 1, 0});
				} else if (l_action == "fill") {
					m_mind.m_has_water = true;
				} else {
					m_mind.m_has_water = false;
					space().change_ground(here(), [](Ground& p_ground) { p_ground = Ground::Grass; });
				}
			}
			//! [act]

		public:
			Patrol() : Situated("patrol") {}

			// The plan is kept as long as the intention holds: the patrol does not think again at each step
			void default_action() override {
				revise_beliefs();
				weigh_desires();
				const bool l_changed = choose_intention();
				if (l_changed || m_mind.m_plan.empty()) {
					make_plan();
				}
				act();
				show(m_mind);
			}
	};
	//! [patrol]

	//! [weather]
	// The world outside lights a fire: only grass burns. It stands nowhere, and changes the ground all the same
	class Weather final : public cam::Agent {
		public:
			Weather() : Agent("weather") {}

			void action(const cam::MessagePointer& p_message) override {
				auto& l_terrain = environment()->space<Terrain>();
				const cam::Cell l_cell{p_message->as_json()["light"].get<int>(), 0};
				const bool l_lit = l_terrain.holds(l_cell) && l_terrain.change_ground(l_cell, [](Ground& p_ground) {
					return std::exchange(p_ground, p_ground == Ground::Grass ? Ground::Fire : p_ground) ==
						   Ground::Grass;
				});
				send(p_message->sender(), cam::json{{"lit", l_lit}});
			}
	};
	//! [weather]

	// The terrain with its water and its first fires, the patrol at the left end, and the weather, which answers
	// the request "fire" of the world outside
	inline Terrain& populate(cam::Environment& p_environment, const int p_size, const std::set<int>& p_fires = {}) {
		Terrain& l_terrain = p_environment.create_space<Terrain>(p_size, 1);
		l_terrain.change_ground({0, 0}, [](Ground& p_ground) { p_ground = Ground::Water; });
		for (const int l_fire: p_fires) {
			l_terrain.change_ground({l_fire, 0}, [](Ground& p_ground) { p_ground = Ground::Fire; });
		}
		l_terrain.add<Patrol>({0, 0});
		p_environment.add<Weather>();
		p_environment.answer_by("fire", "weather");
		return l_terrain;
	}

}  // namespace fire
