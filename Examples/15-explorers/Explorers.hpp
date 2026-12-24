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

// Reactive agents: explorers bring the samples of a planet back to their base. An explorer remembers nothing: at each
// answer of the planet it follows the first of five rules that fits what it perceives, and asks the planet for one
// action. The planet alone knows the map, and says what became of the action.

#pragma once

#include <compare>
#include <cstdlib>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <utility>

#include <CPPActressMAS/Environment.h>

namespace mars {

	struct Place {
			int m_x = 0;
			int m_y = 0;
			auto operator<=>(const Place&) const = default;
	};

	struct Rover {
			Place m_place;
			bool m_carrying = false;
	};

	// What the planet knows, and what the window draws
	struct Picture {
			int m_size = 0;
			Place m_base;
			std::set<Place> m_samples;
			std::map<std::string, Rover> m_rovers;  // by the name of the explorer
			int m_returned = 0;
	};

	// The map of the planet, written by its agent and read by the window or the test
	class Map {
		private:
			mutable std::mutex m_mutex;
			Picture m_picture;

			// Outside the map, or on another explorer; the base has room for all of them
			[[nodiscard]] bool blocked(const Place& p_place) const {
				if (p_place.m_x < 0 || p_place.m_x >= m_picture.m_size || p_place.m_y < 0 ||
					p_place.m_y >= m_picture.m_size) {
					return true;
				}
				if (p_place == m_picture.m_base) {
					return false;
				}
				for (const auto& [l_name, l_rover]: m_picture.m_rovers) {
					if (l_rover.m_place == p_place) {
						return true;
					}
				}
				return false;
			}

		public:
			// Its base in the middle, its samples elsewhere, at random
			Map(const int p_size, const int p_samples, const unsigned int p_seed) {
				m_picture.m_size = p_size;
				m_picture.m_base = {p_size / 2, p_size / 2};
				std::mt19937 l_random(p_seed);
				const auto l_draw = [&] { return static_cast<int>(l_random() % static_cast<unsigned int>(p_size)); };
				while (m_picture.m_samples.size() < static_cast<std::size_t>(p_samples)) {
					const int l_x = l_draw();
					const Place l_place{l_x, l_draw()};
					if (l_place != m_picture.m_base) {
						m_picture.m_samples.insert(l_place);
					}
				}
			}

			// Moves an explorer by one cell; false when the way is blocked. A new explorer starts from the base
			bool go(const std::string& p_explorer, const int p_dx, const int p_dy) {
				const std::scoped_lock l_lock(m_mutex);
				Rover& l_rover = m_picture.m_rovers.try_emplace(p_explorer, Rover{m_picture.m_base}).first->second;
				const Place l_to{l_rover.m_place.m_x + p_dx, l_rover.m_place.m_y + p_dy};
				if (blocked(l_to)) {
					return false;
				}
				l_rover.m_place = l_to;
				return true;
			}

			void take(const std::string& p_explorer) {
				const std::scoped_lock l_lock(m_mutex);
				Rover& l_rover = m_picture.m_rovers.at(p_explorer);
				l_rover.m_carrying = m_picture.m_samples.erase(l_rover.m_place) == 1;
			}

			void drop(const std::string& p_explorer) {
				const std::scoped_lock l_lock(m_mutex);
				m_picture.m_rovers.at(p_explorer).m_carrying = false;
				m_picture.m_returned++;
			}

			// A copy
			[[nodiscard]] Picture picture() const {
				const std::scoped_lock l_lock(m_mutex);
				return m_picture;
			}
	};

	//! [planet]
	// Does what an explorer asks, then tells it what it perceives; ends the simulation once every sample is at the base
	class Planet final : public cam::Agent {
		private:
			Map& m_map;
			int m_samples;

			// False when the way is blocked
			bool does(const std::string& p_explorer, const json& p_asked) {
				if (p_asked["do"] == "take") {
					m_map.take(p_explorer);
				} else if (p_asked["do"] == "drop") {
					m_map.drop(p_explorer);
				} else {
					return m_map.go(p_explorer, p_asked["dx"].get<int>(), p_asked["dy"].get<int>());
				}
				return true;
			}

		public:
			explicit Planet(Map& p_map) :
					Agent("planet"),
					m_map(p_map),
					m_samples(static_cast<int>(p_map.picture().m_samples.size())) {}

			void action(const cam::MessagePointer& p_message) override {
				const std::string& l_explorer = p_message->get_sender_name();
				const bool l_blocked = !does(l_explorer, p_message->as_json());
				const Picture l_picture = m_map.picture();
				const Rover& l_rover = l_picture.m_rovers.at(l_explorer);
				send(p_message->get_sender(), json{{"x", l_rover.m_place.m_x},
												   {"y", l_rover.m_place.m_y},
												   {"blocked", l_blocked},
												   {"carrying", l_rover.m_carrying},
												   {"sample", l_picture.m_samples.contains(l_rover.m_place)}});
				if (l_picture.m_returned == m_samples) {
					get_environment()->stop();
				}
			}
	};
	//! [planet]

	//! [explorer]
	class Explorer final : public cam::Agent {
		private:
			std::mt19937 m_random;
			Place m_base;

			void go(const int p_dx, const int p_dy) {
				send_by_name("planet", json{{"do", "go"}, {"dx", p_dx}, {"dy", p_dy}});
			}

			void wander() {
				constexpr int c_steps[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
				const auto& l_step = c_steps[m_random() % 4];
				go(l_step[0], l_step[1]);
			}

			// One cell closer to the base, along the longer way
			void go_home(const int p_x, const int p_y) {
				const int l_dx = m_base.m_x - p_x;
				const int l_dy = m_base.m_y - p_y;
				if (std::abs(l_dx) > std::abs(l_dy)) {
					go(l_dx > 0 ? 1 : -1, 0);
				} else {
					go(0, l_dy > 0 ? 1 : -1);
				}
			}

		public:
			Explorer(const std::string& p_name, const unsigned int p_seed) : Agent(p_name), m_random(p_seed) {}

			// Where the base is, the one thing every explorer knows
			void setup() override {
				const json l_base = get_environment()->get_global_data("base").value();
				m_base = {l_base["x"].get<int>(), l_base["y"].get<int>()};
				wander();
			}

			// Five rules: the first that fits wins, whatever the others say
			void action(const cam::MessagePointer& p_message) override {
				const json& l_seen = p_message->as_json();
				const Place l_here{l_seen["x"].get<int>(), l_seen["y"].get<int>()};
				const bool l_carrying = l_seen["carrying"].get<bool>();
				if (l_seen["blocked"].get<bool>()) {
					wander();
					return;
				}
				if (l_carrying && l_here == m_base) {
					send_by_name("planet", json{{"do", "drop"}});
				} else if (l_carrying) {
					go_home(l_here.m_x, l_here.m_y);
				} else if (l_seen["sample"].get<bool>()) {
					send_by_name("planet", json{{"do", "take"}});
				} else {
					wander();
				}
			}
	};
	//! [explorer]

	//! [data]
	// The planet and its explorers, and the place of the base in the data that every agent of the environment reads
	inline void populate(cam::Environment& p_environment, Map& p_map, const int p_explorers) {
		const Place l_base = p_map.picture().m_base;
		p_environment.set_global_data("base", json{{"x", l_base.m_x}, {"y", l_base.m_y}});
		p_environment.add<Planet>(p_map);
		for (int i = 1; i <= p_explorers; i++) {
			p_environment.add<Explorer>("explorer-" + std::to_string(i), static_cast<unsigned int>(i));
		}
	}
	//! [data]

}  // namespace mars
