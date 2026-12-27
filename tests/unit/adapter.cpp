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

// The facade of the adapters (docs/ADAPTERS.md): an adapter has the id and the name of an agent, but neither turns nor
// behavior. The agents reach it by id, name or fragment, here or from another environment; it receives at the turn
// boundary, on the thread of the environment; it pushes to the agents and asks them through its context; it receives
// no broadcast and does not count as an agent.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/detail/TestHooks.h>

#include "MemoryAdapter.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::test::MemoryAdapter;

	// Writes to the adapter once by name, by id, by fragment and to every receiver of its name, then leaves.
	struct Writer final : cam::Agent {
		Writer(const std::string& p_name, cam::AgentId p_bus) : Agent(p_name), m_bus(std::move(p_bus)) {}
		void default_action() override {
			(void) send_by_name("bus", std::string("by name"));
			(void) send(m_bus, std::string("by id"));
			(void) send_by_fragment_name("bu", std::string("by fragment"));
			(void) send_by_name("bus", std::string("to all"), false);
			stop();
		}
		cam::AgentId m_bus;
	};

	// Broadcasts once, then leaves.
	struct Broadcaster final : cam::Agent {
		explicit Broadcaster(const std::string& p_name) : Agent(p_name) {}
		void default_action() override {
			(void) broadcast(std::string("to everyone"));
			stop();
		}
	};

	// Answers "re:<text>" to the sender of each text; leaves when the test says so.
	struct Answerer final : cam::Agent {
		Answerer(const std::string& p_name, std::atomic<bool>& p_leave) : Agent(p_name), m_leave(p_leave) {}
		void action(const cam::MessagePointer& p_message) override {
			(void) send(p_message->sender(), "re:" + p_message->as_text());
		}
		void default_action() override {
			if (m_leave.load()) {
				stop();
			}
		}
		std::atomic<bool>& m_leave;
	};

	// Counts its turns.
	struct CountingEnvironment final : cam::Environment {
		explicit CountingEnvironment(cam::NetworkConfig p_network = {}) :
				Environment(cam::EnvironmentConfig{.m_turns = 0,
												   .m_mode = cam::Mode::Parallel,
												   .m_network = std::move(p_network),
												   .m_stop_if_empty = false}) {}
		void turn_finished(const int) override { m_turns.fetch_add(1); }
		std::atomic<int> m_turns{0};
	};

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

	std::vector<std::string> texts(const MemoryAdapter& p_adapter) {
		std::vector<std::string> l_texts;
		for (const auto& l_received: p_adapter.received()) {
			l_texts.push_back(l_received.m_text);
		}
		return l_texts;
	}

	// The environment whose adapter the hook before serving detaches, and whether it did.
	cam::Environment* g_detaching = nullptr;
	std::atomic<bool> g_detached{false};

	// Sets the function called before an adapter is served, and removes it when the test case ends, passed or failed.
	struct BeforeServe {
		explicit BeforeServe(const cam::test_hooks::AdapterHook p_hook) { cam::test_hooks::set_before_serve(p_hook); }
		BeforeServe(const BeforeServe&) = delete;
		BeforeServe& operator=(const BeforeServe&) = delete;
		~BeforeServe() { cam::test_hooks::set_before_serve(nullptr); }
	};

} // namespace

TEST_CASE(
	"an agent reaches an adapter by name, by id, by fragment and among all, at the turn boundary on the thread of the environment") {
	CountingEnvironment l_environment;
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_environment.attach(l_bus);
	REQUIRE(l_id);
	CHECK(l_bus->m_opened.load() == 1);
	l_environment.add<Writer>("writer", l_id.value());
	const Started l_started(l_environment);
	REQUIRE(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 4; }, 5s));
	CHECK(texts(*l_bus) == std::vector<std::string>{"by name", "by id", "by fragment", "to all"});
	for (const auto& l_received: l_bus->received()) {
		CHECK(l_received.m_sender_name == "writer");
		CHECK(l_received.m_thread == l_started.m_thread.get_id());  // the thread of start(), not a worker of the turn
	}
}

