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

// How to draw at random (Random.h): each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

TEST_CASE("draws") {
	cam::Environment l_environment({.m_seed = 7});
	//! [draws]
	cam::Random& l_random = l_environment.random();  // random() alone in an agent
	const int l_die = 1 + l_random.below(6);
	const double l_angle = l_random.between(0.0, 360.0);
	const bool l_rains = l_random.chance(0.3);  // three times out of ten
	const std::vector<std::string> l_names = {"ada", "bob", "cid"};
	const auto l_winner = l_random.pick(l_names);  // nothing for an empty list
	//! [draws]
	CHECK(l_die >= 1);
	CHECK(l_die <= 6);
	CHECK(l_angle >= 0.0);
	CHECK(l_angle < 360.0);
	CHECK((l_rains || !l_rains));
	CHECK(l_winner);
}

TEST_CASE("a series of one's own") {
	//! [own]
	cam::Random l_mine(1970);
	cam::Random l_other(1970, 1);  // another series of the same seed
	CHECK(l_mine.next() != l_other.next());
	CHECK(cam::Random(1970).next() == cam::Random(1970).next());
	//! [own]
}
