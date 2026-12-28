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

// What a send takes, and what the message then carries: a text, bytes, a JSON value or any type that converts to one,
// from an agent and from outside, the same way by id, by name, by part of a name and to all.

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"

namespace {

	using cam::Mode;
	using namespace std::chrono_literals;

	cam::test::Recorder g_recorder;

	// A type of the program that converts to JSON
	struct Order {
		std::string m_item;
		int m_quantity = 0;
	};

	void to_json(cam::json& p_json, const Order& p_order) {
		p_json = cam::json{{"item", p_order.m_item}, {"quantity", p_order.m_quantity}};
	}

	// The kind of a message, then its content
	std::string described(const cam::MessagePointer& p_message) {
		switch (p_message->kind()) {
			case cam::ContentKind::Text: return "text " + p_message->as_text();
			case cam::ContentKind::Json: return "json " + p_message->as_json().dump();
			case cam::ContentKind::Bytes: return "bytes " + std::to_string(p_message->as_bytes().size());
			case cam::ContentKind::None:
			default: return "none";
		}
	}

	struct Hearer final : cam::Agent {
		explicit Hearer(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(name() + ": " + described(p_message));
			if (p_message->kind() == cam::ContentKind::Json) {
				send(p_message->sender(), p_message->as_json());
			}
		}
	};

	// Gives each content a send takes to a function that sends it
	template<typename Send> void every_content(Send&& p_send) {
		char l_buffer[] = "buffer";
		const char* const l_null = nullptr;
		const std::string l_kept = "kept";
		const cam::json l_value = {{"a", 1}};
		p_send("literal");
		p_send(l_buffer);
		p_send(l_null);
		p_send(l_kept);
		p_send(std::string("given"));
		p_send(std::string_view("view"));
		p_send(cam::Text("shared"));
		p_send(std::vector<std::uint8_t>{1, 2, 3});
		p_send(l_value);
		p_send(cam::json("word"));
		p_send(Order{"apple", 3});
		p_send(12);
		p_send(std::make_shared<const cam::json>(l_value));
		p_send(cam::MessageContent());
	}

	const std::vector<std::string> s_described{"text literal",
											   "text buffer",
											   "text ",
											   "text kept",
											   "text given",
											   "text view",
											   "text shared",
											   "bytes 3",
											   R"(json {"a":1})",
											   R"(json "word")",
											   R"(json {"item":"apple","quantity":3})",
											   "json 12",
											   R"(json {"a":1})",
											   "none"};

	// Sends every content to a hearer, in one of the ways to send
	struct Speaker final : cam::Agent {
		Speaker(const std::string& p_name, std::string p_way) : Agent(p_name), m_way(std::move(p_way)) {}
		void setup() override {
			const cam::AgentId l_hearer = agent_by_name("hearer").value();
			every_content([&]<typename C>(C&& p_content) {
				if (m_way == "id") {
					send(l_hearer, std::forward<C>(p_content));
				} else if (m_way == "ids") {
					send(std::vector<cam::AgentId>{l_hearer}, std::forward<C>(p_content));
				} else if (m_way == "name") {
					send_by_name("hearer", std::forward<C>(p_content));
				} else if (m_way == "fragment") {
					send_by_fragment_name("ear", std::forward<C>(p_content));
				} else {
					broadcast(std::forward<C>(p_content));
				}
			});
			stop();
		}

	private:
		std::string m_way;
	};

	// Sends to the first agent of a name, or of a part of a name, then to all of them
	struct Caller final : cam::Agent {
		explicit Caller(const std::string& p_name) : Agent(p_name) {}
		void setup() override {
			send_by_name("twin", "one");
			send_by_name("twin", "both", {.m_to_all = true});
			send_by_fragment_name("twi", "first");
			send_by_fragment_name("twi", "three", {.m_to_all = true});
			stop();
		}
	};

	void add_twins(cam::Environment& p_environment) {
		for (const char* l_name: {"twin", "twin", "twig"}) {
			p_environment.add<Hearer>(l_name);
		}
	}

