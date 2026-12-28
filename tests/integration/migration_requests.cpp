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

// What the outside sees of an agent that moves between environments connected through the loopback: one that answers a
// request stays hidden where it arrives, and one made public is private there. Each environment runs one turn per
// start(), so the turns interleave deterministically on one thread. Agents record and never assert.

#include <doctest/doctest.h>

#include <chrono>
#include <map>
#include <string>
#include <utility>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

#include "Forger.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;

	cam::test::Recorder g_recorder;

	std::string code(const cam::Result<void>& p_result) {
		return p_result ? "ok" : to_string(p_result.error().m_code);
	}

	// Name of each environment, by id: agents only know their environment's id.
	std::map<std::string, std::string> g_labels;

	std::string label_of(const cam::Environment* p_environment) {
		return g_labels.at(p_environment->id());
	}

	// Moves once, at its first turn without a message, and answers "re:<text>" to whoever writes to it.
	struct Clerk final : cam::Agent {
		explicit Clerk(const std::string& p_name) : Agent(p_name) {}
		Clerk(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(name() + ":" + p_message->to_string() + "@" + label_of(environment()));
			send(p_message->sender(), "re:" + p_message->to_string());
		}
		void default_action() override {
			if (!m_target.empty()) {
				g_recorder.record(name() + ":move:" + code(move(std::exchange(m_target, {}))));
			}
		}
		[[nodiscard]] cam::json save_state() const override { return {{"target", m_target}}; }
		void load_state(const cam::json& p_state) override { m_target = p_state.at("target").get<std::string>(); }

	private:
		std::string m_target;
	};

	// Asks a clerk a question, and records who answers it.
	struct Asker final : cam::Agent {
		Asker(const std::string& p_name, cam::AgentId p_clerk) : Agent(p_name), m_clerk(p_clerk) {}
		void default_action() override {
			if (!m_asked) {
				m_asked = true;
				ask(m_clerk, "you?", 50, [this](const Replies& p_replies) {
					for (const auto& l_reply: p_replies) {
						g_recorder.record(name() + ":" + l_reply->sender_name() + ":" + l_reply->to_string() + ":" +
										  (l_reply->sender() == m_clerk ? "itself" : "another"));
					}
				});
			}
		}

	private:
		cam::AgentId m_clerk;
		bool m_asked = false;
	};

	// An environment that runs one turn per start(), in the namespace of these tests.
	struct Site final : cam::Environment {
		explicit Site(const std::string& p_name) :
				Environment({.m_turns = 1,
							 .m_mode = cam::Mode::Sequential,
							 .m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = "migration-clerk"},
							 .m_endpoint = {.m_name = p_name}}) {
			g_labels[id()] = p_name;
			register_agent_type<Clerk>("Clerk");
			REQUIRE(connect());
		}
	};

} // namespace

