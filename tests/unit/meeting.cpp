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

// Environments that find each other: wait_for_environment() from the program, woken by who comes in, nothing after its
// delay; find_environment() from an agent; and an agent told of a move that did not take place (move_failed).

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;
	using Clock = std::chrono::steady_clock;

	cam::test::Recorder g_recorder;

	cam::EnvironmentConfig named(const std::string& p_name, const std::string& p_namespace,
								 const Mode p_mode = Mode::Parallel) {
		return {.m_mode = p_mode,
				.m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace},
				.m_endpoint = {.m_name = p_name},
				.m_stop_if_empty = false};
	}

	// Moves to an environment as soon as it is there, and records what became of it
	struct Mover final : cam::Agent {
		explicit Mover(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			if (m_is_gone) {
				return;
			}
			if (const auto l_target = find_environment("target")) {
				m_is_gone = move(*l_target).has_value();
				g_recorder.record(m_is_gone ? "leaves" : "cannot leave");
			}
		}
		void move_failed(const cam::transport::Error& p_error) override {
			g_recorder.record(is_in_transit() ? "still in transit" : "stays");
			g_recorder.record(cam::transport::to_string(p_error.m_code));
			(void) send(get_id(), "after");  // it acts as in a turn
		}
		void action(const cam::MessagePointer& p_message) override { g_recorder.record(p_message->as_text()); }
		bool find_now() const { return find_environment("target").has_value(); }
		bool m_is_gone = false;
	};

} // namespace

CAM_AGENT_TYPE(Mover);

TEST_CASE("the program waits for an environment, and is woken by its arrival") {
	cam::Environment l_office(named("office", "meet-wake"));
	const cam::Run l_run = l_office.start_in_background();
	auto l_found = std::async(std::launch::async, [&] { return l_office.wait_for_environment("site", 20s); });
	std::this_thread::sleep_for(50ms);
	cam::Environment l_other(named("another", "meet-wake"));
	const cam::Run l_other_run = l_other.start_in_background();
	CHECK(l_found.wait_for(50ms) == std::future_status::timeout);  // an environment of another name ends no wait
	cam::Environment l_site(named("site", "meet-wake"));
	const cam::Run l_site_run = l_site.start_in_background();
	REQUIRE(l_found.wait_for(5s) == std::future_status::ready);  // well before the end of its delay
	CHECK(l_found.get() == l_site.get_id());
	CHECK(l_office.wait_for_environment("site", 0ms) == l_site.get_id());  // there already
}

TEST_CASE("nothing after the delay") {
	cam::Environment l_office(named("office", "meet-delay"));
	const cam::Run l_run = l_office.start_in_background();
	const auto l_begin = Clock::now();
	CHECK_FALSE(l_office.wait_for_environment("nobody", 60ms));
	CHECK(Clock::now() - l_begin >= 60ms);
	CHECK_FALSE(l_office.wait_for_environment("office", 10ms));  // another one, never itself
}

TEST_CASE("a client waits for an environment too") {
	const cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "meet-client"});
	CHECK_FALSE(l_client.wait_for_environment("site", 10ms));
	cam::Environment l_site(named("site", "meet-client"));
	const cam::Run l_run = l_site.start_in_background();
	CHECK(l_client.wait_for_environment("site", 20s) == l_site.get_id());
}

TEST_CASE("an environment that left is not found any more") {
	cam::Environment l_office(named("office", "meet-left"));
	const cam::Run l_run = l_office.start_in_background();
	{
		cam::Environment l_site(named("site", "meet-left"));
		const cam::Run l_site_run = l_site.start_in_background();
		REQUIRE(l_office.wait_for_environment("site", 20s));
	}
	CHECK(cam::test::wait_until([&] { return !l_office.wait_for_environment("site", 0ms); }, 10s));
}

TEST_CASE("an agent is told that its destination refused it, and goes on") {
	for (const Mode l_mode: {Mode::Sequential, Mode::Parallel}) {
		g_recorder.clear();
		cam::Environment l_home(named("home", "meet-refused", l_mode));
		cam::EnvironmentConfig l_config = named("target", "meet-refused", l_mode);
		l_config.m_accepted_agent_types = std::vector<std::string>{};  // nobody
		cam::Environment l_target(l_config);
		l_home.add<Mover>("mover");
		{
			const cam::Run l_target_run = l_target.start_in_background();
			const cam::Run l_home_run = l_home.start_in_background();
			CHECK(cam::test::wait_until([&] { return g_recorder.contains("after"); }, 10s));
		}
		CHECK(g_recorder.entries() == std::vector<std::string>{"leaves", "stays", "unknown agent type", "after"});
		CHECK(l_home.agents_count() == 1);
	}
}

TEST_CASE("an agent is told that its environment disconnected before or during its move") {
	g_recorder.clear();
	cam::Environment l_target(named("target", "meet-cut"));
	REQUIRE(l_target.connect());  // known, and never answers: it runs no turn
	cam::EnvironmentConfig l_config = named("home", "meet-cut", Mode::Sequential);
	l_config.m_turns = 3;
	cam::Environment l_home(l_config);
	l_home.add<Mover>("mover");
	l_home.start();
	REQUIRE(g_recorder.entries() == std::vector<std::string>{"leaves"});
	REQUIRE(l_home.disconnect());
	CHECK(g_recorder.entries() == std::vector<std::string>{"leaves", "stays", "not connected"});
}

TEST_CASE("an environment that is destroyed tells its agents nothing") {
	g_recorder.clear();
	cam::Environment l_target(named("target", "meet-destroyed"));
	REQUIRE(l_target.connect());
	{
		cam::EnvironmentConfig l_config = named("home", "meet-destroyed", Mode::Sequential);
		l_config.m_turns = 3;
		cam::Environment l_home(l_config);
		l_home.add<Mover>("mover");
		l_home.start();
	}
	CHECK(g_recorder.entries() == std::vector<std::string>{"leaves"});
}

TEST_CASE("an agent that is in no environment yet looks for none, and is told so") {
	const Mover l_agent("early");
	CHECK_THROWS_AS((void) l_agent.find_now(), std::logic_error);
}
