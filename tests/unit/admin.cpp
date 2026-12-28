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

// The administration channel (cam-admin, version 1, read only): a tool asks another environment what it is, its agents
// and one agent with its observables and saved state; the environment answers at its turn boundary, in the content
// encoding of the request, and changes nothing of its agents. Two environments of this process on the loopback of a
// namespace of their own; the encoding is checked on the envelopes themselves, through an endpoint of the test.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/AgentTypes.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/Transport.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>
#include <CPPActressMAS/util/Identifier.h>

#include "MemoryAdapter.hpp"
#include "NetworkLike.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::ContentEncoding;
	using cam::MessageContent;
	using cam::Mode;

	struct Temperature {
		double m_celsius;
	};
	void to_json(cam::json& p_json, const Temperature& p_temperature) {
		p_json = {{"celsius", p_temperature.m_celsius}};
	}

	// Shows its temperature and saves it with its number of turns.
	struct Thermometer final : cam::Agent {
		explicit Thermometer(const std::string& p_name) : Agent(p_name) {}
		void setup() override { show(Temperature{21.5}); }
		void default_action() override { ++m_turns; }
		[[nodiscard]] cam::json save_state() const override { return {{"celsius", 21.5}, {"unit", "C"}}; }
		int m_turns = 0;
	};

	// Shows views of several types: two that have the field "celsius", one that no JSON tells, one that is no object.
	struct Station final : cam::Agent {
		struct Secret {
			int m_code;
		};
		explicit Station(const std::string& p_name) : Agent(p_name) {}
		void setup() override {
			show(Temperature{21.5});
			show(cam::json{{"celsius", "hidden"}, {"wind", 12}});
			show(Secret{1234});
			show(std::string("no field"));
		}
	};

	// Its saved state cannot be read.
	struct Broken final : cam::Agent {
		explicit Broken(const std::string& p_name) : Agent(p_name) {}
		[[nodiscard]] cam::json save_state() const override { throw std::runtime_error("disk full"); }
	};

	// A type of the catalogue that the environment of a test does not accept.
	struct Stranger final : cam::Agent {
		explicit Stranger(const std::string& p_name) : Agent(p_name) {}
	};

	// Cannot be built.
	struct Unbuildable final : cam::Agent {
		explicit Unbuildable(const std::string& p_name) : Agent(p_name) { throw std::runtime_error("no sensor"); }
	};

	// Keeps the state it is given, and saves it.
	struct Keeper final : cam::Agent {
		explicit Keeper(const std::string& p_name) : Agent(p_name) {}
		[[nodiscard]] cam::json save_state() const override { return {{"celsius", m_celsius}}; }
		void load_state(const cam::json& p_state) override { m_celsius = p_state.at("celsius").get<double>(); }
		double m_celsius = 0;
	};

	// Records what it receives, a text or a JSON value.
	struct Hearer final : cam::Agent {
		Hearer(const std::string& p_name, cam::test::Recorder& p_heard) : Agent(p_name), m_heard(p_heard) {}
		void action(const cam::MessagePointer& p_message) override {
			m_heard.record(p_message->kind() == cam::ContentKind::Json ? "json:" + p_message->as_json().dump()
																	   : "text:" + p_message->as_text());
		}
		cam::test::Recorder& m_heard;
	};

	// Counts its actions.
	struct Counter final : cam::Agent {
		Counter(const std::string& p_name, std::atomic<int>& p_count) : Agent(p_name), m_count(p_count) {}
		void default_action() override { m_count.fetch_add(1); }
		std::atomic<int>& m_count;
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

	cam::EnvironmentConfig config(const std::string& p_namespace, const bool p_admin = true, const int p_turns = 0) {
		return {.m_turns = p_turns,
				.m_mode = Mode::Parallel,
				.m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace},
				.m_endpoint = {.m_name = "observed"},
				.m_stop_if_empty = false,
				.m_admin = p_admin};
	}

	// A tool: no agent, idle until something arrives
	cam::EnvironmentConfig tool(const std::string& p_namespace) {
		return {.m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace},
				.m_stop_if_empty = false};
	}

	// The answer of an environment once the tool knows it
	cam::json ask(const cam::Environment& p_tool, const std::string& p_environment, const cam::json& p_request) {
		cam::json l_answer;
		const bool l_known = cam::test::wait_until(
			[&] {
				for (const auto& l_info: p_tool.environments()) {
					if (l_info.m_id == p_environment && l_info.m_online) {
						return true;
					}
				}
				return false;
			},
			10s);
		REQUIRE(l_known);
		auto l_reply = p_tool.ask_environment(p_environment, p_request, 5s);
		REQUIRE(l_reply.wait_for(10s) == std::future_status::ready);
		const auto l_result = l_reply.get();
		REQUIRE(l_result);
		return l_result.value()->as_json();
	}

	cam::json request(const std::string& p_operation) {
		return {{"cam-admin", 1}, {"op", p_operation}};
	}

	// A count once it no longer changes for a while: the pause has been reached; -1 if it never stops
	int held(const std::atomic<int>& p_count) {
		const auto l_deadline = std::chrono::steady_clock::now() + 10s;
		int l_count = p_count.load();
		for (int l_quiet = 0; l_quiet < 3;) {
			if (std::chrono::steady_clock::now() > l_deadline) {
				return -1;
			}
			std::this_thread::sleep_for(100ms);
			const int l_now = p_count.load();
			l_quiet = l_now == l_count ? l_quiet + 1 : 0;
			l_count = l_now;
		}
		return l_count;
	}

} // namespace