TEST_CASE("an adapter pushes to an agent, asks an agent, and receives the reply to what it sent") {
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_environment;
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	REQUIRE(l_environment.attach(l_bus));
	l_environment.add<Answerer>("answerer", l_leave);
	const Started l_started(l_environment);
	cam::AdapterContext* const l_context = l_bus->context();
	REQUIRE(l_context);
	REQUIRE(l_context->send_by_name("answerer", std::string("push")));
	CHECK(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
	CHECK(texts(*l_bus) == std::vector<std::string>{"re:push"});
	auto l_reply = l_context->ask_by_name("answerer", std::string("question"), 5s);
	REQUIRE(l_reply.wait_for(5s) == std::future_status::ready);
	const auto l_result = l_reply.get();
	REQUIRE(l_result);
	CHECK(l_result.value()->as_text() == "re:question");
	l_leave = true;
}

TEST_CASE("a broadcast does not reach an adapter, which does not count as an agent") {
	CountingEnvironment l_environment;
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	REQUIRE(l_environment.attach(l_bus));
	l_environment.add<Broadcaster>("broadcaster");
	std::atomic<bool> l_leave{false};
	l_environment.add<Answerer>("listener", l_leave);
	CHECK(l_environment.agents_count() == 2);
	{
		const Started l_started(l_environment);
		CHECK(cam::test::wait_until([&l_environment] { return l_environment.m_turns.load() > 5; }, 5s));
		l_leave = true;
	}
	CHECK(l_bus->received().empty());
}

TEST_CASE("an environment with an adapter alone stays idle and serves it all the same") {
	CountingEnvironment l_environment;
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_environment.attach(l_bus);
	REQUIRE(l_id);
	const Started l_started(l_environment);
	std::this_thread::sleep_for(100ms);
	REQUIRE(l_environment.send_content(cam::AgentId::generate(), l_id.value(), std::string("from outside")));
	CHECK(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
	CHECK(l_environment.m_turns.load() == 0);
	CHECK(l_environment.agents_count() == 0);
}

TEST_CASE("an adapter of another environment of the process is reached by name and by id") {
	CountingEnvironment l_host(loopback("adapter-two"));
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_host.attach(l_bus);
	REQUIRE(l_id);
	CountingEnvironment l_other(loopback("adapter-two"));
	const Started l_host_started(l_host);
	std::this_thread::sleep_for(200ms);  // the host has announced the adapter before the other environment arrives
	const Started l_other_started(l_other);
	// By id once the directory of the other environment knows it, through the presence of its host
	const cam::AgentId l_sender = cam::AgentId::generate();
	CHECK(cam::test::wait_until(
		[&] { return static_cast<bool>(l_other.send_content(l_sender, l_id.value(), std::string("by id"))); }, 5s));
	cam::transport::SendOptions l_network;
	l_network.m_scope = cam::transport::Scope::Network;
	REQUIRE(l_other.send_content_by_name(l_sender, "bus", std::string("by name"), false, true, l_network));
	CHECK(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 2; }, 5s));
	// Two streams (to the environment, and to every environment for the name): their order is not kept between them
	auto l_texts = texts(*l_bus);
	std::sort(l_texts.begin(), l_texts.end());
	CHECK(l_texts == std::vector<std::string>{"by id", "by name"});
}

