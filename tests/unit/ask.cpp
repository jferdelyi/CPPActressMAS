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

// A request from outside the agents (Environment::ask): the agent that answers it (Environment::answer_by) replies to
// its sender as it answers anyone, and the reply resolves the future of the caller; or the future ends with UnknownDestination at once, Timeout at its deadline,
// Cancelled when the environment ends first. A service calls it from its own threads while the environment runs.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::Mode;
	using cam::ErrorCode;

	cam::test::Recorder g_recorder;

	// Set by a test when its agents may leave
	std::atomic<bool> g_stop{false};

	// Answers "re:<text>" to the sender of each text, as an ActressMAS agent answers anyone; keeps "silent" unanswered,
	// answers "slow" 400 ms later and records what that late send gave.
	struct Answerer final : cam::Agent {
		explicit Answerer(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			const std::string& l_text = p_message->as_text();
			if (l_text == "silent") {
				return;
			}
			if (l_text == "slow") {
				m_slow_sender = p_message->sender();
				m_slow_at = std::chrono::steady_clock::now() + 400ms;
				return;
			}
			(void) send(p_message->sender(), "re:" + l_text);
		}
		void default_action() override {
			if (m_slow_sender && std::chrono::steady_clock::now() >= m_slow_at) {
				const auto l_sent = send(*m_slow_sender, std::string("re:slow"));
				g_recorder.record(l_sent ? "late:sent" : std::string("late:") + cam::to_string(l_sent.error().m_code));
				m_slow_sender.reset();
			}
			if (g_stop.load()) {
				stop();
			}
		}
		std::optional<cam::AgentId> m_slow_sender;
		std::chrono::steady_clock::time_point m_slow_at;
	};

	// An environment that runs in its own thread until the test lets its agents leave
	struct Running {
		explicit Running(const Mode p_mode) :
				m_environment(
					cam::EnvironmentConfig{.m_turns = 0, .m_mode = p_mode, .m_endpoint = {.m_name = "site"}}) {
			g_stop = false;
			g_recorder.clear();
			m_answerer = m_environment.add<Answerer>("answerer");
			m_environment.answer_by("repeat", "answerer");
			m_thread = std::thread(&cam::Environment::start, &m_environment);
		}
		~Running() {
			g_stop = true;
			m_thread.join();
		}
		cam::Environment m_environment;
		cam::AgentId m_answerer;
		std::thread m_thread;
	};

	// The reply, or the code of the error
	std::string outcome(cam::FutureReply& p_reply) {
		if (p_reply.wait_for(10s) != std::future_status::ready) {
			return "not resolved";
		}
		const auto l_result = p_reply.get();
		return l_result ? l_result.value()->as_text() : std::string("error:") + cam::to_string(l_result.error().m_code);
	}

}  // namespace

TEST_CASE("an agent asked from outside answers its sender, and the reply resolves the request") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel}) {
		CAPTURE(static_cast<int>(l_mode));
		Running l_running(l_mode);
		auto l_reply = l_running.m_environment.ask("repeat", std::string("hello"), 5s);
		REQUIRE(l_reply.wait_for(10s) == std::future_status::ready);
		const auto l_result = l_reply.get();
		REQUIRE(l_result);
		CHECK(l_result.value()->as_text() == "re:hello");
		CHECK(l_result.value()->sender().str() == "cam-environment");
		CHECK(l_result.value()->sender_name() == "site");
	}
}

TEST_CASE("an agent answers two requests, and is not reached by its own name") {
	Running l_running(Mode::Parallel);
	l_running.m_environment.answer_by("greet", "answerer");
	auto l_greeting = l_running.m_environment.ask("greet", std::string("hi"), 5s);
	CHECK(outcome(l_greeting) == "re:hi");
	auto l_repeated = l_running.m_environment.ask("repeat", std::string("hi"), 5s);
	CHECK(outcome(l_repeated) == "re:hi");
	auto l_by_name = l_running.m_environment.ask("answerer", std::string("hi"), 5s);
	CHECK(outcome(l_by_name) == "error:unknown destination");
}

TEST_CASE("a request to nobody fails at once with UnknownDestination") {
	Running l_running(Mode::Parallel);
	l_running.m_environment.answer_by("open", "nobody");
	// Nobody answers it, not even the agent of that name; then the agent that answers it is not there
	for (const std::string l_request: {"close", "answerer", "open"}) {
		CAPTURE(l_request);
		auto l_reply = l_running.m_environment.ask(l_request, std::string("anyone?"), 5s);
		CHECK(l_reply.wait_for(0s) == std::future_status::ready);
		CHECK(outcome(l_reply) == "error:unknown destination");
	}
}

TEST_CASE("a request without reply ends with Timeout at its deadline") {
	Running l_running(Mode::Parallel);
	const auto l_start = std::chrono::steady_clock::now();
	auto l_reply = l_running.m_environment.ask("repeat", std::string("silent"), 200ms);
	CHECK(outcome(l_reply) == "error:timeout");
	CHECK(std::chrono::steady_clock::now() - l_start >= 200ms);
}

TEST_CASE("a reply after the deadline is dropped and its sender told") {
	Running l_running(Mode::Parallel);
	auto l_reply = l_running.m_environment.ask("repeat", std::string("slow"), 100ms);
	CHECK(outcome(l_reply) == "error:timeout");
	// The answerer sends 400 ms after the request: the request has ended, the address is no one
	const auto l_deadline = std::chrono::steady_clock::now() + 5s;
	while (g_recorder.count() == 0 && std::chrono::steady_clock::now() < l_deadline) {
		std::this_thread::sleep_for(10ms);
	}
	CHECK(g_recorder.contains("late:unknown destination"));
}

TEST_CASE("a request still waiting when the environment ends is cancelled") {
	cam::FutureReply l_reply;
	{
		cam::Environment l_environment(cam::EnvironmentConfig{.m_turns = 0, .m_mode = Mode::Parallel});
		l_environment.add<Answerer>("answerer");
		l_environment.answer_by("repeat", "answerer");
		// Never started: the answerer holds the request in its inbox and never acts
		l_reply = l_environment.ask("repeat", std::string("hello"), 10s);
		CHECK(l_reply.wait_for(0s) == std::future_status::timeout);
	}
	CHECK(outcome(l_reply) == "error:cancelled");
}

TEST_CASE("requests from several threads at once each get their own reply") {
	Running l_running(Mode::Parallel);
	constexpr int THREADS = 8;
	constexpr int REQUESTS = 100;
	std::atomic<int> l_right{0};
	std::vector<std::thread> l_callers;
	for (int t = 0; t < THREADS; t++) {
		l_callers.emplace_back([&l_running, &l_right, t] {
			for (int n = 0; n < REQUESTS; n++) {
				const std::string l_text = std::to_string(t) + "-" + std::to_string(n);
				auto l_reply = l_running.m_environment.ask("repeat", l_text, 10s);
				if (outcome(l_reply) == "re:" + l_text) {
					l_right.fetch_add(1);
				}
			}
		});
	}
	for (auto& l_caller: l_callers) {
		l_caller.join();
	}
	CHECK(l_right.load() == THREADS * REQUESTS);
}
