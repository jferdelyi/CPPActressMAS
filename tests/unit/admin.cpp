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

#include <atomic>
#include <chrono>
#include <future>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <Environment.h>
#include <transport/Facade.h>
#include <transport/codec/ContentCodec.h>
#include <util/Identifier.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using namespace cam::transport;
	using cam::ContentEncoding;
	using cam::MessageContent;
	using Mode = cam::EnvironmentMasMode;

	// Publishes its temperature as an observable and saves it with its number of turns.
	struct Thermometer final : cam::Agent {
		explicit Thermometer(const std::string& p_name) : Agent(p_name, true) {}
		void setup() override { (*m_observables)["celsius"] = 21.5; }
		void default_action() override { ++m_turns; }
		[[nodiscard]] json save_state() const override { return {{"celsius", 21.5}, {"unit", "C"}}; }
		int m_turns = 0;
	};

	// Its saved state cannot be read.
	struct Broken final : cam::Agent {
		explicit Broken(const std::string& p_name) : Agent(p_name) {}
		[[nodiscard]] json save_state() const override { throw std::runtime_error("disk full"); }
	};

	// Counts its actions.
	struct Counter final : cam::Agent {
		Counter(const std::string& p_name, std::atomic<int>& p_count) : Agent(p_name), m_count(p_count) {}
		void default_action() override { m_count.fetch_add(1); }
		std::atomic<int>& m_count;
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

	cam::EnvironmentConfig config(const std::string& p_namespace, const bool p_admin = true, const int p_turns = 0) {
		return {.m_turns = p_turns, .m_mode = Mode::Parallel, .m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace},
				.m_endpoint = {.m_name = "observed"}, .m_stop_if_empty = false, .m_admin = p_admin};
	}

	// A tool: no agent, idle until something arrives
	cam::EnvironmentConfig tool(const std::string& p_namespace) {
		return {.m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace}, .m_stop_if_empty = false};
	}

	// The answer of an environment once the tool knows it
	json ask(const cam::Environment& p_tool, const std::string& p_environment, const json& p_request) {
		json l_answer;
		const bool l_known = cam::test::wait_until([&] {
			for (const auto& l_info: p_tool.environments()) {
				if (l_info.m_id == p_environment && l_info.m_online) {
					return true;
				}
			}
			return false;
		}, 10s);
		REQUIRE(l_known);
		auto l_reply = p_tool.ask_environment(p_environment, p_request, 5s);
		REQUIRE(l_reply.wait_for(10s) == std::future_status::ready);
		const auto l_result = l_reply.get();
		REQUIRE(l_result);
		return l_result.value()->as_json();
	}

	json request(const std::string& p_operation) {
		return {{"cam-admin", 1}, {"op", p_operation}};
	}

} // namespace

