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

// A client (cam::Client): a program that talks to agents without hosting any joins a namespace when built, asks agents
// and environments from its own thread, and leaves when destroyed, seen leaving by the others.

#include <doctest/doctest.h>

#include <chrono>
#include <future>
#include <string>
#include <thread>

#include <Client.h>
#include <Environment.h>

#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	cam::test::Recorder g_recorder;

	// Answers "re:<text>" to the sender of each text.
	struct Answerer final : cam::Agent {
		explicit Answerer(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override { (void) send(p_message->get_sender(), "re:" + p_message->as_text()); }
	};

	// Records the environments that leave.
	struct Observed final : cam::Environment {
		explicit Observed(cam::NetworkConfig p_network) :
				Environment(cam::EnvironmentConfig{.m_mode = Mode::Parallel, .m_network = std::move(p_network), .m_stop_if_empty = false}) {}
		void on_environment_left(const cam::transport::EnvironmentInfo& p_info) override { g_recorder.record("left:" + p_info.m_id); }
	};

	// Runs an environment in a thread; stops it and waits for its end when the test case ends, passed or failed.
	struct Started {
		explicit Started(cam::Environment& p_environment) : m_environment(p_environment), m_thread(&cam::Environment::start, &p_environment) {}
		Started(const Started&) = delete;
		Started& operator=(const Started&) = delete;
		~Started() {
			m_environment.stop();
			m_thread.join();
		}
		cam::Environment& m_environment;
		std::thread m_thread;
	};

	bool knows(const cam::Client& p_client, const std::string& p_environment) {
		return cam::test::wait_until([&] {
			for (const auto& l_info: p_client.environments()) {
				if (l_info.m_id == p_environment && l_info.m_online) {
					return true;
				}
			}
			return false;
		}, 10s);
	}

	// The reply of an agent, asked again while the directory of the client does not know it yet
	std::string ask_agent(const cam::Client& p_client, const cam::AgentId& p_agent, const std::string& p_text) {
		std::string l_outcome;
		(void) cam::test::wait_until([&] {
			auto l_reply = p_client.ask(p_agent, p_text, 5s);
			if (l_reply.wait_for(10s) != std::future_status::ready) {
				l_outcome = "not resolved";
				return true;
			}
			const auto l_result = l_reply.get();
			if (!l_result && l_result.error().m_code == cam::transport::ErrorCode::UnknownDestination) {
				l_outcome = "error:unknown destination";
				return false;
			}
			l_outcome = l_result ? l_result.value()->to_string() : std::string("error:") + cam::transport::to_string(l_result.error().m_code);
			return true;
		}, 10s);
		return l_outcome;
	}

	std::string outcome(std::future<cam::transport::Result<cam::MessagePointer>> p_reply) {
		if (p_reply.wait_for(10s) != std::future_status::ready) {
			return "not resolved";
		}
		const auto l_result = p_reply.get();
		return l_result ? l_result.value()->to_string() : std::string("error:") + cam::transport::to_string(l_result.error().m_code);
	}

} // namespace

TEST_CASE("a client joins a namespace, asks an agent and an environment, and is seen leaving") {
	g_recorder.clear();
	Observed l_observed({.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-ask"});
	const cam::AgentId l_answerer = l_observed.add<Answerer>("answerer");
	const Started l_started(l_observed);
	std::string l_client_id;
	{
		const cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-ask"}, {.m_name = "probe"});
		l_client_id = l_client.get_id();
		REQUIRE(knows(l_client, l_observed.get_id()));
		CHECK(ask_agent(l_client, l_answerer, "hello") == "re:hello");
		CHECK(outcome(l_client.ask_by_name("answerer", std::string("again"), 5s, {.m_scope = cam::transport::Scope::Network})) == "re:again");
		auto l_agents = l_client.ask_environment(l_observed.get_id(), json{{"cam-admin", 1}, {"op", "agents"}}, 5s);
		REQUIRE(l_agents.wait_for(10s) == std::future_status::ready);
		const auto l_answer = l_agents.get();
		REQUIRE(l_answer);
		REQUIRE(l_answer.value()->as_json()["agents"].size() == 1);
		CHECK(l_answer.value()->as_json()["agents"][0]["name"] == "answerer");
	}
	// Destroyed: it left the namespace, and the observed environment saw it leave
	CHECK(cam::test::wait_until([&l_client_id] { return g_recorder.contains("left:" + l_client_id); }, 10s));
}

TEST_CASE("a client without a protocol joins the loopback of the machine in its namespace") {
	Observed l_observed({.m_namespace = "client-default"});  // no configuration: the loopback joined at start
	const cam::AgentId l_answerer = l_observed.add<Answerer>("answerer");
	const Started l_started(l_observed);
	const cam::Client l_client({.m_namespace = "client-default"});
	REQUIRE(knows(l_client, l_observed.get_id()));
	CHECK(ask_agent(l_client, l_answerer, "hi") == "re:hi");
}

TEST_CASE("a client asked nothing ends at once, and its waiting requests end with Cancelled") {
	std::future<cam::transport::Result<cam::MessagePointer>> l_reply;
	Observed l_observed({.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-end"});
	l_observed.add<Answerer>("answerer");
	REQUIRE(l_observed.connect());  // connected, never started: no turn boundary answers
	{
		const cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-end"});
		REQUIRE(knows(l_client, l_observed.get_id()));
		// The observed environment does not run: the request waits
		l_reply = l_client.ask_environment(l_observed.get_id(), json{{"cam-admin", 1}, {"op", "agents"}}, 10s);
		CHECK(l_reply.wait_for(100ms) == std::future_status::timeout);
	}
	CHECK(outcome(std::move(l_reply)) == "error:cancelled");
}
