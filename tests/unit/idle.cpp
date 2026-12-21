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

// An environment with no agent (EnvironmentConfig::m_stop_if_empty): by default it ends, as the C#; with the option
// off, it runs no turn and sleeps until something arrives (an agent added from another thread or arriving by
// migration, a request from outside or its reply), then runs its turns again; stop() ends it, idle or not.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <optional>
#include <string>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/resource.h>
#endif

#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	cam::test::Recorder g_recorder;

	// Counts its turns and its ends.
	struct CountingEnvironment final : cam::Environment {
		CountingEnvironment(const bool p_stop_if_empty, cam::NetworkConfig p_network = {}) :
				Environment(cam::EnvironmentConfig{.m_turns = 0,
												   .m_mode = Mode::Parallel,
												   .m_network = std::move(p_network),
												   .m_stop_if_empty = p_stop_if_empty}) {}
		void turn_finished(const int) override { m_turns.fetch_add(1); }
		void simulation_finished() override { m_finished.fetch_add(1); }
		std::atomic<int> m_turns{0};
		std::atomic<int> m_finished{0};
	};

	// Acts a few turns, records each one, then leaves.
	struct Visitor final : cam::Agent {
		explicit Visitor(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			g_recorder.record(get_name() + ":acted");
			if (++m_turns >= 3) {
				stop();
			}
		}
		int m_turns = 0;
	};

	// Answers "re:<text>" to the sender of each text; leaves when the test says so.
	struct Answerer final : cam::Agent {
		Answerer(const std::string& p_name, std::atomic<bool>& p_leave) : Agent(p_name), m_leave(p_leave) {}
		void action(const cam::MessagePointer& p_message) override {
			(void) send(p_message->get_sender(), "re:" + p_message->as_text());
		}
		void default_action() override {
			if (m_leave.load()) {
				stop();
			}
		}
		std::atomic<bool>& m_leave;
	};

	// Moves to its target as soon as it can, records where it runs there, then leaves.
	struct Mover final : cam::Agent {
		explicit Mover(const std::string& p_name) : Agent(p_name) {}
		Mover(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void default_action() override {
			if (!m_moved) {
				m_moved = can_move(m_target) && move(m_target);
				return;
			}
			g_recorder.record(get_name() + ":running@" + get_environment()->get_id());
			stop();
		}
		[[nodiscard]] json save_state() const override { return {{"target", m_target}, {"moved", m_moved}}; }
		void load_state(const json& p_state) override {
			m_target = p_state.at("target").get<std::string>();
			m_moved = p_state.at("moved").get<bool>();
		}
		std::string m_target;
		bool m_moved = false;
	};

	// Processor time of this process, in seconds
	double cpu_seconds() {
#if defined(_WIN32)
		FILETIME l_creation;
		FILETIME l_exit;
		FILETIME l_kernel;
		FILETIME l_user;
		GetProcessTimes(GetCurrentProcess(), &l_creation, &l_exit, &l_kernel, &l_user);
		const auto l_ticks = [](const FILETIME& p_time) {
			return static_cast<double>((static_cast<unsigned long long>(p_time.dwHighDateTime) << 32) |
									   p_time.dwLowDateTime);
		};
		return (l_ticks(l_kernel) + l_ticks(l_user)) / 1e7;
#else
		rusage l_usage{};
		getrusage(RUSAGE_SELF, &l_usage);
		return static_cast<double>(l_usage.ru_utime.tv_sec + l_usage.ru_stime.tv_sec) +
			   static_cast<double>(l_usage.ru_utime.tv_usec + l_usage.ru_stime.tv_usec) / 1e6;
#endif
	}

	// Runs an environment in a thread; stops it and waits for its end when the test case ends, passed or failed.
	struct Started {
		explicit Started(cam::Environment& p_environment) :
				m_environment(p_environment),
				m_thread(&cam::Environment::start, &p_environment) {}
		Started(const Started&) = delete;
		Started& operator=(const Started&) = delete;
		~Started() {
			m_environment.stop();
			m_thread.join();
		}
		cam::Environment& m_environment;
		std::thread m_thread;
	};

	cam::NetworkConfig loopback(const std::string& p_namespace) {
		return {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace};
	}

} // namespace

TEST_CASE("by default an environment with no agent ends, as the C#") {
	CountingEnvironment l_environment(true);
	l_environment.start();
	CHECK(l_environment.m_turns.load() == 1);
	CHECK(l_environment.m_finished.load() == 1);
}

TEST_CASE(
	"with no agent and the option off, an environment runs no turn, spends almost no processor, and stops on stop()") {
	CountingEnvironment l_environment(false);
	{
		const Started l_started(l_environment);
		std::this_thread::sleep_for(200ms);  // asleep by now
		const double l_before = cpu_seconds();
		std::this_thread::sleep_for(2s);
		const double l_spent = cpu_seconds() - l_before;
		CHECK(l_environment.m_turns.load() == 0);
		// A loop that ran empty turns would spend about 2 s; sleeping, the process spends a few milliseconds
		CHECK(l_spent < 0.05);
	}
	CHECK(l_environment.m_finished.load() == 1);
	CHECK(l_environment.m_turns.load() == 0);
}