TEST_CASE("an adapter attached during the simulation is announced to the other environments") {
	CountingEnvironment l_host(loopback("adapter-late"));
	CountingEnvironment l_other(loopback("adapter-late"));
	const Started l_host_started(l_host);
	const Started l_other_started(l_other);
	REQUIRE(cam::test::wait_until([&l_other] { return !l_other.environments().empty(); }, 5s));
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_host.attach(l_bus);
	REQUIRE(l_id);
	const cam::AgentId l_sender = cam::AgentId::generate();
	CHECK(cam::test::wait_until(
		[&] { return static_cast<bool>(l_other.send_content(l_sender, l_id.value(), std::string("late"))); }, 5s));
	CHECK(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
}

TEST_CASE("a detached adapter is closed and unreachable; a name taken and an adapter that cannot open are refused") {
	CountingEnvironment l_host(loopback("adapter-detach"));
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_host.attach(l_bus);
	REQUIRE(l_id);
	const auto l_twin = l_host.attach(std::make_shared<MemoryAdapter>("bus"));
	REQUIRE_FALSE(l_twin);
	CHECK(l_twin.error().m_code == cam::transport::ErrorCode::AlreadyExists);
	const auto l_refused = l_host.attach(std::make_shared<MemoryAdapter>("refusing", true));
	REQUIRE_FALSE(l_refused);
	CHECK(l_refused.error().m_code == cam::transport::ErrorCode::TransportFailure);
	CHECK(l_host.attach(std::make_shared<MemoryAdapter>("refusing")));  // its name is free again
	CHECK_FALSE(l_host.attach(nullptr));
	CountingEnvironment l_other(loopback("adapter-detach"));
	const Started l_host_started(l_host);
	const Started l_other_started(l_other);
	const cam::AgentId l_sender = cam::AgentId::generate();
	REQUIRE(cam::test::wait_until(
		[&] { return static_cast<bool>(l_other.send_content(l_sender, l_id.value(), std::string("before"))); }, 5s));
	REQUIRE(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
	REQUIRE(l_host.detach("bus"));
	CHECK(l_bus->m_closed.load() == 1);
	CHECK(l_host.detach("bus").error().m_code == cam::transport::ErrorCode::NotAttached);
	// Its removal reaches the directory of the other environment: the id is not known there any more
	CHECK(cam::test::wait_until(
		[&] {
			const auto l_sent = l_other.send_content(l_sender, l_id.value(), std::string("after"));
			return !l_sent && l_sent.error().m_code == cam::transport::ErrorCode::UnknownDestination;
		},
		5s));
	std::this_thread::sleep_for(100ms);
	CHECK(l_bus->received().size() == 1);
}

TEST_CASE("an adapter detached while its messages are being served receives none of them") {
	CountingEnvironment l_environment;
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_environment.attach(l_bus);
	REQUIRE(l_id);
	// On the serving thread, once the messages of the adapter left its inbox and before it is locked to receive them
	g_detaching = &l_environment;
	g_detached = false;
	const BeforeServe l_hook(
		[](const std::string& p_name) { g_detached = static_cast<bool>(g_detaching->detach(p_name)); });
	const Started l_started(l_environment);
	REQUIRE(l_environment.send_content(cam::AgentId::generate(), l_id.value(), std::string("while detached")));
	REQUIRE(cam::test::wait_until([] { return g_detached.load(); }, 5s));
	CHECK(l_bus->m_closed.load() == 1);
	std::this_thread::sleep_for(100ms);
	CHECK(l_bus->received().empty());
}

TEST_CASE("the end of the environment closes its adapters") {
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	{
		CountingEnvironment l_environment;
		REQUIRE(l_environment.attach(l_bus));
	}
	CHECK(l_bus->m_closed.load() == 1);
	CHECK(l_bus->context() == nullptr);
}

TEST_CASE("a client attaches an adapter: a gateway between a bus and the agents of the namespace") {
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_site(loopback("adapter-client"));
	l_site.add<Answerer>("answerer", l_leave);
	const Started l_site_started(l_site);
	cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "adapter-client"});
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	REQUIRE(l_client.attach(l_bus));
	cam::AdapterContext* const l_context = l_bus->context();
	REQUIRE(l_context);
	// The answerer of the site, reached once the client knows it; its reply comes back to the adapter
	CHECK(cam::test::wait_until(
		[&] {
			auto l_reply = l_context->ask_by_name("answerer", std::string("question"), 2s);
			if (l_reply.wait_for(3s) != std::future_status::ready) {
				return false;
			}
			const auto l_result = l_reply.get();
			return l_result && l_result.value()->as_text() == "re:question";
		},
		10s));
	REQUIRE(l_context->send_by_name("answerer", std::string("push")));
	CHECK(cam::test::wait_until([&l_bus] { return !l_bus->received().empty(); }, 5s));
	CHECK(texts(*l_bus) == std::vector<std::string>{"re:push"});
	l_leave = true;
}