TEST_CASE("an environment tells what it is, its agents, and an agent with its observables and saved state") {
	cam::Environment l_observed(config("admin-read"));
	l_observed.register_agent_type<Thermometer>("AdminThermometer");  // a type of this anonymous namespace is not named otherwise
	const cam::AgentId l_thermometer = l_observed.add<Thermometer>("thermometer");
	l_observed.add<Broken>("broken");
	cam::Environment l_tool(tool("admin-read"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);

	const json l_environment = ask(l_tool, l_observed.get_id(), request("environment"));
	CHECK(l_environment["cam-admin"] == 1);
	CHECK(l_environment["op"] == "environment");
	CHECK(l_environment["id"] == l_observed.get_id());
	CHECK(l_environment["name"] == "observed");
	CHECK(l_environment["namespace"] == "admin-read");
	CHECK(l_environment["mode"] == "parallel");
	CHECK(l_environment["agents"] == 2);
	CHECK(l_environment["boundaries"].get<std::uint64_t>() > 0);
	CHECK(l_environment["statistics"].contains("delivered"));
	CHECK_FALSE(l_environment.contains("error"));

	const json l_agents = ask(l_tool, l_observed.get_id(), request("agents"));
	REQUIRE(l_agents["agents"].size() == 2);
	CHECK(l_agents["agents"][0]["id"] == l_thermometer.str());
	CHECK(l_agents["agents"][0]["name"] == "thermometer");
	CHECK(l_agents["agents"][0]["state"] == "alive");
	CHECK(l_agents["agents"][0]["type"] == "AdminThermometer");
	CHECK(l_agents["agents"][1]["name"] == "broken");
	CHECK(l_agents["agents"][1]["type"].is_null());  // a type without a wire name

	json l_ask_agent = request("agent");
	l_ask_agent["id"] = l_thermometer.str();
	const json l_agent = ask(l_tool, l_observed.get_id(), l_ask_agent);
	CHECK(l_agent["name"] == "thermometer");
	CHECK(l_agent["type"] == "AdminThermometer");
	CHECK(l_agent["observables"]["celsius"] == 21.5);
	CHECK(l_agent["state"] == "alive");
	CHECK(l_agent["saved_state"] == json{{"celsius", 21.5}, {"unit", "C"}});
	CHECK_FALSE(l_agent.contains("error"));
}

TEST_CASE("an agent whose saved state cannot be read is told, with the rest of its answer") {
	cam::Environment l_observed(config("admin-broken"));
	const cam::AgentId l_broken = l_observed.add<Broken>("broken");
	cam::Environment l_tool(tool("admin-broken"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	json l_request = request("agent");
	l_request["id"] = l_broken.str();
	const json l_answer = ask(l_tool, l_observed.get_id(), l_request);
	CHECK(l_answer["name"] == "broken");
	CHECK(l_answer["state"] == "alive");
	CHECK(l_answer["saved_state"].is_null());
	CHECK(l_answer["error"] == "save_state failed: disk full");
}

TEST_CASE("a request of another version, without operation, of an unknown one or about an unknown agent gets an error") {
	cam::Environment l_observed(config("admin-errors"));
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-errors"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const std::string& l_id = l_observed.get_id();
	CHECK(ask(l_tool, l_id, json{{"op", "agents"}})["error"] == "no \"cam-admin\" version");
	CHECK(ask(l_tool, l_id, json{{"cam-admin", 2}, {"op", "agents"}})["error"] == "version 2 unknown, this environment speaks version 1");
	CHECK(ask(l_tool, l_id, json{{"cam-admin", 1}})["error"] == "no \"op\"");
	CHECK(ask(l_tool, l_id, request("pause"))["error"] == "unknown operation pause");
	CHECK(ask(l_tool, l_id, request("agent"))["error"] == "no agent \"id\"");
	json l_unknown = request("agent");
	l_unknown["id"] = cam::AgentId::generate().str();
	const json l_answer = ask(l_tool, l_id, l_unknown);
	CHECK(l_answer["error"] == "unknown agent");
	CHECK(l_answer["op"] == "agent");
	CHECK(ask(l_tool, l_id, json::array())["error"] == "a request is a JSON object");
}

TEST_CASE("an environment unknown, or the tool itself, is refused at once") {
	cam::Environment l_tool(tool("admin-refused"));
	const Started l_tool_started(l_tool);
	auto l_unknown = l_tool.ask_environment(cam::generate_uuid(), request("environment"), 5s);
	REQUIRE(l_unknown.wait_for(0s) == std::future_status::ready);
	CHECK(l_unknown.get().error().m_code == ErrorCode::UnknownDestination);
	auto l_itself = l_tool.ask_environment(l_tool.get_id(), request("environment"), 5s);
	REQUIRE(l_itself.wait_for(0s) == std::future_status::ready);
	CHECK(l_itself.get().error().m_code == ErrorCode::InvalidTarget);
}

TEST_CASE("an environment with the administration off answers that it is off") {
	cam::Environment l_observed(config("admin-off", false));
	l_observed.add<Thermometer>("thermometer");
	cam::Environment l_tool(tool("admin-off"));
	const Started l_observed_started(l_observed);
	const Started l_tool_started(l_tool);
	const json l_answer = ask(l_tool, l_observed.get_id(), request("agents"));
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
	Endpoint l_client(l_client_id, EndpointConfig{.m_name = "client"});
	REQUIRE(l_client.attach(l_loopback.value()));
	// The presence of the observed environment says it is on the loopback
	REQUIRE(cam::test::wait_until([&] {
		for (const auto& l_received: l_client.drain()) {
			if (l_received.m_kind == EnvelopeKind::Presence && l_received.m_sender_environment == l_observed.get_id()) {
				return true;
			}
		}
		return false;
	}, 10s));
	const json l_request = request("environment");
	for (const ContentEncoding l_encoding: {ContentEncoding::Json, ContentEncoding::MessagePack, ContentEncoding::Cbor, ContentEncoding::Text}) {
		CAPTURE(static_cast<int>(l_encoding));
		const MessageContent l_content = l_encoding == ContentEncoding::Text ? MessageContent(l_request.dump())
																			  : MessageContent(std::make_shared<const json>(l_request));
		auto l_bytes = encode_content(l_content, l_encoding);
		REQUIRE(l_bytes);
		Envelope l_envelope = l_client.make_envelope(EnvelopeKind::Message);
		l_envelope.m_sender_agent = cam::AgentId::generate().str();  // the reply address
		l_envelope.m_target_kind = TargetKind::Environment;
		l_envelope.m_target_id = l_observed.get_id();
		l_envelope.m_content_encoding = l_encoding;
		l_envelope.m_content = std::move(l_bytes.value());
		REQUIRE(l_client.enqueue(l_client.address(AddressKind::EnvIn, l_observed.get_id()), std::move(l_envelope)));
		(void) l_client.flush_outbox();
		std::optional<Envelope> l_answer;
		CHECK(cam::test::wait_until([&] {
			for (auto& l_received: l_client.drain()) {
				if (l_received.m_kind == EnvelopeKind::Message) {
					l_answer = std::move(l_received);
				}
			}
			return l_answer.has_value();
		}, 10s));
		REQUIRE(l_answer);
		CHECK(l_answer->m_content_encoding == l_encoding);
		CHECK(l_answer->m_sender_agent == "cam-admin");
		const auto l_decoded = decode_content(l_answer->m_content, l_answer->m_content_encoding);
		REQUIRE(l_decoded);
		const json l_value = l_encoding == ContentEncoding::Text ? json::parse(std::get<std::string>(l_decoded.value()))
																  : *std::get<std::shared_ptr<const json>>(l_decoded.value());
		CHECK(l_value["id"] == l_observed.get_id());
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
	REQUIRE(cam::test::wait_until([&] {
		for (const auto& l_info: l_tool.environments()) {
			if (l_info.m_id == l_observed.get_id() && l_info.m_online) {
				return true;
			}
		}
		return false;
	}, 5s));
	// A first request waits in the environment before its first turn, whatever the speed of the machine: it is answered
	// at the first boundary, while the simulation runs
	const auto l_received = l_observed.statistics().m_received;
	auto l_first = l_tool.ask_environment(l_observed.get_id(), request("agents"), 10s);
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
		auto l_reply = l_tool.ask_environment(l_observed.get_id(), request("agents"), 1s);
		if (l_reply.wait_for(2s) == std::future_status::ready && l_reply.get()) {
			++l_answers;
		}
	}
	l_runner.join();
	CHECK(l_count.load() == TURNS - 1);
	CHECK(l_answers > 0);
}

TEST_CASE("an agent named as the administration service is refused when it arrives by migration") {
	cam::Environment l_observed(config("admin-reserved"));
	const Started l_observed_started(l_observed);
	// An endpoint of the test plays another implementation of the protocol that offers such an agent
	const auto l_loopback = cam::transport::open("loopback://admin-reserved");
	REQUIRE(l_loopback);
	Endpoint l_peer(cam::generate_uuid(), EndpointConfig{.m_name = "peer"});
	REQUIRE(l_peer.attach(l_loopback.value()));
	REQUIRE(cam::test::wait_until([&] {
		for (const auto& l_received: l_peer.drain()) {
			if (l_received.m_kind == EnvelopeKind::Presence && l_received.m_sender_environment == l_observed.get_id()) {
				return true;
			}
		}
		return false;
	}, 10s));
	AgentTransfer l_transfer;
	l_transfer.m_transfer_id = cam::generate_uuid();
	l_transfer.m_type_name = "Thermometer";
	l_transfer.m_agent_id = cam::AgentId::generate().str();
	l_transfer.m_agent_name = "cam-admin";
	Envelope l_offer = l_peer.make_envelope(EnvelopeKind::AgentOffer);
	l_offer.m_payload = std::move(l_transfer);
	REQUIRE(l_peer.enqueue(l_peer.address(AddressKind::EnvAgent, l_observed.get_id()), std::move(l_offer)));
	(void) l_peer.flush_outbox();
	std::optional<AgentControl> l_reply;
	CHECK(cam::test::wait_until([&] {
		for (auto& l_received: l_peer.drain()) {
			if (l_received.m_kind == EnvelopeKind::AgentReject) {
				l_reply = std::get<AgentControl>(l_received.m_payload);
			}
		}
		return l_reply.has_value();
	}, 10s));
	REQUIRE(l_reply);
	CHECK_FALSE(l_reply->m_accepted);
	CHECK(l_reply->m_reason == "reserved name cam-admin");
	CHECK(l_observed.agents_count() == 0);
	REQUIRE(l_peer.detach());
}
