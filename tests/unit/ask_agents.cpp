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

// What an agent waits for: the replies of the agents it asks (Agent::ask), a number of turns (Agent::after), the number of
// the turn (Agent::turn). Each reply goes to its question and never to action(), the wait ends with the last reply or
// at its delay, a late reply is dropped, a stopped agent hears nothing, and a move leaves the questions behind.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	constexpr Mode s_modes[] = {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel};

	cam::test::Recorder g_recorder;

	// An agent written by its test: what it does at its setup, for a message, and without any
	struct Scripted final : cam::Agent {
		explicit Scripted(const std::string& p_name) : Agent(p_name) {}
		void setup() override {
			if (m_on_setup) {
				m_on_setup(*this);
			}
		}
		void action(const cam::MessagePointer& p_message) override {
			if (m_on_message) {
				m_on_message(*this, p_message);
			} else {
				g_recorder.record(get_name() + " got " + p_message->to_string());
			}
		}
		void default_action() override {
			if (m_on_idle) {
				m_on_idle(*this);
			}
		}
		using Agent::after;
		using Agent::ask;
		using Agent::find_environment;
		using Agent::turn;
		std::function<void(Scripted&)> m_on_setup;
		std::function<void(Scripted&, const cam::MessagePointer&)> m_on_message;
		std::function<void(Scripted&)> m_on_idle;
	};

	std::shared_ptr<Scripted> scripted(const std::string& p_name) {
		return std::make_shared<Scripted>(p_name);
	}

	// Answers every question with its name
	std::shared_ptr<Scripted> answering(const std::string& p_name) {
		auto l_agent = scripted(p_name);
		l_agent->m_on_message = [](Scripted& p_self, const cam::MessagePointer& p_message) {
			p_self.send(p_message->get_sender(), p_self.get_name());
		};
		return l_agent;
	}

	// Hears every question, and says nothing
	std::shared_ptr<Scripted> silent(const std::string& p_name) {
		auto l_agent = scripted(p_name);
		l_agent->m_on_message = [](Scripted&, const cam::MessagePointer&) {};
		return l_agent;
	}

	cam::EnvironmentConfig turns(const int p_turns, const Mode p_mode) {
		return {.m_turns = p_turns, .m_mode = p_mode};
	}

	cam::EnvironmentConfig named(const std::string& p_name, const std::string& p_namespace, const Mode p_mode) {
		return {.m_mode = p_mode,
				.m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace},
				.m_endpoint = {.m_name = p_name},
				.m_stop_if_empty = false};
	}

}  // namespace

CAM_AGENT_TYPE(Scripted);

TEST_CASE("many agents ask many others: each reply goes to its question, which ends with the last one") {
	for (const Mode l_mode: s_modes) {
		g_recorder.clear();
		cam::Environment l_environment(turns(12, l_mode));
		std::vector<cam::AgentId> l_ids;
		for (int i = 0; i < 200; i++) {
			l_ids.push_back(l_environment.add(answering("w" + std::to_string(i))));
		}
		std::atomic<int> l_ends{0};
		std::atomic<int> l_replies{0};
		std::atomic<int> l_last_turn{0};
		for (int i = 0; i < 40; i++) {
			const auto l_asker = scripted("asker");
			l_asker->m_on_setup = [&](Scripted& p_self) {
				p_self.ask(l_ids, "who?", 10, [&, l_self = &p_self](const cam::Agent::Replies& p_replies) {
					l_ends++;
					l_replies += static_cast<int>(p_replies.size());
					l_last_turn = std::max(l_last_turn.load(), l_self->turn());
				});
			};
			l_environment.add(l_asker);
		}
		l_environment.start();
		CHECK(l_ends.load() == 40);
		CHECK(l_replies.load() == 40 * 200);
		CHECK(l_last_turn.load() <= 2);
		CHECK(g_recorder.entries().empty());  // action() saw none of them
	}
}

