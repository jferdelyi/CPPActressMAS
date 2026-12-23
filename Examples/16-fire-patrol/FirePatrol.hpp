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
// water taken from the left end. At each perception it revises its beliefs, weighs its desires, holds or changes its
// intention, makes a plan when it needs one, and does the next action of its plan. The terrain is an agent too: it does
// the actions, and answers with what the patrol sees around it.

#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace fire {

	// What the patrol has in mind
	struct Mind {
			int m_place = 0;
			bool m_has_water = false;
			std::set<int> m_fires;  // beliefs: where it saw a fire, until it sees it out
			std::set<std::string> m_desires;
			std::string m_intention;
			std::deque<std::string> m_plan;  // the actions still to do: left, right, fill, pour
	};

	// What the agents show, written by them and read by the window or the test
	class Scene {
		private:
			mutable std::mutex m_mutex;
			std::vector<std::string> m_cells;  // "water" at the left end, elsewhere "grass" or "fire"
			Mind m_mind;

		public:
			explicit Scene(const int p_size, const std::set<int>& p_fires = {}) :
					m_cells(static_cast<std::size_t>(p_size), "grass") {
				m_cells.front() = "water";
				for (const int l_fire: p_fires) {
					set(l_fire, "fire");
				}
			}

			[[nodiscard]] int size() const { return static_cast<int>(m_cells.size()); }

			// "none" beyond both ends
			[[nodiscard]] std::string at(const int p_place) const {
				const std::scoped_lock l_lock(m_mutex);
				return p_place < 0 || p_place >= size() ? "none" : m_cells[static_cast<std::size_t>(p_place)];
			}

			void set(const int p_place, const std::string& p_cell) {
				const std::scoped_lock l_lock(m_mutex);
				m_cells[static_cast<std::size_t>(p_place)] = p_cell;
			}

			void think(const Mind& p_mind) {
				const std::scoped_lock l_lock(m_mutex);
				m_mind = p_mind;
			}

			// A copy
			[[nodiscard]] Mind mind() const {
				const std::scoped_lock l_lock(m_mutex);
				return m_mind;
			}
	};

	//! [terrain]
	class Terrain final : public cam::Agent {
		private:
			Scene& m_scene;
			int m_place = 0;  // of the patrol
			bool m_has_water = false;

			// The world outside lights a fire: only grass burns
			void light(const cam::MessagePointer& p_message, const int p_place) {
				const bool l_lit = m_scene.at(p_place) == "grass";
				if (l_lit) {
					m_scene.set(p_place, "fire");
				}
				send(p_message->get_sender(), json{{"lit", l_lit}});
			}

			void does(const std::string& p_action) {
				if (p_action == "left" && m_place > 0) {
					m_place--;
				} else if (p_action == "right" && m_place < m_scene.size() - 1) {
					m_place++;
				} else if (p_action == "fill" && m_scene.at(m_place) == "water") {
					m_has_water = true;
				} else if (p_action == "pour" && m_has_water) {
					m_has_water = false;
					if (m_scene.at(m_place) == "fire") {
						m_scene.set(m_place, "grass");
					}
				}
			}

		public:
			explicit Terrain(Scene& p_scene) : Agent("terrain"), m_scene(p_scene) {}

			void action(const cam::MessagePointer& p_message) override {
				const json& l_asked = p_message->as_json();
				if (l_asked.contains("light")) {
					light(p_message, l_asked["light"].get<int>());
					return;
				}
				does(l_asked["do"].get<std::string>());
				send(p_message->get_sender(),
					 json{{"place", m_place},
						  {"water", m_has_water},
						  {"sees", {m_scene.at(m_place - 1), m_scene.at(m_place), m_scene.at(m_place + 1)}}});
			}
	};
	//! [terrain]

	//! [patrol]
	class Patrol final : public cam::Agent {
		private:
			Scene& m_scene;
			Mind m_mind;

			// Beliefs: what it sees corrects what it believed; the fires out of its sight stay as it last saw them
			void revise_beliefs(const json& p_seen) {
				m_mind.m_place = p_seen["place"].get<int>();
				m_mind.m_has_water = p_seen["water"].get<bool>();
				for (int i = 0; i < 3; i++) {
					const int l_place = m_mind.m_place + i - 1;
					if (p_seen["sees"][static_cast<std::size_t>(i)] == "fire") {
						m_mind.m_fires.insert(l_place);
					} else {
						m_mind.m_fires.erase(l_place);
					}
				}
			}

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
				const std::size_t l_steps = static_cast<std::size_t>(p_from < p_to ? p_to - p_from : p_from - p_to);
				m_mind.m_plan.insert(m_mind.m_plan.end(), l_steps, p_from < p_to ? "right" : "left");
			}

			// Plan: the actions that fulfil the intention, from here
			void make_plan() {
				m_mind.m_plan.clear();
				const int l_last = m_scene.size() - 1;
				if (m_mind.m_intention == "patrol") {
					plan_walk(m_mind.m_place, m_mind.m_place == l_last ? 0 : l_last);
					return;
				}
				int l_from = m_mind.m_place;
				if (!m_mind.m_has_water) {
					plan_walk(l_from, 0);
					m_mind.m_plan.emplace_back("fill");
					l_from = 0;
				}
				plan_walk(l_from, *m_mind.m_fires.begin());  // the fire nearest to the water
				m_mind.m_plan.emplace_back("pour");
			}

			// Action: the next one of the plan
			void act() {
				send_by_name("terrain", json{{"do", m_mind.m_plan.front()}});
				m_mind.m_plan.pop_front();
			}

		public:
			explicit Patrol(Scene& p_scene) : Agent("patrol"), m_scene(p_scene) {}

			void setup() override { send_by_name("terrain", json{{"do", "look"}}); }

			// The plan is kept as long as the intention holds: the patrol does not think again at each step
			void action(const cam::MessagePointer& p_message) override {
				revise_beliefs(p_message->as_json());
				weigh_desires();
				const bool l_changed = choose_intention();
				if (l_changed || m_mind.m_plan.empty()) {
					make_plan();
				}
				m_scene.think(m_mind);
				act();
			}
	};
	//! [patrol]

}  // namespace fire