TEST_CASE("an agent that moved with a request answers it unseen; an agent of another environment sees it") {
	g_recorder.clear();
	Site l_a("A");
	Site l_b("B");
	const cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "migration-clerk"});
	const cam::AgentId l_clerk = l_a.add<Clerk>("clerk", l_b.id());
	l_a.answer_by("desk", "clerk");
	l_a.answer("after", [](const cam::Message&) { return "here"; });
	l_b.start();
	l_a.start();
	l_a.start();  // the clerk asks to move: it takes with it what comes now
	REQUIRE(g_recorder.contains("clerk:move:ok"));
	REQUIRE(l_client.wait_for_environment("A", 5s));
	auto l_far = l_client.ask("A", "desk", "far", 5s);
	// Asked after it by the same client: once A answers this one, it has the other. B does not run meanwhile
	const auto l_after = l_client.ask("A", "after", "", 5s);
	REQUIRE(cam::test::wait_until(
		[&] {
			l_a.start();
			return l_after.wait_for(0s) == std::future_status::ready;
		},
		5s, 1ms));
	auto l_near = l_a.ask("desk", "near", 5s);
	l_a.start();  // both wait with the clerk, which B has not accepted yet
	(void) cam::test::wait_until(
		[&] {
			l_b.start();
			l_a.start();
			return l_far.wait_for(1ms) == std::future_status::ready &&
				   l_near.wait_for(1ms) == std::future_status::ready;
		},
		5s);
	REQUIRE(l_far.wait_for(0s) == std::future_status::ready);
	REQUIRE(l_near.wait_for(0s) == std::future_status::ready);
	CHECK(g_recorder.contains("clerk:far@B"));
	CHECK(g_recorder.contains("clerk:near@B"));
	const auto l_from_far = l_far.get();
	const auto l_from_near = l_near.get();
	REQUIRE_MESSAGE(l_from_far, l_from_far.error().m_message);
	REQUIRE(l_from_near);
	CHECK(l_from_far.value()->sender().str() == "cam-environment");
	CHECK(l_from_far.value()->sender_name() == "B");
	CHECK(l_from_near.value()->sender().str() == "cam-environment");
	CHECK(l_from_near.value()->sender_name() == "B");
	// Between agents nobody signs in the place of another
	l_a.add<Asker>("asker", l_clerk);
	(void) cam::test::wait_until(
		[&] {
			l_a.start();
			l_b.start();
			return g_recorder.contains("asker:clerk:re:you?:itself");
		},
		5s);
	CHECK(g_recorder.contains("asker:clerk:re:you?:itself"));
}

TEST_CASE("an agent that moved with the request of a client writes neither its id nor its name on the network") {
	g_recorder.clear();
	Site l_a("A");
	Site l_b("B");
	const cam::AgentId l_clerk = l_a.add<Clerk>("clerk", l_b.id());
	l_a.answer_by("desk", "clerk");
	cam::test::Forger l_forger("migration-clerk");
	l_b.start();
	l_a.start();
	l_a.start();  // the clerk asks to move
	REQUIRE(g_recorder.contains("clerk:move:ok"));
	const auto l_answer = l_forger.ask(l_a.id(), "desk", "far", [&l_a, &l_b] {
		l_a.start();  // first: the request waits with the clerk, which B has not accepted yet
		l_b.start();
	});
	REQUIRE(l_answer);
	CHECK(g_recorder.contains("clerk:far@B"));
	CHECK(l_answer->m_target_name.empty());  // an answer, not a refusal
	CHECK(l_answer->m_sender_environment == l_b.id());
	CHECK(l_answer->m_sender_agent == "cam-environment");
	CHECK(l_answer->m_sender_agent != l_clerk.str());
	CHECK(l_answer->m_sender_name == "B");
}

TEST_CASE("a public agent that moves is private where it arrives, until that environment opens it") {
	g_recorder.clear();
	Site l_a("A");
	Site l_b("B");
	const cam::AgentId l_clerk = l_a.add<Clerk>("clerk", l_b.id());
	REQUIRE(l_a.make_public(l_clerk));
	l_b.start();
	(void) cam::test::wait_until(
		[&] {
			l_a.start();
			l_b.start();
			return l_a.agents_count() == 0 && l_b.agents_count() == 1;
		},
		5s);
	REQUIRE(l_b.agent_by_name("clerk") == l_clerk);
	const auto l_code = [](cam::FutureReply p_reply) {
		REQUIRE(p_reply.wait_for(0s) == std::future_status::ready);
		const auto l_reply = p_reply.get();
		return l_reply ? std::string("answered") : std::string(to_string(l_reply.error().m_code));
	};
	CHECK(l_code(l_a.ask("clerk", "hi", 5s)) == "unknown destination");
	CHECK(l_code(l_b.ask("clerk", "hi", 5s)) == "unknown destination");
	CHECK_FALSE(l_a.make_public(l_clerk));  // no longer its environment
	REQUIRE(l_b.make_public(l_clerk));
	auto l_open = l_b.ask("clerk", "hi", 5s);
	l_b.start();
	l_b.start();
	CHECK(l_code(std::move(l_open)) == "answered");
}