TEST_CASE("an environment tells what it is, its agents, and an agent with its observables and saved state") {
	cam::Environment l_observed(config("admin-read"));
	l_observed.register_agent_type<Thermometer>(
		"AdminThermometer");  // a type of this anonymous namespace is not named otherwise
	const cam::AgentId l_thermometer = l_observed.add<Thermometer>("thermometer");
	l_observed.add<Broken>("broken");
	cam::Environment l_tool(tool("admin-read"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);

	const cam::json l_environment = ask(l_tool, l_observed.id(), request("environment"));
	CHECK(l_environment["cam-admin"] == 1);
	CHECK(l_environment["op"] == "environment");
	CHECK(l_environment["id"] == l_observed.id());
	CHECK(l_environment["name"] == "observed");
	CHECK(l_environment["namespace"] == "admin-read");
	CHECK(l_environment["mode"] == "parallel");
	CHECK(l_environment["agents"] == 2);
	CHECK(l_environment["boundaries"].get<std::uint64_t>() > 0);
	CHECK(l_environment["statistics"].contains("delivered"));
	// The counters of the migrations: the agents gone without the proof of their start apart
	for (const char* l_counter:
		 {"stale_control", "migrations_completed", "migrations_failed", "migrations_unconfirmed"}) {
		CAPTURE(l_counter);
		CHECK(l_environment["statistics"].contains(l_counter));
	}
	CHECK(l_environment["paused"] == false);
	CHECK(l_environment["role"] == "act");  // a tool of this process acts
	CHECK_FALSE(l_environment.contains("error"));

	const cam::json l_agents = ask(l_tool, l_observed.id(), request("agents"));
	REQUIRE(l_agents["agents"].size() == 2);
	CHECK(l_agents["agents"][0]["id"] == l_thermometer.str());
	CHECK(l_agents["agents"][0]["name"] == "thermometer");
	CHECK(l_agents["agents"][0]["state"] == "alive");
	CHECK(l_agents["agents"][0]["type"] == "AdminThermometer");
	CHECK(l_agents["agents"][1]["name"] == "broken");
	CHECK(l_agents["agents"][1]["type"].is_null());  // a type without a wire name

	cam::json l_ask_agent = request("agent");
	l_ask_agent["id"] = l_thermometer.str();
	const cam::json l_agent = ask(l_tool, l_observed.id(), l_ask_agent);
	CHECK(l_agent["name"] == "thermometer");
	CHECK(l_agent["type"] == "AdminThermometer");
	CHECK(l_agent["observables"]["celsius"] == 21.5);
	CHECK(l_agent["state"] == "alive");
	CHECK(l_agent["saved_state"] == cam::json{{"celsius", 21.5}, {"unit", "C"}});
	CHECK_FALSE(l_agent.contains("error"));
}

TEST_CASE("an agent tells the views that JSON can write; a field of several views is that of the first one shown") {
	cam::Environment l_observed(config("admin-views"));
	l_observed.add<Station>("station");
	cam::Environment l_tool(tool("admin-views"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	cam::json l_request = request("agents");
	l_request["observables"] = true;
	const cam::json l_answer = ask(l_tool, l_observed.id(), l_request);
	REQUIRE(l_answer["agents"].size() == 1);
	CHECK(l_answer["agents"][0].value("observables", cam::json()) == cam::json{{"celsius", 21.5}, {"wind", 12}});
}

TEST_CASE(
	"agents with their observables gives each agent the observables it published; without them, the same rows as before") {
	cam::Environment l_observed(config("admin-observed"));
	l_observed.register_agent_type<Thermometer>("AdminThermometer");
	l_observed.add<Thermometer>("thermometer");
	l_observed.add<Broken>("broken");
	cam::Environment l_tool(tool("admin-observed"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);

	cam::json l_observed_request = request("agents");
	l_observed_request["observables"] = true;
	const cam::json l_with = ask(l_tool, l_observed.id(), l_observed_request);
	REQUIRE(l_with["agents"].size() == 2);
	CHECK(l_with["agents"][0]["name"] == "thermometer");
	CHECK(l_with["agents"][0].value("observables", cam::json()) == cam::json{{"celsius", 21.5}});
	CHECK(l_with["agents"][1]["name"] == "broken");
	CHECK(l_with["agents"][1].value("observables", cam::json()) ==
		  cam::json::object());  // an agent that publishes nothing
	CHECK_FALSE(l_with.contains("error"));

	// false, or no field at all: the rows of an environment before the option
	l_observed_request["observables"] = false;
	for (const cam::json& l_without:
		 {ask(l_tool, l_observed.id(), l_observed_request), ask(l_tool, l_observed.id(), request("agents"))}) {
		REQUIRE(l_without["agents"].size() == 2);
		CHECK(l_without["agents"][0]["name"] == "thermometer");
		CHECK_FALSE(l_without["agents"][0].contains("observables"));
		CHECK_FALSE(l_without["agents"][1].contains("observables"));
	}

	l_observed_request["observables"] = "yes";
	const cam::json l_refused = ask(l_tool, l_observed.id(), l_observed_request);
	CHECK(l_refused.value("op", "") == "agents");
	CHECK(l_refused.value("error", "") == "\"observables\" is true or false");
	CHECK_FALSE(l_refused.contains("agents"));
}

TEST_CASE("an environment names its mode, and refuses to move an agent while it is on no network") {
	for (const auto& [l_mode, l_name]:
		 {std::pair{Mode::Sequential, "sequential"}, std::pair{Mode::SequentialRandom, "sequential_random"}}) {
		CAPTURE(l_name);
		cam::Environment l_observed({.m_mode = l_mode, .m_stop_if_empty = false, .m_admin = true});
		l_observed.register_agent_type<Keeper>("AdminKeeper");
		const cam::AgentId l_keeper = l_observed.add<Keeper>("keeper");
		const auto l_actor = std::make_shared<cam::test::MemoryAdapter>("actor");
		REQUIRE(l_observed.attach(l_actor, cam::AdminRole::Act));
		const Started l_observed_started(l_observed);
		const auto l_ask = [&l_actor](const cam::json& p_request) {
			cam::AdapterContext* const l_context = l_actor->context();
			REQUIRE(l_context);
			auto l_reply = l_context->ask("cam-admin", std::make_shared<const cam::json>(p_request), 5s);
			REQUIRE(l_reply.wait_for(10s) == std::future_status::ready);
			const auto l_result = l_reply.get();
			REQUIRE(l_result);
			return l_result.value()->as_json();
		};
		CHECK(l_ask(request("environment"))["mode"] == l_name);
		cam::json l_move = request("move");
		l_move["id"] = l_keeper.str();
		l_move["to"] = cam::generate_uuid();
		CHECK(l_ask(l_move)["error"] == "not connected");
	}
}

TEST_CASE("an agent whose saved state cannot be read is told, with the rest of its answer") {
	cam::Environment l_observed(config("admin-broken"));
	const cam::AgentId l_broken = l_observed.add<Broken>("broken");
	cam::Environment l_tool(tool("admin-broken"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	cam::json l_request = request("agent");
	l_request["id"] = l_broken.str();
	const cam::json l_answer = ask(l_tool, l_observed.id(), l_request);
	CHECK(l_answer["name"] == "broken");
	CHECK(l_answer["state"] == "alive");
	CHECK(l_answer["saved_state"].is_null());
	CHECK(l_answer["error"] == "save_state failed: disk full");
}

TEST_CASE(
	"a request of another version, without operation, of an unknown one or about an unknown agent gets an error") {
	cam::Environment l_observed(config("admin-errors"));
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-errors"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	CHECK(ask(l_tool, l_id, cam::json{{"op", "agents"}})["error"] == "no \"cam-admin\" version");
	CHECK(ask(l_tool, l_id, cam::json{{"cam-admin", 2}, {"op", "agents"}})["error"] ==
		  "version 2 unknown, this environment speaks version 1");
	CHECK(ask(l_tool, l_id, cam::json{{"cam-admin", 1}})["error"] == "no \"op\"");
	CHECK(ask(l_tool, l_id, request("freeze"))["error"] == "unknown operation freeze");
	CHECK(ask(l_tool, l_id, request("agent"))["error"] == "no agent \"id\"");
	cam::json l_unknown = request("agent");
	l_unknown["id"] = cam::AgentId::generate().str();
	const cam::json l_answer = ask(l_tool, l_id, l_unknown);
	CHECK(l_answer["error"] == "unknown agent");
	CHECK(l_answer["op"] == "agent");
	CHECK(ask(l_tool, l_id, cam::json::array())["error"] == "a request is a JSON object");
}

TEST_CASE("an environment unknown, or the tool itself, is refused at once") {
	cam::Environment l_tool(tool("admin-refused"));
	const Started l_tool_started(l_tool);
	auto l_unknown = l_tool.ask_environment(cam::generate_uuid(), request("environment"), 5s);
	REQUIRE(l_unknown.wait_for(0s) == std::future_status::ready);
	CHECK(l_unknown.get().error().m_code == cam::ErrorCode::UnknownDestination);
	auto l_itself = l_tool.ask_environment(l_tool.id(), request("environment"), 5s);
	REQUIRE(l_itself.wait_for(0s) == std::future_status::ready);
	CHECK(l_itself.get().error().m_code == cam::ErrorCode::InvalidTarget);
}

TEST_CASE("an environment with the administration off answers that it is off") {
	cam::Environment l_observed(config("admin-off", false));
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-off"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const cam::json l_answer = ask(l_tool, l_observed.id(), request("agents"));
	CHECK(l_answer["error"] == "administration off");
	CHECK_FALSE(l_answer.contains("agents"));
}

TEST_CASE("the answer takes the content encoding of the request") {
	cam::Environment l_observed(config("admin-codec"));
	l_observed.add<Thermometer>("thermometer");
	const Started l_observed_started(l_observed);
	// An endpoint of the test on the same loopback: it sees the envelopes as they travel
	const auto l_loopback = cam::transport::open("loopback://admin-codec");
	REQUIRE(l_loopback);
	const std::string l_client_id = cam::generate_uuid();
	cam::transport::Endpoint l_client(l_client_id, cam::EndpointConfig{.m_name = "client"});
	REQUIRE(l_client.attach(l_loopback.value()));
	// The presence of the observed environment says it is on the loopback
	REQUIRE(cam::test::wait_until(
		[&] {
			for (const auto& l_received: l_client.drain()) {
				if (l_received.m_kind == cam::transport::EnvelopeKind::Presence &&
					l_received.m_sender_environment == l_observed.id()) {
					return true;
				}
			}
			return false;
		},
		10s));
	const cam::json l_request = request("environment");
	for (const ContentEncoding l_encoding:
		 {ContentEncoding::Json, ContentEncoding::MessagePack, ContentEncoding::Cbor, ContentEncoding::Text}) {
		CAPTURE(static_cast<int>(l_encoding));
		const MessageContent l_content = l_encoding == ContentEncoding::Text
											 ? MessageContent(l_request.dump())
											 : MessageContent(std::make_shared<const cam::json>(l_request));
		auto l_bytes = cam::transport::encode_content(l_content, l_encoding);
		REQUIRE(l_bytes);
		cam::transport::Envelope l_envelope = l_client.make_envelope(cam::transport::EnvelopeKind::Message);
		l_envelope.m_sender_agent = cam::AgentId::generate().str();  // the reply address
		l_envelope.m_target_kind = cam::transport::TargetKind::Environment;
		l_envelope.m_target_id = l_observed.id();
		l_envelope.m_content_encoding = l_encoding;
		l_envelope.m_content = std::move(l_bytes.value());
		REQUIRE(l_client.enqueue(l_client.address(cam::transport::AddressKind::EnvIn, l_observed.id()),
								 std::move(l_envelope)));
		(void) l_client.flush_outbox();
		std::optional<cam::transport::Envelope> l_answer;
		CHECK(cam::test::wait_until(
			[&] {
				for (auto& l_received: l_client.drain()) {
					if (l_received.m_kind == cam::transport::EnvelopeKind::Message) {
						l_answer = std::move(l_received);
					}
				}
				return l_answer.has_value();
			},
			10s));
		REQUIRE(l_answer);
		CHECK(l_answer->m_content_encoding == l_encoding);
		CHECK(l_answer->m_sender_agent == "cam-admin");
		const auto l_decoded = cam::transport::decode_content(l_answer->m_content, l_answer->m_content_encoding);
		REQUIRE(l_decoded);
		const cam::json l_value = l_encoding == ContentEncoding::Text
									  ? cam::json::parse(std::get<std::string>(l_decoded.value()))
									  : *std::get<std::shared_ptr<const cam::json>>(l_decoded.value());
		CHECK(l_value["id"] == l_observed.id());
	}
	REQUIRE(l_client.detach());
}

TEST_CASE("reading an environment changes nothing of its agents") {
	constexpr int TURNS = 300;
	std::atomic<int> l_count{0};
	cam::Environment l_observed(config("admin-quiet", true, TURNS));
	l_observed.add<Counter>("counter", l_count);
	REQUIRE(l_observed.connect());
	cam::Environment l_tool(tool("admin-quiet"));
	const Started l_tool_started(l_tool);
	REQUIRE(cam::test::wait_until(
		[&] {
			for (const auto& l_info: l_tool.environments()) {
				if (l_info.m_id == l_observed.id() && l_info.m_online) {
					return true;
				}
			}
			return false;
		},
		5s));
	// A first request waits in the environment before its first turn, whatever the speed of the machine: it is answered
	// at the first boundary, while the simulation runs
	const auto l_received = l_observed.statistics().m_received;
	auto l_first = l_tool.ask_environment(l_observed.id(), request("agents"), 10s);
	REQUIRE(cam::test::wait_until([&] { return l_observed.statistics().m_received > l_received; }, 5s));
	std::atomic<bool> l_done{false};
	std::thread l_runner([&l_observed, &l_done] {
		l_observed.start();
		l_done = true;
	});
	// Requests all along the simulation: the counter still acts once per turn, the setup turn aside
	int l_answers = 0;
	if (l_first.wait_for(10s) == std::future_status::ready && l_first.get()) {
		++l_answers;
	}
	while (!l_done.load()) {
		auto l_reply = l_tool.ask_environment(l_observed.id(), request("agents"), 1s);
		if (l_reply.wait_for(2s) == std::future_status::ready && l_reply.get()) {
			++l_answers;
		}
	}
	l_runner.join();
	CHECK(l_count.load() == TURNS - 1);
	CHECK(l_answers > 0);
}

TEST_CASE(
	"a pause asked through the channel holds the turns while the environment still answers; step and resume run them again") {
	std::atomic<int> l_count{0};
	cam::Environment l_observed(config("admin-pause"));
	l_observed.add<Counter>("counter", l_count);
	cam::Environment l_tool(tool("admin-pause"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	REQUIRE(cam::test::wait_until([&l_count] { return l_count.load() > 5; }, 5s));

	CHECK(ask(l_tool, l_id, request("pause")) == cam::json{{"cam-admin", 1}, {"op", "pause"}, {"paused", true}});
	CHECK(l_observed.is_paused());
	const int l_held = held(l_count);
	CHECK(ask(l_tool, l_id, request("environment"))["paused"] == true);  // answered while paused
	CHECK(held(l_count) == l_held);

	cam::json l_step = request("step");
	l_step["turns"] = 2;
	CHECK(ask(l_tool, l_id, l_step) == cam::json{{"cam-admin", 1}, {"op", "step"}, {"turns", 2}, {"paused", true}});
	CHECK(held(l_count) == l_held + 2);
	CHECK(ask(l_tool, l_id, request("step"))["turns"] == 1);  // one turn by default
	CHECK(held(l_count) == l_held + 3);

	CHECK(ask(l_tool, l_id, request("resume")) == cam::json{{"cam-admin", 1}, {"op", "resume"}, {"paused", false}});
	CHECK_FALSE(l_observed.is_paused());
	CHECK(cam::test::wait_until([&l_count, l_held] { return l_count.load() > l_held + 13; }, 5s));
	CHECK(ask(l_tool, l_id, request("environment"))["paused"] == false);
}

TEST_CASE("a step of no turn, of a negative number, of a fraction, of a text or beyond an int is refused") {
	cam::Environment l_observed(config("admin-step"));
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-step"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	for (const cam::json& l_turns: {cam::json(0), cam::json(-1), cam::json(2.5), cam::json("2"),
									cam::json(std::int64_t{2147483648}), cam::json(std::int64_t{10000000000})}) {
		cam::json l_step = request("step");
		l_step["turns"] = l_turns;
		const cam::json l_answer = ask(l_tool, l_observed.id(), l_step);
		CHECK(l_answer["error"] == "\"turns\" is a whole number from 1 to 2147483647");
		CHECK(l_answer["op"] == "step");
	}
	CHECK_FALSE(l_observed.is_paused());
}

TEST_CASE("types lists the agent types an environment accepts") {
	cam::EnvironmentConfig l_config = config("admin-types");
	l_config.m_accepted_agent_types = std::vector<std::string>{};
	cam::Environment l_observed(l_config);
	l_observed.register_agent_type<Keeper>("AdminKeeper");
	l_observed.register_agent_type<Thermometer>("AdminThermometer");
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-types"));
	l_tool.register_agent_type<Stranger>(
		"AdminStranger");  // in the catalogue of the process, not accepted by the observed
	REQUIRE(cam::AgentTypes::factory_of("AdminStranger"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	CHECK(ask(l_tool, l_observed.id(), request("types")) ==
		  cam::json{{"cam-admin", 1}, {"op", "types"}, {"types", {"AdminKeeper", "AdminThermometer"}}});
}

TEST_CASE("an agent added through the channel is built from its type, takes its state, and runs") {
	cam::Environment l_observed(config("admin-add"));
	l_observed.register_agent_type<Keeper>("AdminKeeper");
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-add"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();

	const cam::json l_added = ask(l_tool, l_id,
								  cam::json{{"cam-admin", 1},
											{"op", "add"},
											{"type", "AdminKeeper"},
											{"name", "keeper"},
											{"saved_state", {{"celsius", 30.5}}}});
	CHECK(l_added["op"] == "add");
	CHECK(l_added["name"] == "keeper");
	CHECK(l_added["type"] == "AdminKeeper");
	CHECK(l_added["state"] == "alive");
	CHECK_FALSE(l_added.contains("error"));
	const auto l_keeper = cam::AgentId::parse(l_added["id"].get<std::string>());
	REQUIRE(l_keeper);
	CHECK(cam::test::wait_until([&l_observed] { return l_observed.agents_count() == 2; }, 5s));
	cam::json l_ask_agent = request("agent");
	l_ask_agent["id"] = l_keeper->str();
	CHECK(ask(l_tool, l_id, l_ask_agent)["saved_state"] == cam::json{{"celsius", 30.5}});

	// Without a state, the agent keeps the one its constructor gives
	const cam::json l_plain =
		ask(l_tool, l_id, cam::json{{"cam-admin", 1}, {"op", "add"}, {"type", "AdminKeeper"}, {"name", "plain"}});
	l_ask_agent["id"] = l_plain["id"];
	CHECK(ask(l_tool, l_id, l_ask_agent)["saved_state"] == cam::json{{"celsius", 0}});
}

TEST_CASE(
	"add refuses an unknown or refused type, a missing type or name, the reserved name and a state the agent cannot load") {
	cam::EnvironmentConfig l_config = config("admin-add-refused");
	l_config.m_accepted_agent_types = std::vector<std::string>{};
	cam::Environment l_observed(l_config);
	l_observed.register_agent_type<Keeper>("AdminKeeper");
	l_observed.register_agent_type<Unbuildable>("AdminUnbuildable");
	cam::Environment l_elsewhere(config("admin-add-refused-elsewhere"));
	l_elsewhere.register_agent_type<Thermometer>(
		"AdminThermometer");  // in the catalogue of the process, not accepted by the observed
	cam::Environment l_tool(tool("admin-add-refused"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	const auto l_add = [](const cam::json& p_fields) {
		cam::json l_request = {{"cam-admin", 1}, {"op", "add"}};
		l_request.update(p_fields);
		return l_request;
	};
	CHECK(ask(l_tool, l_id, l_add({{"type", "Nobody"}, {"name", "x"}}))["error"] == "unknown agent type");
	CHECK(ask(l_tool, l_id, l_add({{"type", "AdminThermometer"}, {"name", "x"}}))["error"] == "unknown agent type");
	CHECK(ask(l_tool, l_id, l_add({{"type", "AdminUnbuildable"}, {"name", "x"}}))["error"] ==
		  "the agent could not be built: no sensor");
	CHECK(ask(l_tool, l_id, l_add({{"name", "x"}}))["error"] == "no agent \"type\"");
	CHECK(ask(l_tool, l_id, l_add({{"type", "AdminKeeper"}}))["error"] == "no agent \"name\"");
	CHECK(ask(l_tool, l_id, l_add({{"type", "AdminKeeper"}, {"name", 4}}))["error"] == "no agent \"name\"");
	CHECK(ask(l_tool, l_id, l_add({{"type", "AdminKeeper"}, {"name", "cam-admin"}}))["error"] ==
		  "the name cam-admin is reserved for the administration service");
	const cam::json l_unloadable =
		ask(l_tool, l_id, l_add({{"type", "AdminKeeper"}, {"name", "x"}, {"saved_state", {{"unit", "C"}}}}));
	CHECK(l_unloadable["error"].get<std::string>().rfind("load_state failed: ", 0) == 0);
	CHECK(l_unloadable["op"] == "add");
	std::this_thread::sleep_for(100ms);
	CHECK(l_observed.agents_count() == 0);
}

TEST_CASE("an agent removed through the channel leaves; a second removal finds it no more") {
	cam::Environment l_observed(config("admin-remove"));
	const cam::AgentId l_thermometer = l_observed.add<Thermometer>("thermometer");
	l_observed.add<Thermometer>("other");
	cam::Environment l_tool(tool("admin-remove"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	cam::json l_remove = request("remove");
	l_remove["id"] = l_thermometer.str();
	CHECK(ask(l_tool, l_id, l_remove) == cam::json{{"cam-admin", 1}, {"op", "remove"}, {"id", l_thermometer.str()}});
	CHECK(cam::test::wait_until([&l_observed] { return l_observed.agents_count() == 1; }, 5s));
	CHECK(ask(l_tool, l_id, l_remove)["error"] == "unknown agent");
	CHECK(ask(l_tool, l_id, request("remove"))["error"] == "no agent \"id\"");
	const cam::json l_agents = ask(l_tool, l_id, request("agents"));
	REQUIRE(l_agents["agents"].size() == 1);
	CHECK(l_agents["agents"][0]["name"] == "other");
}

TEST_CASE("an agent removed is there no more for the requests that follow at the same turn boundary") {
	cam::Environment l_observed(config("admin-remove-twice"));
	const cam::AgentId l_thermometer = l_observed.add<Thermometer>("thermometer");
	const auto l_actor = std::make_shared<cam::test::MemoryAdapter>("actor");
	REQUIRE(l_observed.attach(l_actor, cam::AdminRole::Act));
	REQUIRE(l_actor->context());
	// Asked before the start: the first turn boundary answers them all, in their order
	std::vector<cam::FutureReply> l_replies;
	for (const std::string l_operation: {"remove", "remove", "send"}) {
		cam::json l_request = request(l_operation);
		l_request["id"] = l_thermometer.str();
		l_request["content"] = "hello";
		l_replies.push_back(
			l_actor->context()->ask("cam-admin", std::make_shared<const cam::json>(std::move(l_request)), 10s));
	}
	const Started l_observed_started(l_observed);
	std::vector<cam::json> l_answers;
	for (auto& l_reply: l_replies) {
		REQUIRE(l_reply.wait_for(10s) == std::future_status::ready);
		const auto l_result = l_reply.get();
		REQUIRE(l_result);
		l_answers.push_back(l_result.value()->as_json());
	}
	CHECK_FALSE(l_answers[0].contains("error"));
	CHECK(l_answers[1]["error"] == "unknown agent");
	CHECK(l_answers[2]["error"] == "unknown agent");
}

TEST_CASE("a message sent through the channel reaches its agent, a string as a text; the role read cannot send one") {
	cam::Environment l_observed(config("admin-send"));
	cam::test::Recorder l_heard;
	const cam::AgentId l_id = l_observed.add<Hearer>("hearer", l_heard);
	cam::Environment l_tool(tool("admin-send"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	cam::json l_send = request("send");
	CHECK(ask(l_tool, l_observed.id(), l_send)["error"] == "no agent \"id\"");
	l_send["id"] = l_id.str();
	CHECK(ask(l_tool, l_observed.id(), l_send)["error"] == "no \"content\"");
	l_send["content"] = "hello";
	CHECK(ask(l_tool, l_observed.id(), l_send) == cam::json{{"cam-admin", 1}, {"op", "send"}, {"id", l_id.str()}});
	l_send["content"] = {{"n", 1}};
	CHECK_FALSE(ask(l_tool, l_observed.id(), l_send).contains("error"));
	CHECK(cam::test::wait_until([&] { return l_heard.count_of("json:{\"n\":1}") == 1; }, 5s));
	CHECK(l_heard.count_of("text:hello") == 1);
	l_send["id"] = cam::AgentId::generate().str();
	CHECK(ask(l_tool, l_observed.id(), l_send)["error"] == "unknown agent");
}

TEST_CASE("an agent moved through the channel arrives in the other environment, even while its own is paused") {
	cam::Environment l_observed(config("admin-move"));
	l_observed.register_agent_type<Keeper>("AdminKeeper");
	cam::EnvironmentConfig l_labo_config = config("admin-move");
	l_labo_config.m_endpoint.m_name = "labo";
	cam::Environment l_labo(l_labo_config);
	l_labo.register_agent_type<Keeper>("AdminKeeper");
	const cam::AgentId l_keeper = l_observed.add<Keeper>("keeper");
	cam::Environment l_tool(tool("admin-move"));
	const Started l_observed_started(l_observed);
	const Started l_labo_started(l_labo);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	REQUIRE(ask(l_tool, l_labo.id(), request("environment"))["name"] == "labo");  // the tool knows both
	CHECK(ask(l_tool, l_id, request("pause"))["paused"] == true);
	cam::json l_move = request("move");
	l_move["id"] = l_keeper.str();
	l_move["to"] = l_labo.id();
	CHECK(ask(l_tool, l_id, l_move) ==
		  cam::json{{"cam-admin", 1}, {"op", "move"}, {"id", l_keeper.str()}, {"to", l_labo.id()}});
	CHECK(cam::test::wait_until(
		[&l_labo, &l_keeper] {
			const auto l_agents = l_labo.all_agents();
			return std::find(l_agents.begin(), l_agents.end(), l_keeper) != l_agents.end();
		},
		10s));
	CHECK(cam::test::wait_until([&l_observed] { return l_observed.agents_count() == 0; }, 10s));
	CHECK(l_observed.is_paused());
}

TEST_CASE(
	"a move to an unknown environment, to its own, of a type without a wire name or of an agent in transit is refused") {
	cam::Environment l_observed(config("admin-move-refused"));
	l_observed.register_agent_type<Keeper>("AdminKeeper");
	const cam::AgentId l_keeper = l_observed.add<Keeper>("keeper");
	const cam::AgentId l_broken = l_observed.add<Broken>("broken");  // no wire name
	// Online, never started: it never confirms an arrival, so an agent sent there stays in transit
	cam::EnvironmentConfig l_still_config = config("admin-move-refused");
	l_still_config.m_endpoint.m_name = "still";
	cam::Environment l_still(l_still_config);
	l_still.register_agent_type<Keeper>("AdminKeeper");
	REQUIRE(l_still.connect());
	cam::Environment l_tool(tool("admin-move-refused"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	REQUIRE(cam::test::wait_until(
		[&] {
			for (const auto& l_info: l_observed.environments()) {
				if (l_info.m_id == l_still.id() && l_info.m_online) {
					return true;
				}
			}
			return false;
		},
		10s));
	const auto l_move = [](const cam::AgentId& p_agent, const std::string& p_to) {
		return cam::json{{"cam-admin", 1}, {"op", "move"}, {"id", p_agent.str()}, {"to", p_to}};
	};
	CHECK(ask(l_tool, l_id, l_move(l_keeper, cam::generate_uuid()))["error"] == "unknown destination");
	CHECK(ask(l_tool, l_id, l_move(l_keeper, l_id))["error"] == "already in this environment");
	CHECK(ask(l_tool, l_id, l_move(l_broken, l_still.id()))["error"] == "unknown agent type");
	CHECK(ask(l_tool, l_id, request("move"))["error"] == "no agent \"id\"");
	CHECK(ask(l_tool, l_id, cam::json{{"cam-admin", 1}, {"op", "move"}, {"id", l_keeper.str()}})["error"] ==
		  "no environment \"to\"");
	CHECK(ask(l_tool, l_id, l_move(cam::AgentId::generate(), l_still.id()))["error"] == "unknown agent");
	CHECK_FALSE(ask(l_tool, l_id, l_move(l_keeper, l_still.id())).contains("error"));
	CHECK(ask(l_tool, l_id, l_move(l_keeper, l_still.id()))["error"] == "in transit");
}

TEST_CASE("a request through a network reads, and acts only when the network is given the role act") {
	for (const bool l_network_acts: {false, true}) {
		CAPTURE(l_network_acts);
		const std::string l_namespace = l_network_acts ? "admin-network-acts" : "admin-network";
		auto l_loopback = std::make_shared<cam::transport::LoopbackTransport>(
			cam::transport::TransportConfig{.m_namespace = l_namespace});
		REQUIRE(l_loopback->open());
		cam::EnvironmentConfig l_config = config(l_namespace);
		if (l_network_acts) {
			l_config.m_admin_rights.m_network = cam::AdminRole::Act;
		}
		cam::Environment l_observed(l_config);
		l_observed.add<Thermometer>("thermometer");
		REQUIRE(l_observed.connect(std::make_shared<cam::test::NetworkLike>(l_loopback), {.m_name = "observed"}));
		cam::Environment l_tool(tool(l_namespace));
		REQUIRE(l_tool.connect(l_loopback, {.m_name = "tool"}));
		const Started l_observed_started(l_observed);
		const Started l_tool_started(l_tool);
		const std::string& l_id = l_observed.id();
		CHECK(ask(l_tool, l_id, request("environment"))["role"] == (l_network_acts ? "act" : "read"));
		CHECK(ask(l_tool, l_id, request("agents"))["agents"].size() == 1);
		const cam::json l_pause = ask(l_tool, l_id, request("pause"));
		if (l_network_acts) {
			CHECK(l_pause == cam::json{{"cam-admin", 1}, {"op", "pause"}, {"paused", true}});
			CHECK(l_observed.is_paused());
		} else {
			CHECK(l_pause == cam::json{{"cam-admin", 1}, {"op", "pause"}, {"error", "not allowed"}, {"role", "read"}});
			CHECK_FALSE(l_observed.is_paused());
		}
	}
}

TEST_CASE("the machine given the role read cannot act, and given none cannot read") {
	for (const cam::AdminRole l_role: {cam::AdminRole::Read, cam::AdminRole::None}) {
		const bool l_reads = l_role == cam::AdminRole::Read;
		const std::string l_namespace = l_reads ? "admin-machine-read" : "admin-machine-none";
		cam::EnvironmentConfig l_config = config(l_namespace);
		l_config.m_admin_rights.m_machine = l_role;
		cam::Environment l_observed(l_config);
		const cam::AgentId l_thermometer = l_observed.add<Thermometer>("thermometer");
		cam::Environment l_tool(tool(l_namespace));
		const Started l_observed_started(l_observed);
		const Started l_tool_started(l_tool);
		const std::string& l_id = l_observed.id();
		const cam::json l_agents = ask(l_tool, l_id, request("agents"));
		CHECK(l_agents.contains("agents") == l_reads);
		cam::json l_send = request("send");
		l_send["id"] = l_thermometer.str();
		l_send["content"] = "hello";
		CHECK(ask(l_tool, l_id, l_send)["error"] == "not allowed");
		CHECK(ask(l_tool, l_id, request("resume")) ==
			  cam::json{
				  {"cam-admin", 1}, {"op", "resume"}, {"error", "not allowed"}, {"role", l_reads ? "read" : "none"}});
	}
}

TEST_CASE("an adapter reads by default, and acts once attached with the role act; an agent of the environment acts") {
	cam::Environment l_observed(config("admin-adapters"));
	l_observed.add<Thermometer>("thermometer");
	const auto l_reader = std::make_shared<cam::test::MemoryAdapter>("reader");
	const auto l_actor = std::make_shared<cam::test::MemoryAdapter>("actor");
	REQUIRE(l_observed.attach(l_reader));
	REQUIRE(l_observed.attach(l_actor, cam::AdminRole::Act));
	const Started l_observed_started(l_observed);
	const auto l_ask = [](const cam::test::MemoryAdapter& p_adapter, const cam::json& p_request) {
		cam::AdapterContext* const l_context = p_adapter.context();
		REQUIRE(l_context);
		auto l_reply = l_context->ask("cam-admin", std::make_shared<const cam::json>(p_request), 5s);
		REQUIRE(l_reply.wait_for(10s) == std::future_status::ready);
		const auto l_result = l_reply.get();
		REQUIRE(l_result);
		return l_result.value()->as_json();
	};
	CHECK(l_ask(*l_reader, request("environment"))["role"] == "read");
	CHECK(l_ask(*l_reader, request("pause"))["error"] == "not allowed");
	CHECK_FALSE(l_observed.is_paused());
	// Told rather than asked: the answer comes to the adapter, with the same role
	cam::AdapterContext* const l_reader_context = l_reader->context();
	REQUIRE(l_reader_context);
	REQUIRE(l_reader_context->tell("cam-admin", std::make_shared<const cam::json>(request("pause"))));
	cam::json l_sent_answer;
	CHECK(cam::test::wait_until(
		[&] {
			for (const auto& l_received: l_reader->received()) {
				if (l_received.m_sender.str() == "cam-admin") {
					l_sent_answer = cam::json::parse(l_received.m_text);
					return true;
				}
			}
			return false;
		},
		10s));
	CHECK(l_sent_answer["error"] == "not allowed");
	CHECK_FALSE(l_observed.is_paused());
	CHECK(l_ask(*l_actor, request("environment"))["role"] == "act");
	CHECK(l_ask(*l_actor, request("pause"))["paused"] == true);
	CHECK(l_observed.is_paused());
}

TEST_CASE("a request by name that comes through the transport never reaches the service, whatever origin it names") {
	// The same transport for the environment and the client: the envelopes go from one to the other without a codec
	auto l_loopback = std::make_shared<cam::transport::LoopbackTransport>(
		cam::transport::TransportConfig{.m_namespace = "admin-by-name"});
	REQUIRE(l_loopback->open());
	cam::Environment l_observed(config("admin-by-name"));
	l_observed.add<Thermometer>("thermometer");
	REQUIRE(l_observed.connect(l_loopback, {.m_name = "observed"}));
	const Started l_observed_started(l_observed);
	// An endpoint of the test plays a client of the same process; the origin it names: its own, this environment, none
	for (const std::string l_origin: {"own", "this environment", "none"}) {
		CAPTURE(l_origin);
		cam::transport::Endpoint l_client(l_origin == "none" ? std::string() : cam::generate_uuid(),
										  cam::EndpointConfig{.m_name = "client"});
		REQUIRE(l_client.attach(l_loopback));
		// What the client got, said if the presence does not come: the kind of each envelope and its sender
		std::string l_seen;
		const bool l_present = cam::test::wait_until(
			[&] {
				for (const auto& l_received: l_client.drain()) {
					l_seen += std::to_string(static_cast<int>(l_received.m_kind)) + "@" +
							  l_received.m_sender_environment + " ";
					if (l_received.m_kind == cam::transport::EnvelopeKind::Presence &&
						l_received.m_sender_environment == l_observed.id()) {
						return true;
					}
				}
				return false;
			},
			10s);
		const auto l_statistics = l_client.statistics();
		INFO("received: " << l_seen << "; counters: received " << l_statistics.m_received << ", delivered "
						  << l_statistics.m_delivered << ", inbox overflow " << l_statistics.m_inbox_overflow);
		REQUIRE(l_present);
		auto l_bytes = cam::transport::encode_content(
			MessageContent(std::make_shared<const cam::json>(request("pause"))), ContentEncoding::Json);
		REQUIRE(l_bytes);
		cam::transport::Envelope l_envelope = l_client.make_envelope(cam::transport::EnvelopeKind::Message);
		l_envelope.m_sender_agent = cam::AgentId::generate().str();
		if (l_origin == "this environment") {
			l_envelope.m_origin_environment = l_observed.id();
		}
		l_envelope.m_target_kind = cam::transport::TargetKind::Name;
		l_envelope.m_target_name = "cam-admin";
		l_envelope.m_content_encoding = ContentEncoding::Json;
		l_envelope.m_content = std::move(l_bytes.value());
		REQUIRE(l_client.enqueue(l_client.address(cam::transport::AddressKind::EnvIn, l_observed.id()),
								 std::move(l_envelope)));
		(void) l_client.flush_outbox();
		std::this_thread::sleep_for(500ms);
		bool l_answered = false;
		for (const auto& l_received: l_client.drain()) {
			l_answered = l_answered || l_received.m_kind == cam::transport::EnvelopeKind::Message;
		}
		CHECK_FALSE(l_answered);
		CHECK_FALSE(l_observed.is_paused());
		REQUIRE(l_client.detach());
	}
}

TEST_CASE("an agent named as the administration service is refused when it arrives by migration") {
	cam::Environment l_observed(config("admin-reserved"));
	const Started l_observed_started(l_observed);
	// An endpoint of the test plays another implementation of the protocol that offers such an agent
	const auto l_loopback = cam::transport::open("loopback://admin-reserved");
	REQUIRE(l_loopback);
	cam::transport::Endpoint l_peer(cam::generate_uuid(), cam::EndpointConfig{.m_name = "peer"});
	REQUIRE(l_peer.attach(l_loopback.value()));
	REQUIRE(cam::test::wait_until(
		[&] {
			for (const auto& l_received: l_peer.drain()) {
				if (l_received.m_kind == cam::transport::EnvelopeKind::Presence &&
					l_received.m_sender_environment == l_observed.id()) {
					return true;
				}
			}
			return false;
		},
		10s));
	cam::transport::AgentTransfer l_transfer;
	l_transfer.m_transfer_id = cam::generate_uuid();
	l_transfer.m_type_name = "Thermometer";
	l_transfer.m_agent_id = cam::AgentId::generate().str();
	l_transfer.m_agent_name = "cam-admin";
	cam::transport::Envelope l_offer = l_peer.make_envelope(cam::transport::EnvelopeKind::AgentOffer);
	l_offer.m_payload = std::move(l_transfer);
	REQUIRE(l_peer.enqueue(l_peer.address(cam::transport::AddressKind::EnvAgent, l_observed.id()), std::move(l_offer)));
	(void) l_peer.flush_outbox();
	std::optional<cam::transport::AgentControl> l_reply;
	CHECK(cam::test::wait_until(
		[&] {
			for (auto& l_received: l_peer.drain()) {
				if (l_received.m_kind == cam::transport::EnvelopeKind::AgentReject) {
					l_reply = std::get<cam::transport::AgentControl>(l_received.m_payload);
				}
			}
			return l_reply.has_value();
		},
		10s));
	REQUIRE(l_reply);
	CHECK_FALSE(l_reply->m_accepted);
	CHECK(l_reply->m_reason == "reserved name cam-admin");
	CHECK(l_observed.agents_count() == 0);
	REQUIRE(l_peer.detach());
}

TEST_CASE(
	"an environment asked to create one passes the name to the factory of its program; without one, for a name online or when it throws, it refuses") {
	cam::Environment l_observed(config("admin-create"));
	cam::EnvironmentConfig l_plain_config = config("admin-create");
	l_plain_config.m_endpoint.m_name = "plain";
	cam::Environment l_plain(l_plain_config);
	std::mutex l_mutex;
	std::vector<std::string> l_asked;
	std::vector<std::unique_ptr<cam::Environment>> l_created;
	l_observed.set_environment_factory([&](const std::string& p_name) {
		const std::lock_guard<std::mutex> l_lock(l_mutex);
		l_asked.push_back(p_name);
		if (p_name == "full") {
			throw std::runtime_error("no room");
		}
		cam::EnvironmentConfig l_config = config("admin-create");
		l_config.m_endpoint.m_name = p_name;
		const auto& l_zone = l_created.emplace_back(std::make_unique<cam::Environment>(l_config));
		if (!l_zone->connect()) {
			throw std::runtime_error("cannot connect");
		}
	});
	cam::Environment l_tool(tool("admin-create"));
	const Started l_observed_started(l_observed);
	const Started l_plain_started(l_plain);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	const auto l_create = [](const std::string& p_name) {
		return cam::json{{"cam-admin", 1}, {"op", "create"}, {"name", p_name}};
	};

	CHECK(ask(l_tool, l_plain.id(), l_create("zone-5")) ==
		  cam::json{{"cam-admin", 1}, {"op", "create"}, {"error", "this program creates no environment"}});
	CHECK(ask(l_tool, l_id, l_create("zone-5")) == cam::json{{"cam-admin", 1}, {"op", "create"}, {"name", "zone-5"}});
	CHECK(cam::test::wait_until(
		[&] {
			return std::ranges::any_of(l_tool.environments(),
									   [](const auto& p_info) { return p_info.m_name == "zone-5" && p_info.m_online; });
		},
		10s));
	REQUIRE(cam::test::wait_until(
		[&] {
			return std::ranges::count_if(l_observed.environments(), [](const auto& p_info) {
					   return p_info.m_name == "zone-5" && p_info.m_online;
				   }) == 1;
		},
		10s));
	CHECK(ask(l_tool, l_id, l_create("zone-5"))["error"] == "an environment of this name is online");
	CHECK(ask(l_tool, l_id, l_create("plain"))["error"] == "an environment of this name is online");
	CHECK(ask(l_tool, l_id, l_create("observed"))["error"] == "an environment of this name is online");
	CHECK(ask(l_tool, l_id, l_create("full"))["error"] == "the environment could not be created: no room");
	CHECK(ask(l_tool, l_id, request("create"))["error"] == "no environment \"name\"");
	const std::lock_guard<std::mutex> l_lock(l_mutex);
	CHECK(l_asked == std::vector<std::string>{"zone-5", "full"});
}

TEST_CASE("an environment asked to stop answers, then its simulation ends") {
	std::atomic<int> l_count{0};
	cam::Environment l_observed(config("admin-stop"));
	l_observed.add<Counter>("counter", l_count);
	cam::Environment l_tool(tool("admin-stop"));
	std::atomic<bool> l_ended{false};
	// Run in a thread that tells its end; stopped and joined whatever the checks say
	struct Joined {
		cam::Environment& m_environment;
		std::thread m_thread;
		~Joined() {
			m_environment.stop();
			m_thread.join();
		}
	};
	const Joined l_observed_started{l_observed, std::thread([&] {
										l_observed.start();
										l_ended = true;
									})};
	const Started l_tool_started(l_tool);
	REQUIRE(cam::test::wait_until([&l_count] { return l_count.load() > 5; }, 5s));
	CHECK(ask(l_tool, l_observed.id(), request("stop")) == cam::json{{"cam-admin", 1}, {"op", "stop"}});
	CHECK(cam::test::wait_until([&l_ended] { return l_ended.load(); }, 5s));
}

TEST_CASE("create and stop are actions: the role read cannot ask them") {
	cam::EnvironmentConfig l_config = config("admin-create-read");
	l_config.m_admin_rights.m_machine = cam::AdminRole::Read;
	cam::Environment l_observed(l_config);
	std::atomic<int> l_asked{0};
	l_observed.set_environment_factory([&l_asked](const std::string&) { l_asked.fetch_add(1); });
	cam::Environment l_tool(tool("admin-create-read"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.id();
	CHECK(ask(l_tool, l_id, cam::json{{"cam-admin", 1}, {"op", "create"}, {"name", "zone-5"}}) ==
		  cam::json{{"cam-admin", 1}, {"op", "create"}, {"error", "not allowed"}, {"role", "read"}});
	CHECK(ask(l_tool, l_id, request("stop")) ==
		  cam::json{{"cam-admin", 1}, {"op", "stop"}, {"error", "not allowed"}, {"role", "read"}});
	CHECK(l_asked.load() == 0);
	CHECK(ask(l_tool, l_id, request("environment")).contains("id"));  // still running, still answering
}