TEST_CASE("an adapter asks the administration service of its environment by its name") {
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_environment;
	l_environment.add<Answerer>("sensor", l_leave);
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	REQUIRE(l_environment.attach(l_bus));
	const Started l_started(l_environment);
	cam::AdapterContext* const l_context = l_bus->context();
	REQUIRE(l_context);
	const auto l_ask = [l_context](cam::MessageContent p_request) {
		auto l_reply = l_context->ask_by_name("cam-admin", std::move(p_request), 5s);
		REQUIRE(l_reply.wait_for(5s) == std::future_status::ready);
		auto l_result = l_reply.get();
		REQUIRE(l_result);
		CHECK(l_result.value()->sender().str() == "cam-admin");
		return l_result.value();
	};
	// A JSON value gets a JSON value
	const cam::json l_environment_answer =
		l_ask(std::make_shared<const cam::json>(cam::json{{"cam-admin", 1}, {"op", "environment"}}))->as_json();
	CHECK(l_environment_answer["id"] == l_environment.id());
	const cam::json l_agents =
		l_ask(std::make_shared<const cam::json>(cam::json{{"cam-admin", 1}, {"op", "agents"}}))->as_json();
	REQUIRE(l_agents.contains("agents"));
	REQUIRE(l_agents["agents"].size() == 1);
	CHECK(l_agents["agents"][0]["name"] == "sensor");
	const cam::json l_agent = l_ask(std::make_shared<const cam::json>(cam::json{
										{"cam-admin", 1}, {"op", "agent"}, {"id", l_agents["agents"][0]["id"]}}))
								  ->as_json();
	CHECK(l_agent["name"] == "sensor");
	// A text gets a text
	const cam::MessagePointer l_text = l_ask(std::string(R"({"cam-admin": 1, "op": "agents"})"));
	CHECK(cam::json::parse(l_text->as_text())["agents"].size() == 1);
	l_leave = true;
}

TEST_CASE("with the administration off, the service reached by its name answers that it is off") {
	cam::Environment l_environment({.m_mode = cam::Mode::Parallel, .m_stop_if_empty = false, .m_admin = false});
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	REQUIRE(l_environment.attach(l_bus));
	const Started l_started(l_environment);
	auto l_reply = l_bus->context()->ask_by_name(
		"cam-admin", std::make_shared<const cam::json>(cam::json{{"cam-admin", 1}, {"op", "agents"}}), 5s);
	REQUIRE(l_reply.wait_for(5s) == std::future_status::ready);
	const auto l_result = l_reply.get();
	REQUIRE(l_result);
	CHECK(l_result.value()->as_json()["error"] == "administration off");
}

TEST_CASE("the administration service answers its name from its own environment only, and never a fragment of it") {
	std::atomic<bool> l_leave{false};
	CountingEnvironment l_first(loopback("admin-door"));
	CountingEnvironment l_second(loopback("admin-door"));
	l_second.add<Answerer>("my-cam-admin", l_leave);
	const auto l_probe = std::make_shared<MemoryAdapter>("probe");
	const auto l_probe_id = l_second.attach(l_probe);
	REQUIRE(l_probe_id);
	const Started l_first_started(l_first);
	const Started l_second_started(l_second);
	REQUIRE(cam::test::wait_until([&l_second] { return !l_second.environments().empty(); }, 5s));
	// By name to every environment: only the service of the environment of the probe answers
	REQUIRE(l_probe->context()->send_by_name(
		"cam-admin", std::make_shared<const cam::json>(cam::json{{"cam-admin", 1}, {"op", "environment"}})));
	// The name as a fragment, here and through the network: the agents whose name holds it, never a service
	cam::transport::SendOptions l_network;
	l_network.m_scope = cam::transport::Scope::Network;
	REQUIRE(l_second.send_content_by_name(l_probe_id.value(), "cam-admin", std::string("by fragment"), true, false,
										  l_network));
	REQUIRE(cam::test::wait_until([&l_probe] { return l_probe->received().size() == 2; }, 5s));
	std::this_thread::sleep_for(300ms);
	const auto l_received = l_probe->received();
	REQUIRE(l_received.size() == 2);
	int l_answers = 0;
	for (const auto& l_message: l_received) {
		if (l_message.m_sender.str() == "cam-admin") {
			++l_answers;
			CHECK(cam::json::parse(l_message.m_text)["id"] == l_second.id());
		} else {
			CHECK(l_message.m_sender_name == "my-cam-admin");
			CHECK(l_message.m_text == "re:by fragment");
		}
	}
	CHECK(l_answers == 1);
	l_leave = true;
}

