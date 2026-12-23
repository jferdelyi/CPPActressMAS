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

// How to read a message (Message.h): each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [kind]
	// What a message carries, whatever its kind
	std::string describe(const cam::Message& p_message) {
		switch (p_message.kind()) {
			case cam::ContentKind::Text: return "a text: " + p_message.as_text();
			case cam::ContentKind::Json: return "a value: " + p_message.as_json().dump();
			case cam::ContentKind::Bytes: return std::to_string(p_message.as_bytes().size()) + " bytes";
			case cam::ContentKind::None: break;
		}
		return "nothing";
	}
	//! [kind]

	//! [pointer]
	// Keeps the last two messages: a MessagePointer kept is a message kept, without a copy
	class Archivist final : public cam::Agent {
		public:
			cam::MessagePointer m_last;
			cam::MessagePointer m_previous;

			explicit Archivist(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				m_previous.swap(m_last);
				m_last = p_message;
			}

			void forget() {
				m_last.reset();
				m_previous.reset();
			}
	};
	//! [pointer]

} // namespace

TEST_CASE("a message says what it carries") {
	const std::vector<std::uint8_t> l_bytes = {1, 2, 3};
	CHECK(describe(cam::Message("ada", "bob", std::string("hello"))) == "a text: hello");
	CHECK(describe(cam::Message("ada", "bob", json{{"x", 1}})) == "a value: {\"x\":1}");
	CHECK(describe(cam::Message("ada", "bob", l_bytes.data(), l_bytes.size())) == "3 bytes");
	CHECK(describe(cam::Message()) == "nothing");
}

TEST_CASE("a message as a value, as a text, as a line of a log") {
	//! [text]
	const cam::Message l_message("ada", "bob", json{{"x", 1}});
	CHECK(l_message.content().at("x") == 1);         // a JSON value, whatever the kind: a text becomes a JSON string
	CHECK(l_message.to_string() == "{\"x\":1}");     // a text, whatever the kind
	CHECK(l_message.format() == "[ada -> bob]: {\"x\":1}");  // with the ids; Agent::format puts the names
	//! [text]
}

TEST_CASE("a command in words") {
	//! [parse]
	const cam::Message l_message("ada", "bob", std::string("move north fast"));

	const auto [l_action, l_words] = l_message.parse();
	CHECK(l_action == "move");
	CHECK(l_words == std::vector<std::string>{"north", "fast"});

	CHECK(l_message.parse_rest().second == "north fast");  // the other words, in one text
	CHECK(l_message.parse_one().second == "north");        // the second word alone; throws if there is none
	//! [parse]
	CHECK_THROWS_AS((void) cam::Message("ada", "bob", std::string("stop")).parse_one(), std::out_of_range);
}

TEST_CASE("where a message goes and where it comes from") {
	//! [address]
	const cam::Message l_message("ada", "bob", std::string("hello"));
	CHECK(l_message.get_receiver() == "bob");
	CHECK(l_message.get_sender_environment().empty());  // the id of its environment when it comes from another one
	//! [address]
}

TEST_CASE("the content as it was given") {
	//! [content]
	// To pass a content on as it is, whatever its kind
	const cam::Message l_received("ada", "bob", cam::MessageContent(cam::Text("a long text")));
	const cam::Message l_passed_on("bob", "eve", l_received.get_content());

	// A shared text: both messages hold the same characters
	const auto& l_text = std::get<cam::Text>(l_received.get_content());
	CHECK(l_text.str() == "a long text");
	CHECK(&l_text.str() == &std::get<cam::Text>(l_passed_on.get_content()).str());
	//! [content]
}

TEST_CASE("an agent keeps messages") {
	cam::Environment l_environment({.m_turns = 4, .m_mode = cam::EnvironmentMasMode::Sequential});
	const auto l_archivist = std::make_shared<Archivist>("archivist");
	const cam::AgentId l_id = l_environment.add(l_archivist);
	REQUIRE(l_environment.send_content("ext", l_id, std::string("first")));
	REQUIRE(l_environment.send_content("ext", l_id, std::string("second")));
	l_environment.start();
	REQUIRE(l_archivist->m_last);
	REQUIRE(l_archivist->m_previous);
	CHECK(l_archivist->m_last->as_text() == "second");
	CHECK(l_archivist->m_previous->as_text() == "first");
	//! [get]
	const cam::Message* l_message = l_archivist->m_last.get();  // valid as long as a pointer keeps the message
	CHECK(l_message->as_text() == "second");
	//! [get]
	l_archivist->forget();
	CHECK_FALSE(l_archivist->m_last);
	CHECK_FALSE(l_archivist->m_previous);
}