TEST_CASE("a silent agent costs the delay, no more, and the replies that came are given") {
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(12, l_mode));
		const std::vector<cam::AgentId> l_ids = {l_environment.add(answering("yes")), l_environment.add(silent("no"))};
		std::vector<std::string> l_heard;
		int l_turn = -1;
		int l_calls = 0;
		const auto l_asker = scripted("asker");
		l_asker->m_on_setup = [&](Scripted& p_self) {
			p_self.ask(l_ids, "who?", 6, [&, l_self = &p_self](const cam::Agent::Replies& p_replies) {
				for (const auto& l_reply: p_replies) {
					l_heard.push_back(l_reply->get_sender_name() + ":" + l_reply->as_text());
				}
				l_turn = l_self->turn();
				l_calls++;
			});
		};
		l_environment.add(l_asker);
		l_environment.start();
		CHECK(l_heard == std::vector<std::string>{"yes:yes"});
		CHECK(l_turn == 6);
		CHECK(l_calls == 1);
	}
}

TEST_CASE("nobody to wait for: what follows runs in the next turn") {
	cam::Environment l_environment(turns(5, Mode::Sequential));
	std::vector<int> l_turns;
	const auto l_asker = scripted("asker");
	l_asker->m_on_setup = [&](Scripted& p_self) {
		const auto l_then = [&, l_self = &p_self](const cam::Agent::Replies& p_replies) {
			CHECK(p_replies.empty());
			l_turns.push_back(l_self->turn());
		};
		p_self.ask(std::vector<cam::AgentId>{}, "anyone?", 4, l_then);
		p_self.ask(cam::AgentId::generate(), "anyone?", 4, l_then);  // an id that no environment hosts
	};
	l_environment.add(l_asker);
	l_environment.start();
	CHECK(l_turns == std::vector<int>{1, 1});
}

TEST_CASE("a late reply is dropped, and an agent that stopped hears nothing") {
	for (const Mode l_mode: s_modes) {
		g_recorder.clear();
		cam::Environment l_environment(turns(12, l_mode));
		std::atomic<int> l_late{0};
		const auto l_slow = scripted("slow");
		l_slow->m_on_message = [&](Scripted& p_self, const cam::MessagePointer& p_message) {
			p_self.after(4, [&, l_self = &p_self, l_sender = p_message->get_sender()] {
				l_late += l_self->send(l_sender, "at last") ? 0 : 1;  // the address is dead
			});
		};
		const cam::AgentId l_slow_id = l_environment.add(l_slow);
		std::atomic<int> l_empty{0};
		std::atomic<int> l_stray{0};
		const auto l_asker = scripted("asker");
		l_asker->m_on_setup = [&](Scripted& p_self) {
			p_self.ask(l_slow_id, "?", 2, [&](const cam::Agent::Replies& p_replies) { l_empty += p_replies.empty(); });
		};
		l_environment.add(l_asker);
		const auto l_gone = scripted("gone");
		l_gone->m_on_setup = [&](Scripted& p_self) {
			p_self.ask(l_slow_id, "?", 8, [&](const cam::Agent::Replies&) { l_stray++; });
			p_self.after(1, [&] { l_stray++; });
			p_self.stop();
		};
		l_environment.add(l_gone);
		l_environment.start();
		CHECK(l_empty.load() == 1);
		CHECK(l_late.load() >= 1);
		CHECK(l_stray.load() == 0);
		CHECK(g_recorder.entries().empty());
	}
}

TEST_CASE("after a number of turns, and again from there; the agent goes on in the meantime") {
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(10, l_mode));
		std::vector<int> l_due;
		std::vector<int> l_idle;
		const auto l_agent = scripted("a");
		l_agent->m_on_setup = [&](Scripted& p_self) {
			p_self.after(3, [&, l_self = &p_self] {
				l_due.push_back(l_self->turn());
				l_self->after(2, [&, l_self] { l_due.push_back(l_self->turn()); });
			});
		};
		l_agent->m_on_idle = [&](Scripted& p_self) { l_idle.push_back(p_self.turn()); };
		l_environment.add(l_agent);
		l_environment.start();
		CHECK(l_due == std::vector<int>{3, 5});
		CHECK(l_idle == std::vector<int>{1, 2, 4, 6, 7, 8, 9});  // a turn that does what was due is not idle
	}
}