	void check_twins() {
		CHECK(g_recorder.count_of("twin: text one") == 1);
		CHECK(g_recorder.count_of("twin: text both") == 2);
		CHECK(g_recorder.count_of("twin: text first") == 1);
		CHECK(g_recorder.count_of("twig: text first") == 0);
		CHECK(g_recorder.count_of("twin: text three") == 2);
		CHECK(g_recorder.count_of("twig: text three") == 1);
	}

	void check_heard() {
		for (const std::string& l_line: s_described) {
			CAPTURE(l_line);
			CHECK(g_recorder.contains("hearer: " + l_line));
		}
	}

} // namespace

TEST_SUITE("content") {

	TEST_CASE("an agent sends every content, whatever the way to send") {
		for (const std::string l_way: {"id", "ids", "name", "fragment", "all"}) {
			CAPTURE(l_way);
			g_recorder.clear();
			cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
			l_environment.add<Hearer>("hearer");
			l_environment.add<Speaker>("speaker", l_way);
			l_environment.start();
			check_heard();
			CHECK(g_recorder.count_of(R"(hearer: json {"a":1})") == 2);
		}
	}

	TEST_CASE("the outside sends every content, whatever the way to send") {
		for (const std::string l_way: {"id", "name", "fragment", "all"}) {
			CAPTURE(l_way);
			g_recorder.clear();
			cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
			const cam::AgentId l_hearer = l_environment.add<Hearer>("hearer");
			every_content([&]<typename C>(C&& p_content) {
				if (l_way == "id") {
					(void) l_environment.send("ext", l_hearer, std::forward<C>(p_content));
				} else if (l_way == "name") {
					(void) l_environment.send_by_name("ext", "hearer", std::forward<C>(p_content));
				} else if (l_way == "fragment") {
					(void) l_environment.send_by_fragment_name("ext", "ear", std::forward<C>(p_content));
				} else {
					(void) l_environment.broadcast("ext", std::forward<C>(p_content));
				}
			});
			l_environment.start();
			check_heard();
		}
	}

	TEST_CASE("a list in braces is a JSON value") {
		g_recorder.clear();
		cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
		const cam::AgentId l_hearer = l_environment.add<Hearer>("hearer");
		REQUIRE(l_environment.send("ext", l_hearer, {{"key", "value"}}));
		l_environment.start();
		CHECK(g_recorder.contains(R"(hearer: json {"key":"value"})"));
	}

	TEST_CASE("an agent reaches the first agent of a name, or all of them with m_to_all") {
		g_recorder.clear();
		cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
		add_twins(l_environment);
		l_environment.add<Caller>("caller");
		l_environment.start();
		check_twins();
	}

	TEST_CASE("the outside reaches the first agent of a name, or all of them with m_to_all") {
		g_recorder.clear();
		cam::Environment l_environment({.m_turns = 2, .m_mode = Mode::Sequential});
		add_twins(l_environment);
		REQUIRE(l_environment.send_by_name("ext", "twin", "one"));
		REQUIRE(l_environment.send_by_name("ext", "twin", "both", {.m_to_all = true}));
		REQUIRE(l_environment.send_by_fragment_name("ext", "twi", "first"));
		REQUIRE(l_environment.send_by_fragment_name("ext", "twi", "three", {.m_to_all = true}));
		l_environment.start();
		check_twins();
	}

	TEST_CASE("a question from outside takes the same contents") {
		g_recorder.clear();
		cam::Environment l_environment({.m_turns = 3, .m_mode = Mode::Sequential});
		l_environment.add<Hearer>("hearer");
		l_environment.answer_by("hear", "hearer");
		cam::FutureReply l_of_a_type = l_environment.ask("hear", Order{"pear", 2}, 5s);
		cam::FutureReply l_of_a_list = l_environment.ask("hear", {{"key", "value"}}, 5s);
		l_environment.start();
		const auto l_first = l_of_a_type.get();
		const auto l_second = l_of_a_list.get();
		REQUIRE(l_first);
		REQUIRE(l_second);
		CHECK(l_first.value()->as_json() == cam::json(Order{"pear", 2}));
		CHECK(l_second.value()->as_json() == cam::json{{"key", "value"}});
	}

} // TEST_SUITE
