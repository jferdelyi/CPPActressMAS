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

// The agent of the example: it walks in its square, x and y from 0 to 1, a step per turn, and publishes its position
// (observables x and y) and its walls (observable walls, "open" or "closed"). Its state (x, y, heading, walls) travels
// with it, so a moved wanderer goes on from the same place in its new environment. The window sends it three messages:
//   {"place": {"x": 0.8, "y": 0.25}}  where it was dropped: it goes on from there;
//   {"hold": {"x": 0.42, "y": 0.6}}   where the pointer found it: it stands there, still, until half a second after the
//                                     last one, even if the window is gone;
//   {"walls": "open"}                 its walls open, or "closed": a side that gives onto another zone lets it go on
//                                     there by itself (Agent::move), on the facing side, the same heading.

#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace wanderers {

	// The zones beside the one of an agent, shared by its environment: the id of each, by the side that gives onto it
	struct Neighbours {
			std::map<std::string, std::string> m_beyond;  // "left", "right", "up", "down"
	};

	// What a wanderer shows, read by the window through the administration channel
	struct Position {
			double m_x;
			double m_y;
			bool m_open;
	};
	inline void to_json(json& p_json, const Position& p_position) {
		p_json = {{"x", p_position.m_x}, {"y", p_position.m_y}, {"walls", p_position.m_open ? "open" : "closed"}};
	}

	// Walks in its square, a step per turn, turning a little at random and bouncing on the sides; with its walls open, a
	// side that gives onto another zone lets it go on there.
	class Wanderer final : public cam::Agent {
		private:
			static constexpr double STEP = 0.01;
			static constexpr double TURN = 0.3;
			// How long it stands still after the last message that holds it
			static constexpr std::chrono::milliseconds HOLD_FOR{500};

			// On its way to the next zone: where it arrives there, and its heading if the move fails (a wall after all)
			struct Crossing {
					double m_x;
					double m_y;
					double m_heading_back;
			};

			// Its own generator, seeded from its name: no state shared with the other agents, which run in parallel
			std::mt19937 m_random;
			double m_x;
			double m_y;
			double m_heading;
			bool m_open = false;
			std::chrono::steady_clock::time_point m_held_until;
			std::optional<Crossing> m_crossing;

			// Rounded to 4 decimals: the window reads every position several times a second
			static double rounded(const double p_value) { return std::round(p_value * 10000.0) / 10000.0; }

			void publish() { show(Position{rounded(m_x), rounded(m_y), m_open}); }

			// The number of an object at a key, from 0 to 1, or the value kept when it has none
			static double unit_at(const json& p_object, const char* p_key, const double p_kept) {
				const auto l_value = p_object.find(p_key);
				return l_value != p_object.end() && l_value->is_number() ? std::clamp(l_value->get<double>(), 0.0, 1.0)
																		 : p_kept;
			}

			// A place sent by the window, {"x": 0.8, "y": 0.25}
			void set_place(const json& p_place) {
				m_x = unit_at(p_place, "x", m_x);
				m_y = unit_at(p_place, "y", m_y);
				publish();
			}

			// Goes on into the zone beyond a side ("left", "right", "up", "down"), when its walls are open and its
			// environment has one there (Neighbours): it arrives at (x, y). False when the side stays a wall.
			bool cross(const char* p_side, const double p_x, const double p_y, const double p_heading_back) {
				if (!m_open) {
					return false;
				}
				const std::map<std::string, std::string>& l_beyond = shared<Neighbours>().m_beyond;
				const auto l_zone = l_beyond.find(p_side);
				if (l_zone == l_beyond.end()) {
					return false;
				}
				//! [cross]
				// Known before the move: its state, the place where it arrives, is saved for the journey
				m_crossing = Crossing{p_x, p_y, p_heading_back};
				if (!move(l_zone->second)) {
					m_crossing.reset();
					return false;
				}
				//! [cross]
				// Seen on the side it leaves until it arrives
				m_x = std::clamp(m_x, 0.0, 1.0);
				m_y = std::clamp(m_y, 0.0, 1.0);
				publish();
				return true;
			}

			// Past the left or the right side: goes on into the zone beyond (true), or comes back as a ball off a wall
			bool leave_sideways() {
				if (m_x >= 0.0 && m_x <= 1.0) {
					return false;
				}
				const bool l_left = m_x < 0.0;
				if (cross(l_left ? "left" : "right", l_left ? m_x + 1.0 : m_x - 1.0, std::clamp(m_y, 0.0, 1.0),
						  std::numbers::pi - m_heading)) {
					return true;
				}
				m_x = std::clamp(l_left ? -m_x : 2.0 - m_x, 0.0, 1.0);
				m_heading = std::numbers::pi - m_heading;
				return false;
			}

			// The same past the top or the bottom
			bool leave_up_or_down() {
				if (m_y >= 0.0 && m_y <= 1.0) {
					return false;
				}
				const bool l_up = m_y < 0.0;
				if (cross(l_up ? "up" : "down", m_x, l_up ? m_y + 1.0 : m_y - 1.0, -m_heading)) {
					return true;
				}
				m_y = std::clamp(l_up ? -m_y : 2.0 - m_y, 0.0, 1.0);
				m_heading = -m_heading;
				return false;
			}

		public:
			explicit Wanderer(const std::string& p_name) :
					Agent(p_name),
					m_random(static_cast<std::uint32_t>(std::hash<std::string>{}(p_name))),
					m_x(std::uniform_real_distribution<double>(0.1, 0.9)(m_random)),
					m_y(std::uniform_real_distribution<double>(0.1, 0.9)(m_random)),
					m_heading(std::uniform_real_distribution<double>(0.0, 2.0 * std::numbers::pi)(m_random)) {}

			void setup() override { publish(); }

			void default_action() override {
				// Still here after it set off for the next zone: the move failed, the side was a wall after all
				if (m_crossing) {
					m_heading = m_crossing->m_heading_back;
					m_crossing.reset();
				}
				// Held by the window: it stands where it was put
				if (std::chrono::steady_clock::now() < m_held_until) {
					return;
				}
				m_heading += std::uniform_real_distribution<double>(-TURN, TURN)(m_random);
				m_x += STEP * std::cos(m_heading);
				m_y += STEP * std::sin(m_heading);
				if (!leave_sideways() && !leave_up_or_down()) {
					publish();
				}
			}

			//! [messages]
			// The messages of the window: its place, a hold, its walls (above); any other message is let go
			void action(const cam::MessagePointer& p_message) override {
				const json& l_content = p_message->as_json();
				if (const auto l_place = l_content.find("place"); l_place != l_content.end() && l_place->is_object()) {
					set_place(*l_place);
				}
				if (const auto l_hold = l_content.find("hold"); l_hold != l_content.end() && l_hold->is_object()) {
					set_place(*l_hold);
					m_held_until = std::chrono::steady_clock::now() + HOLD_FOR;
				}
				if (const auto l_walls = l_content.find("walls");
					l_walls != l_content.end() && (*l_walls == "open" || *l_walls == "closed")) {
					m_open = *l_walls == "open";
					publish();
				}
			}
			//! [messages]

			// On its way to the next zone, the place where it arrives there
			[[nodiscard]] json save_state() const override {
				const double l_x = m_crossing ? m_crossing->m_x : m_x;
				const double l_y = m_crossing ? m_crossing->m_y : m_y;
				return {{"x", l_x}, {"y", l_y}, {"heading", m_heading}, {"walls", m_open ? "open" : "closed"}};
			}

			// A state given by the window may lack a field: what it lacks keeps the value drawn at construction, the
			// walls closed. Shown at once: on arrival, the window sees it before its setup
			void load_state(const json& p_state) override {
				m_x = std::clamp(p_state.value("x", m_x), 0.0, 1.0);
				m_y = std::clamp(p_state.value("y", m_y), 0.0, 1.0);
				m_heading = p_state.value("heading", m_heading);
				const auto l_walls = p_state.find("walls");
				m_open = l_walls != p_state.end() && *l_walls == "open";
				publish();
			}
	};

}  // namespace wanderers