TEST_CASE("the messages go on while it waits, and stopping in one leaves the rest undone") {
	cam::Environment l_environment(turns(12, Mode::Sequential));
	int l_messages = 0;
	int l_due = 0;
	const auto l_agent = scripted("a");
	l_agent->m_on_setup = [&](Scripted& p_self) {
		p_self.after(3, [&, l_self = &p_self] {
			l_due++;
			l_self->stop();
		});
		p_self.after(3, [&] { l_due += 100; });
	};
	l_agent->m_on_message = [&](Scripted&, const cam::MessagePointer&) { l_messages++; };
	const cam::AgentId l_id = l_environment.add(l_agent);
	const auto l_writer = scripted("writer");
	l_writer->m_on_idle = [&](Scripted& p_self) { p_self.send(l_id, "still there?"); };
	l_environment.add(l_writer);
	l_environment.start();
	CHECK(l_messages == 2);  // written at the turns 1 and 2, read at the turns 2 and 3
	CHECK(l_due == 1);
	CHECK(l_environment.agents_count() == 1);
}

TEST_CASE("a question is a text, a JSON value, bytes or a shared text") {
	g_recorder.clear();
	cam::Environment l_environment(turns(3, Mode::Sequential));
	const auto l_reader = scripted("reader");
	const cam::AgentId l_id = l_environment.add(l_reader);
	const auto l_asker = scripted("asker");
	l_asker->m_on_setup = [&](Scripted& p_self) {
		const auto l_then = [](const cam::Agent::Replies&) {};
		p_self.ask(l_id, "literal", 2, l_then);
		p_self.ask(l_id, std::string("string"), 2, l_then);
		p_self.ask(l_id, cam::Text("shared"), 2, l_then);
		p_self.ask(l_id, json{{"a", 1}}, 2, l_then);
		p_self.ask(l_id, std::vector<std::uint8_t>{1, 2, 3}, 2, l_then);
	};
	std::vector<cam::ContentKind> l_kinds;
	l_reader->m_on_message = [&](Scripted&, const cam::MessagePointer& p_message) {
		l_kinds.push_back(p_message->kind());
	};
	l_environment.add(l_asker);
	l_environment.start();
	using cam::ContentKind;
	CHECK(l_kinds == std::vector<ContentKind>{ContentKind::Text, ContentKind::Text, ContentKind::Text,
											  ContentKind::Json, ContentKind::Bytes});
}

TEST_CASE("an agent asks across environments") {
	for (const Mode l_mode: {Mode::Sequential, Mode::Parallel}) {
		cam::Environment l_here(named("here", "ask-across", l_mode));
		cam::Environment l_there(named("there", "ask-across", l_mode));
		const std::vector<cam::AgentId> l_ids = {l_there.add(answering("far")), l_here.add(answering("near"))};
		std::atomic<int> l_replies{-1};
		const auto l_asker = scripted("asker");
		l_asker->m_on_idle = [&, l_has_asked = false](Scripted& p_self) mutable {
			if (l_has_asked || !p_self.find_environment("there")) {
				return;
			}
			l_has_asked = true;
			p_self.ask(l_ids, "who?", 1000000000,
					   [&](const cam::Agent::Replies& p_replies) { l_replies = static_cast<int>(p_replies.size()); });
		};
		l_here.add(l_asker);
		const cam::Run l_there_run = l_there.start_in_background();
		const cam::Run l_here_run = l_here.start_in_background();
		CHECK(cam::test::wait_until([&] { return l_replies.load() == 2; }, 10s));
	}
}

