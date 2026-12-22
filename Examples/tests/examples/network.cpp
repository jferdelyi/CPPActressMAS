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

// The example 09-network, its two processes started as a reader would start them: pong, then ping, on the machine bus
// of the test (CAM_LOCAL_DIR, its own for each test). Each process ends by itself; the lines of both are checked.

#include <doctest/doctest.h>

#include <chrono>
#include <string>
#include <vector>

#include "PeerProcess.hpp"

using namespace std::chrono_literals;

namespace {

	std::string command(const std::string& p_role) {
		return "\"" CAM_NETWORK_PROGRAM "\" " + p_role;
	}

}

TEST_CASE("two processes of the network example talk on the machine bus") {
	cam::test::PeerProcess l_pong(command("pong"));
	REQUIRE(l_pong.started());
	cam::test::PeerProcess l_ping(command("ping"));
	REQUIRE(l_ping.started());

	CHECK(l_ping.wait_for("ping: the wind rises", 20s));
	CHECK(l_pong.wait_for("pong: thanks from ping", 20s));
	CHECK(l_ping.finish() == 0);
	CHECK(l_pong.finish() == 0);
	CHECK(l_ping.lines() == std::vector<std::string>{"ping: the sea is calm", "ping: the wind rises"});
	CHECK(l_pong.lines() == std::vector<std::string>{"pong: any news? from ping", "pong: thanks from ping"});
}

TEST_CASE("the network example asks for its role") {
	cam::test::PeerProcess l_none(command(""));
	REQUIRE(l_none.started());
	CHECK(l_none.finish() == 2);
	CHECK(l_none.lines() == std::vector<std::string>{"usage: Network ping|pong [zenoh|mqtt [host [port]]]"});
}