TEST_CASE("an idle environment runs an agent added from another thread, then idles again once it left") {
	g_recorder.clear();
	CountingEnvironment l_environment(false);
	{
		const Started l_started(l_environment);
		std::this_thread::sleep_for(100ms);
		l_environment.add<Visitor>("visitor");
		CHECK(cam::test::wait_until([] { return g_recorder.count_of("visitor:acted") == 3; }, 5s));
		CHECK(cam::test::wait_until([&l_environment] { return l_environment.agents_count() == 0; }, 5s));
		std::this_thread::sleep_for(100ms);
		const int l_turns = l_environment.m_turns.load();
		std::this_thread::sleep_for(300ms);
		CHECK(l_environment.m_turns.load() == l_turns);  // idle again: no more turns
	}
	CHECK(l_environment.m_finished.load() == 1);
}

TEST_CASE("stop() ends a simulation that runs turns at its next boundary") {
	g_recorder.clear();
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_environment(true);
	l_environment.add<Answerer>("answerer", l_leave);  // stays until told to leave: an endless simulation
	{
		const Started l_started(l_environment);
		CHECK(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() > 10; }, 5s));
	}  // stop() here
	CHECK(l_environment.m_finished.load() == 1);
	CHECK(l_environment.agents_count() == 1);
}

TEST_CASE("an idle environment sends a request from outside and receives its reply") {
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_server(true, loopback("idle-ask"));
	const cam::AgentId l_answerer = l_server.add<Answerer>("answerer", l_leave);
	CountingEnvironment l_tool(false, loopback("idle-ask"));  // no agent: an operator's tool
	const Started l_server_started(l_server);
	const Started l_tool_started(l_tool);
	// Asked again while the directory of the tool does not know the answerer yet
	std::optional<cam::transport::Result<cam::MessagePointer>> l_result;
	CHECK(cam::test::wait_until(
		[&] {
			auto l_reply = l_tool.ask(l_answerer, std::string("load?"), 5s);
			if (l_reply.wait_for(5s) != std::future_status::ready) {
				return false;
			}
			auto l_got = l_reply.get();
			if (!l_got && l_got.error().m_code == cam::transport::ErrorCode::UnknownDestination) {
				return false;
			}
			l_result = std::move(l_got);
			return true;
		},
		10s));
	REQUIRE(l_result);
	REQUIRE(l_result->has_value());
	CHECK(l_result->value()->as_text() == "re:load?");
	CHECK(l_tool.m_turns.load() == 0);  // served without a turn
}

TEST_CASE("an idle environment that joins after an agent was announced learns it all the same") {
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_server(true, loopback("idle-late"));
	const cam::AgentId l_answerer = l_server.add<Answerer>("answerer", l_leave);
	const Started l_server_started(l_server);
	// The agent is announced before the tool joins: the tool learns the server from its retained presence, older than
	// that announce, and the fresh presence that answers the tool waits behind the announce it never received
	REQUIRE(cam::test::wait_until([&l_server] { return l_server.m_turns.load() > 2; }, 5s));
	CountingEnvironment l_tool(false, loopback("idle-late"));
	const Started l_tool_started(l_tool);
	std::optional<cam::transport::Result<cam::MessagePointer>> l_result;
	CHECK(cam::test::wait_until(
		[&] {
			auto l_reply = l_tool.ask(l_answerer, std::string("load?"), 2s);
			if (l_reply.wait_for(2s) != std::future_status::ready) {
				return false;
			}
			auto l_got = l_reply.get();
			if (!l_got && l_got.error().m_code == cam::transport::ErrorCode::UnknownDestination) {
				return false;
			}
			l_result = std::move(l_got);
			return true;
		},
		5s));
	REQUIRE(l_result);
	REQUIRE(l_result->has_value());
	CHECK(l_result->value()->as_text() == "re:load?");
	CHECK(l_tool.m_turns.load() == 0);
}

TEST_CASE("an idle environment receives an agent by migration, runs it, then idles again") {
	g_recorder.clear();
	// Both idle once empty: the home ends the migration of its agent while idle (the confirmation comes after it left)
	CountingEnvironment l_home(false, loopback("idle-move"));
	CountingEnvironment l_garage(false, loopback("idle-move"));
	l_garage.register_agent_type<Mover>("IdleMover");
	l_home.add<Mover>("mover", l_garage.get_id());
	{
		const Started l_garage_started(l_garage);
		const Started l_home_started(l_home);
		CHECK(cam::test::wait_until([&l_garage] { return g_recorder.contains("mover:running@" + l_garage.get_id()); },
									10s));
		CHECK(cam::test::wait_until([&l_garage] { return l_garage.agents_count() == 0; }, 5s));
		std::this_thread::sleep_for(100ms);
		const int l_turns = l_garage.m_turns.load();
		CHECK(l_turns > 0);
		std::this_thread::sleep_for(300ms);
		CHECK(l_garage.m_turns.load() == l_turns);
	}
	CHECK(l_garage.m_finished.load() == 1);
	CHECK(l_home.m_finished.load() == 1);
}