TEST_CASE("a move that takes place leaves the questions behind, one that does not keeps them") {
	for (const bool l_is_accepted: {true, false}) {
		g_recorder.clear();
		cam::Environment l_home(named("home", "ask-move", Mode::Sequential));
		cam::EnvironmentConfig l_config = named("target", "ask-move", Mode::Sequential);
		if (!l_is_accepted) {
			l_config.m_accepted_agent_types = std::vector<std::string>{};
		}
		cam::Environment l_target(l_config);
		std::atomic<int> l_replies{0};
		const auto l_mover = scripted("mover");
		// Its question and its move leave in the same turn: the reply is in its messages when the offer is made
		l_mover->m_on_idle = [&, l_is_gone = false](Scripted& p_self) mutable {
			const auto l_there = p_self.find_environment("target");
			if (l_is_gone || !l_there) {
				return;
			}
			l_is_gone = true;
			p_self.ask(p_self.get_first_agent_by_name("near").value(), "who?", 1000000000,
					   [&](const cam::Agent::Replies& p_replies) { l_replies += static_cast<int>(p_replies.size()); });
			CHECK(p_self.move(*l_there));
		};
		l_home.add(l_mover);
		l_home.add(answering("near"));
		{
			const cam::Run l_target_run = l_target.start_in_background();
			const cam::Run l_home_run = l_home.start_in_background();
			if (l_is_accepted) {
				CHECK(cam::test::wait_until([&] { return l_target.agents_count() == 1 && l_home.agents_count() == 1; },
											10s));
				std::this_thread::sleep_for(50ms);
			} else {
				CHECK(cam::test::wait_until([&] { return l_replies.load() == 1; }, 10s));
			}
		}
		CHECK(l_replies.load() == (l_is_accepted ? 0 : 1));
		CHECK(g_recorder.entries().empty());  // the reply never becomes a message, here nor there
	}
}

TEST_CASE("an agent kept longer than its environment, or given to another one, waits for nothing any more") {
	int l_calls = 0;
	const auto l_agent = scripted("kept");
	l_agent->m_on_setup = [&](Scripted& p_self) {
		p_self.ask(p_self.get_id(), "?", 100, [&](const cam::Agent::Replies&) { l_calls++; });
		p_self.after(100, [&] { l_calls++; });
	};
	l_agent->m_on_message = [](Scripted&, const cam::MessagePointer&) {};
	{
		cam::Environment l_first(turns(1, Mode::Sequential));
		l_first.add(l_agent);
		l_first.start();
	}
	cam::Environment l_second(turns(200, Mode::Sequential));
	l_second.add(l_agent);
	l_second.start();
	CHECK(l_calls == 0);
}

TEST_CASE("the turn has the number that turn_finished gives, and goes on over the simulations") {
	struct Counted final : cam::Environment {
		using Environment::Environment;
		void turn_finished(const int p_turn) override { m_finished.push_back(p_turn); }
		std::vector<int> m_finished;
	};
	Counted l_environment(turns(3, Mode::Sequential));
	std::vector<int> l_turns;
	const auto l_agent = scripted("a");
	l_agent->m_on_setup = [&](Scripted& p_self) { l_turns.push_back(p_self.turn()); };
	l_agent->m_on_idle = l_agent->m_on_setup;
	l_environment.add(l_agent);
	l_environment.start();
	CHECK(l_turns == std::vector<int>{0, 1, 2});
	CHECK(l_turns == l_environment.m_finished);
	l_environment.continue_simulation(2);
	CHECK(l_turns == std::vector<int>{0, 1, 2, 3, 4});
}

TEST_CASE("an agent in no environment, or less than one turn, is told so") {
	Scripted l_early("early");
	CHECK_THROWS_AS((void) l_early.turn(), std::logic_error);
	CHECK_THROWS_AS(l_early.after(1, [] {}), std::logic_error);
	CHECK_THROWS_AS(l_early.ask(l_early.get_id(), "?", 1, [](const cam::Agent::Replies&) {}), std::logic_error);
	cam::Environment l_environment(turns(1, Mode::Sequential));
	const auto l_agent = scripted("a");
	l_environment.add(l_agent);
	CHECK_THROWS_WITH_AS(l_agent->after(0, [] {}), "an agent waits one turn at least, not 0", std::invalid_argument);
	CHECK_THROWS_AS(l_agent->ask(l_agent->get_id(), "?", -1, [](const cam::Agent::Replies&) {}), std::invalid_argument);
}
