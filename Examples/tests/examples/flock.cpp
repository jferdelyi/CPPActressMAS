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

// The birds of the example 18-flock, without their window: they end up flying the same way, two of them see each other
// across a joined edge, those too close part, and a seed gives the same sky whatever the threads do.

#include <doctest/doctest.h>

#include <cstddef>
#include <vector>

#include <Flock.hpp>

namespace {

	struct Outcome {
			std::size_t m_birds;
			double m_agreement;
			std::vector<cam::Point> m_places;
	};

	Outcome fly(const int p_birds, const int p_turns) {
		cam::Environment l_environment({.m_turns = p_turns, .m_seed = 7});
		flock::Sky& l_sky = flock::populate(l_environment, 60.0, 40.0, p_birds);
		l_environment.start();
		const auto l_picture = l_sky.picture();
		Outcome l_outcome{static_cast<std::size_t>(l_sky.size()), flock::agreement(*l_picture), {}};
		for (const auto& l_bird: l_picture->m_agents) {
			l_outcome.m_places.push_back(l_bird.m_place);
		}
		return l_outcome;
	}

	// How far two birds are, after some turns
	double apart(const cam::Point p_first, const cam::Point p_second, const cam::Point p_way, const int p_turns) {
		cam::Environment l_environment({.m_turns = p_turns, .m_seed = 7});
		auto& l_sky = l_environment.create_space<flock::Sky>(60.0, 40.0, flock::c_sight, cam::Edges::Joined);
		l_sky.add<flock::Bird>(p_first, p_way);
		l_sky.add<flock::Bird>(p_second, p_way);
		l_environment.start();
		const auto l_picture = l_sky.picture();
		return l_sky.distance(l_picture->m_agents.at(0).m_place, l_picture->m_agents.at(1).m_place);
	}

}  // namespace

TEST_CASE("birds that head anywhere end up flying the same way") {
	CHECK(fly(150, 1).m_agreement < 0.3);  // the turn of the setups: as they were made
	const Outcome l_outcome = fly(150, 600);
	CHECK(l_outcome.m_birds == 150);
	CHECK(l_outcome.m_agreement > 0.8);
}

TEST_CASE("a seed gives the same sky, to the last digit") {
	const Outcome l_first = fly(150, 100);
	const Outcome l_second = fly(150, 100);
	CHECK(l_first.m_places == l_second.m_places);
	CHECK(l_first.m_places != fly(150, 99).m_places);
}

TEST_CASE("two birds too close part, and those out of sight do not know each other") {
	const cam::Point l_right{1.0, 0.0};
	CHECK(apart({30.0, 20.0}, {30.0, 20.5}, l_right, 30) > 1.0);
	CHECK(apart({30.0, 10.0}, {30.0, 30.0}, l_right, 30) == doctest::Approx(20.0));
}

TEST_CASE("the edges are joined: a bird sees another one across") {
	const cam::Point l_right{1.0, 0.0};
	CHECK(apart({30.0, 0.2}, {30.0, 39.8}, l_right, 1) == doctest::Approx(0.4));
	CHECK(apart({30.0, 0.2}, {30.0, 39.8}, l_right, 30) > 1.0);
}
