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

// How to use the ids of the agents (AgentId.h): each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <unordered_set>

#include <CPPActressMAS/Environment.h>

TEST_CASE("the characters of an id") {
	//! [text]
	constexpr cam::AgentId l_id = "ext";  // checked when compiling: at most 15 characters
	CHECK(l_id.view() == "ext");          // no copy, valid as long as the id
	CHECK(l_id.str() == "ext");
	CHECK(l_id.size() == 3);
	CHECK(cam::AgentId().empty());  // no agent
	//! [text]
}

TEST_CASE("an id from elsewhere") {
	//! [parse]
	// A text that a user typed or a file held: no exception when it is too long
	const std::optional<cam::AgentId> l_id = cam::AgentId::parse("sensor-1");
	REQUIRE(l_id);
	CHECK(l_id.value() == "sensor-1");
	CHECK_FALSE(cam::AgentId::parse("far too long for an id"));
	//! [parse]
}

TEST_CASE("new ids, in a set") {
	//! [generate]
	const cam::AgentId l_first = cam::AgentId::generate();  // random, as the environment gives to each agent
	const cam::AgentId l_second = cam::AgentId::generate();

	std::unordered_set<cam::AgentId> l_known;  // the standard containers hash it (AgentId::hash)
	l_known.insert(l_first);
	CHECK(l_known.contains(l_first));
	CHECK_FALSE(l_known.contains(l_second));
	CHECK(std::hash<cam::AgentId>{}(l_first) == l_first.hash());
	//! [generate]
}

TEST_CASE("an id in a JSON value") {
	//! [json]
	const cam::AgentId l_id = "sensor-1";
	const cam::json l_message = {{"reply-to", l_id}};  // to_json: a string
	CHECK(l_message.dump() == "{\"reply-to\":\"sensor-1\"}");
	CHECK(l_message.at("reply-to").get<cam::AgentId>() == l_id);  // from_json
	//! [json]
}