TEST_CASE("the name of the administration service is reserved: no agent nor adapter takes it") {
	std::atomic<bool> l_leave{true};
	CountingEnvironment l_environment;
	CHECK_THROWS_AS(l_environment.add<Answerer>("cam-admin", l_leave), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.add(std::make_shared<Answerer>("cam-admin", l_leave)), std::invalid_argument);
	CHECK(l_environment.agents_count() == 0);
	const auto l_adapter = l_environment.attach(std::make_shared<MemoryAdapter>("cam-admin"));
	REQUIRE_FALSE(l_adapter);
	CHECK(l_adapter.error().m_code == cam::transport::ErrorCode::AlreadyExists);
	// A name that holds it is free
	l_environment.add<Answerer>("my-cam-admin", l_leave);
	CHECK(l_environment.attach(std::make_shared<MemoryAdapter>("cam-admin-bus")));
	CHECK(l_environment.agents_count() == 1);
}

TEST_CASE("an ask by name with the local scope reaches an adapter of that name") {
	CountingEnvironment l_environment;
	const auto l_echo = std::make_shared<MemoryAdapter>("echo", false, true);
	REQUIRE(l_environment.attach(l_echo));
	const Started l_started(l_environment);
	cam::transport::SendOptions l_local;
	l_local.m_scope = cam::transport::Scope::Local;
	auto l_reply = l_environment.ask_by_name("echo", std::string("question"), 5s, l_local);
	REQUIRE(l_reply.wait_for(5s) == std::future_status::ready);
	const auto l_result = l_reply.get();
	REQUIRE(l_result);
	CHECK(l_result.value()->as_text() == "re:question");
}

TEST_CASE("an environment without a network path serves its adapters and its administration service") {
	CountingEnvironment l_environment;
	(void) l_environment.disconnect();  // never joins the loopback of the process: no path at all
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_id = l_environment.attach(l_bus);
	REQUIRE(l_id);
	const Started l_started(l_environment);
	REQUIRE(l_environment.send_content(cam::AgentId::generate(), l_id.value(), std::string("offline")));
	CHECK(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
	auto l_reply = l_bus->context()->ask_by_name(
		"cam-admin", std::make_shared<const cam::json>(cam::json{{"cam-admin", 1}, {"op", "environment"}}), 5s);
	REQUIRE(l_reply.wait_for(5s) == std::future_status::ready);
	const auto l_result = l_reply.get();
	REQUIRE(l_result);
	CHECK(l_result.value()->as_json()["id"] == l_environment.id());
}

TEST_CASE("offline, an adapter is refused a name no agent nor adapter has, and reaches the others") {
	CountingEnvironment l_environment;
	SUBCASE("alone on the loopback of the process") {}
	SUBCASE("without a network path") {
		(void) l_environment.disconnect();
	}
	const auto l_bus = std::make_shared<MemoryAdapter>("bus");
	const auto l_other = std::make_shared<MemoryAdapter>("other");
	REQUIRE(l_environment.attach(l_bus));
	REQUIRE(l_environment.attach(l_other));
	const Started l_started(l_environment);
	cam::AdapterContext* const l_context = l_bus->context();
	REQUIRE(l_context);
	const auto l_unknown = l_context->send_by_name("nobody", std::string("lost"));
	REQUIRE_FALSE(l_unknown);
	CHECK(l_unknown.error().m_code == cam::transport::ErrorCode::UnknownDestination);
	CHECK(l_context->send_by_name("other", std::string("kept")));
	CHECK(cam::test::wait_until([&l_other] { return l_other->received().size() == 1; }, 5s));
}
