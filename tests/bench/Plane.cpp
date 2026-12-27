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

// Birds in a plane (Plane.h): each one takes the mean way of those within 5 around it, and flies on. There are about 8 of
// them, whatever the number of birds: the plane grows with it, and so does the time, for a look reads the boxes around
// and never all the birds. The stopwatch covers the birds and start().
// Options: --agents N (1 000 by default), --turns T (200 by default), --sequential (Parallel mode by default), --seed S.

#include <cmath>
#include <cstring>
#include <iomanip>

#include <CPPActressMAS/Plane.h>

#include "common.hpp"

namespace {

	constexpr double c_sight = 5.0;
	constexpr double c_room = 10.0;  // the area for each bird

	using Sky = cam::Plane<cam::Point>;  // a bird shows its way

	class Bird final : public cam::Situated<Sky> {
	private:
		cam::Point m_way;

	public:
		explicit Bird(const cam::Point p_way) : Situated("bird", p_way), m_way(p_way) {}

		void default_action() override {
			cam::Point l_sum = m_way;
			for (const auto& [l_point, l_way, l_id]: look(c_sight)) {
				l_sum.m_x += l_way.m_x;
				l_sum.m_y += l_way.m_y;
			}
			const double l_length = std::hypot(l_sum.m_x, l_sum.m_y);
			if (l_length > 0.0) {
				m_way = {l_sum.m_x / l_length, l_sum.m_y / l_length};
			}
			show(m_way);
			move_to({here().m_x + m_way.m_x, here().m_y + m_way.m_y});
		}
	};

}  // namespace

int main(int argc, char** argv) {
	const bench::Options l_options = bench::parse(argc, argv, 1000);
	// The default of --turns is the one of PingPong: 200 here unless it is given
	int l_turns = 200;
	for (int i = 1; i < argc; i++) {
		if (std::strcmp(argv[i], "--turns") == 0) {
			l_turns = l_options.m_turns;
		}
	}
	cam::Random l_random(static_cast<unsigned int>(l_options.m_seed));
	cam::Environment l_environment(
		{.m_turns = l_turns, .m_mode = l_options.m_sequential ? cam::Mode::Sequential : cam::Mode::Parallel});
	const double l_side = std::sqrt(c_room * l_options.m_agents);
	Sky& l_sky = l_environment.create_space<Sky>(l_side, l_side, c_sight, cam::Edges::Joined);

	const bench::Stopwatch l_stopwatch;
	for (int i = 0; i < l_options.m_agents; i++) {
		l_sky.add<Bird>({l_random.between(0.0, l_side), l_random.between(0.0, l_side)},
						cam::Point{l_random.between(-1.0, 1.0), l_random.between(-1.0, 1.0)});
	}
	l_environment.start();
	const long long l_elapsed_us = l_stopwatch.elapsed_us();

	std::cout << l_sky.size() << " birds\n"
			  << std::fixed << std::setprecision(3) << static_cast<double>(l_elapsed_us) / 1000.0 << " ms\n";
	return 0;
}
