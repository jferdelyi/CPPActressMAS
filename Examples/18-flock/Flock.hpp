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

// A flock of birds in a sky without cells: each stands at a point, and turns a little at each turn, given the birds
// around it. Three rules make the flock, and none of them speaks of it: keep apart, fly the same way, stay together. The
// edges of the sky are joined: a bird that leaves by one side comes back by the other.

#pragma once

#include <cmath>
#include <numbers>

#include <CPPActressMAS/Plane.h>

namespace flock {

	// What a bird shows: where it heads, a way of length 1
	struct Heading {
			cam::Point m_way;
	};

	using Sky = cam::Plane<Heading>;

	constexpr double c_sight = 6.0;  // how far a bird sees
	constexpr double c_near = 2.0;  // closer than this, it moves away
	constexpr double c_speed = 0.4;  // how far it flies in a turn

	// Adds a way to another one, more or less of it
	inline void add(cam::Point& p_sum, const cam::Point p_way, const double p_weight) {
		p_sum.m_x += p_way.m_x * p_weight;
		p_sum.m_y += p_way.m_y * p_weight;
	}

	//! [bird]
	class Bird final : public cam::Situated<Sky> {
		private:
			cam::Point m_way;

		public:
			explicit Bird(const cam::Point p_way) : Situated("bird", {p_way}), m_way(p_way) {}

			void default_action() override {
				cam::Point l_wish = m_way;
				for (const auto& [l_point, l_heading, l_id]: look(c_sight)) {
					const cam::Point l_to = space().offset(here(), l_point);  // the shortest way, across an edge or not
					if (space().distance(here(), l_point) < c_near) {
						add(l_wish, l_to, -0.1);  // keep apart
					}
					add(l_wish, l_heading.m_way, 0.05);  // fly the same way
					add(l_wish, l_to, 0.002);  // stay together
				}
				if (const double l_length = std::hypot(l_wish.m_x, l_wish.m_y); l_length > 0.0) {
					m_way = {l_wish.m_x / l_length, l_wish.m_y / l_length};
				}
				show({m_way});
				move_to({here().m_x + m_way.m_x * c_speed, here().m_y + m_way.m_y * c_speed});
			}
	};
	//! [bird]

	//! [populate]
	// Birds anywhere in the sky, that head anywhere
	inline Sky& populate(cam::Environment& p_environment, const double p_width, const double p_height,
						 const int p_birds) {
		Sky& l_sky = p_environment.create_space<Sky>(p_width, p_height, c_sight, cam::Edges::Joined);
		cam::Random& l_random = p_environment.random();
		for (int i = 0; i < p_birds; i++) {
			const double l_x = l_random.between(0.0, p_width);
			const double l_y = l_random.between(0.0, p_height);
			const double l_angle = l_random.between(0.0, 2.0 * std::numbers::pi);
			l_sky.add<Bird>({l_x, l_y}, cam::Point{std::cos(l_angle), std::sin(l_angle)});
		}
		return l_sky;
	}
	//! [populate]

	// How much the birds fly the same way: 0 when each goes its own way, 1 when all go together
	inline double agreement(const Sky::Picture& p_picture) {
		cam::Point l_sum;
		for (const auto& l_bird: p_picture.m_agents) {
			add(l_sum, l_bird.m_view.m_way, 1.0);
		}
		return p_picture.m_agents.empty()
				   ? 0.0
				   : std::hypot(l_sum.m_x, l_sum.m_y) / static_cast<double>(p_picture.m_agents.size());
	}

}  // namespace flock
