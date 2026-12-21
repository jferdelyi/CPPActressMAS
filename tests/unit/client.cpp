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
// and environments from its own thread, and leaves when destroyed, its presence offline. It is a member of the space, not
// an environment: no list of environments shows it, no hook of an environment is called for it, and neither the
// administration channel nor an agent on the move reaches it.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>
#include <CPPActressMAS/util/Identifier.h>

#include "MemoryAdapter.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	cam::test::Recorder g_recorder;

	// Answers "re:<text>" to the sender of each text.
	struct Answerer final : cam::Agent {
		explicit Answerer(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			(void) send(p_message->get_sender(), "re:" + p_message->as_text());
		}
	};

	// Records the environments that join and leave.
	struct Observed final : cam::Environment {
		explicit Observed(cam::NetworkConfig p_network) :
				Environment(cam::EnvironmentConfig{
					.m_mode = Mode::Parallel, .m_network = std::move(p_network), .m_stop_if_empty = false}) {}
		void on_environment_joined(const cam::transport::EnvironmentInfo& p_info) override {
			g_recorder.record("joined:" + p_info.m_id);
		}
		void on_environment_left(const cam::transport::EnvironmentInfo& p_info) override {
			g_recorder.record("left:" + p_info.m_id);
		}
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

	bool knows(const cam::Client& p_client, const std::string& p_environment) {
		return cam::test::wait_until(
			[&] {
				for (const auto& l_info: p_client.environments()) {
					if (l_info.m_id == p_environment && l_info.m_online) {
						return true;
					}
				}
				return false;
			},
			10s);
	}

	// The reply of an agent, asked again while the directory of the client does not know it yet
	std::string ask_agent(const cam::Client& p_client, const cam::AgentId& p_agent, const std::string& p_text) {
		std::string l_outcome;
		(void) cam::test::wait_until(
			[&] {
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
				l_outcome = l_result ? l_result.value()->to_string()
									 : std::string("error:") + cam::transport::to_string(l_result.error().m_code);
				return true;
			},
			10s);
		return l_outcome;
	}

	std::string outcome(std::future<cam::transport::Result<cam::MessagePointer>> p_reply) {
		if (p_reply.wait_for(10s) != std::future_status::ready) {
			return "not resolved";
		}
		const auto l_result = p_reply.get();
		return l_result ? l_result.value()->to_string()
						: std::string("error:") + cam::transport::to_string(l_result.error().m_code);
	}

	bool listed(const std::vector<cam::transport::EnvironmentInfo>& p_environments, const std::string& p_id) {
		return std::any_of(p_environments.begin(), p_environments.end(),
						   [&p_id](const auto& p_info) { return p_info.m_id == p_id; });
	}

	// An endpoint of the test on the loopback of a namespace: it sees the envelopes as they travel, and sends its own.
	struct Watcher {
		explicit Watcher(const std::string& p_namespace) :
				m_endpoint(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "watcher"}) {
			const auto l_loopback = cam::transport::open("loopback://" + p_namespace);
			REQUIRE(l_loopback);
			REQUIRE(m_endpoint.attach(l_loopback.value()));
		}
		Watcher(const Watcher&) = delete;
		Watcher& operator=(const Watcher&) = delete;
		~Watcher() { (void) m_endpoint.detach(); }

		// Keeps what arrived since the last call
		void read() {
			for (auto& l_envelope: m_endpoint.drain()) {
				m_received.push_back(std::move(l_envelope));
			}
		}

		// The presences a member announced, in order
		std::vector<cam::transport::Presence> presences_of(const std::string& p_id) {
			read();
			std::vector<cam::transport::Presence> l_presences;
			for (const auto& l_envelope: m_received) {
				if (l_envelope.m_kind == cam::transport::EnvelopeKind::Presence &&
					l_envelope.m_sender_environment == p_id) {
					l_presences.push_back(std::get<cam::transport::Presence>(l_envelope.m_payload));
				}
			}
			return l_presences;
		}

		// The envelopes of a kind received, after a wait long enough for an answer on the loopback
		std::size_t count_after(const cam::transport::EnvelopeKind p_kind, const std::chrono::milliseconds p_wait) {
			std::this_thread::sleep_for(p_wait);
			read();
			return static_cast<std::size_t>(
				std::count_if(m_received.begin(), m_received.end(),
							  [p_kind](const auto& p_envelope) { return p_envelope.m_kind == p_kind; }));
		}

		// A request of the administration channel to a member, as a program of the machine sends it
		void ask_admin(const std::string& p_member, const json& p_request) {
			auto l_bytes = cam::transport::encode_content(cam::MessageContent(std::make_shared<const json>(p_request)),
														  cam::ContentEncoding::Json);
			REQUIRE(l_bytes);
			cam::transport::Envelope l_envelope = m_endpoint.make_envelope(cam::transport::EnvelopeKind::Message);
			l_envelope.m_sender_agent = cam::AgentId::generate().str();  // the reply address
			l_envelope.m_target_kind = cam::transport::TargetKind::Environment;
			l_envelope.m_target_id = p_member;
			l_envelope.m_content_encoding = cam::ContentEncoding::Json;
			l_envelope.m_content = std::move(l_bytes.value());
			REQUIRE(m_endpoint.enqueue(m_endpoint.address(cam::transport::AddressKind::EnvIn, p_member),
									   std::move(l_envelope)));
			(void) m_endpoint.flush_outbox();
		}

		// An agent on the move offered to a member, as another environment offers it
		void offer_agent(const std::string& p_member, const std::string& p_type_name) {
			cam::transport::AgentTransfer l_transfer;
			l_transfer.m_transfer_id = cam::generate_uuid();
			l_transfer.m_type_name = p_type_name;
			l_transfer.m_agent_id = cam::AgentId::generate().str();
			l_transfer.m_agent_name = "visitor";
			cam::transport::Envelope l_offer = m_endpoint.make_envelope(cam::transport::EnvelopeKind::AgentOffer);
			l_offer.m_payload = std::move(l_transfer);
			REQUIRE(m_endpoint.enqueue(m_endpoint.address(cam::transport::AddressKind::EnvAgent, p_member),
									   std::move(l_offer)));
			(void) m_endpoint.flush_outbox();
		}

		cam::transport::Endpoint m_endpoint;
		std::vector<cam::transport::Envelope> m_received;
	};

}  // namespace

TEST_CASE(
	"a client joins a namespace, asks an agent and an environment, and its presence goes offline when it leaves") {
	g_recorder.clear();
	Observed l_observed({.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-ask"});
	const cam::AgentId l_answerer = l_observed.add<Answerer>("answerer");
	const Started l_started(l_observed);
	Watcher l_watcher("client-ask");
	std::string l_client_id;
	{
		const cam::Client l_client({.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-ask"},
								   {.m_name = "probe"});
		l_client_id = l_client.get_id();
		REQUIRE(knows(l_client, l_observed.get_id()));
		CHECK(ask_agent(l_client, l_answerer, "hello") == "re:hello");
		CHECK(outcome(l_client.ask_by_name("answerer", std::string("again"), 5s,
										   {.m_scope = cam::transport::Scope::Network})) == "re:again");
		auto l_agents = l_client.ask_environment(l_observed.get_id(), json{{"cam-admin", 1}, {"op", "agents"}}, 5s);
		REQUIRE(l_agents.wait_for(10s) == std::future_status::ready);
		const auto l_answer = l_agents.get();
		REQUIRE(l_answer);
		REQUIRE(l_answer.value()->as_json()["agents"].size() == 1);
		CHECK(l_answer.value()->as_json()["agents"][0]["name"] == "answerer");
	}
	// Destroyed: it left the namespace, its presence offline; a client, from its first presence to its last
	CHECK(cam::test::wait_until(
		[&] {
			const auto l_presences = l_watcher.presences_of(l_client_id);
			return !l_presences.empty() && !l_presences.back().m_online;
		},
		10s));
	const auto l_presences = l_watcher.presences_of(l_client_id);
	REQUIRE_FALSE(l_presences.empty());
	CHECK(l_presences.front().m_online);
	CHECK(std::all_of(l_presences.begin(), l_presences.end(), [](const auto& p_presence) {
		return p_presence.m_kind == cam::transport::PresenceKind::Client;
	}));
	// The observed environment reads that presence at its turn boundary, and calls no hook for a client
	std::this_thread::sleep_for(500ms);
	CHECK_FALSE(g_recorder.contains("joined:" + l_client_id));
	CHECK_FALSE(g_recorder.contains("left:" + l_client_id));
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

TEST_CASE(
	"neither an environment nor another client lists a client or calls a hook for it, yet both reach its adapter") {
	g_recorder.clear();
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-unlisted"};
	Observed l_observed(l_network);
	const cam::AgentId l_answerer = l_observed.add<Answerer>("answerer");
	const Started l_started(l_observed);
	const cam::Client l_probe(l_network, {.m_name = "probe"});
	cam::Client l_desk(l_network, {.m_name = "desk"});
	const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
	const auto l_echo = std::make_shared<cam::test::MemoryAdapter>("echo", false, true);  // answers "re:<text>"
	REQUIRE(l_desk.attach(l_bus));
	REQUIRE(l_desk.attach(l_echo));
	cam::AdapterContext* const l_bus_context = l_bus->context();
	cam::AdapterContext* const l_echo_context = l_echo->context();
	REQUIRE(l_bus_context);
	REQUIRE(l_echo_context);
	// The environment answered the probe: it read its presence first
	REQUIRE(ask_agent(l_probe, l_answerer, "hi") == "re:hi");
	// An agent answers an adapter of the desk by its id
	CHECK(cam::test::wait_until(
		[&] { return static_cast<bool>(l_bus_context->send(l_answerer, std::string("hello"))); }, 10s));
	CHECK(cam::test::wait_until([&l_bus] { return !l_bus->received().empty(); }, 10s));
	REQUIRE_FALSE(l_bus->received().empty());
	CHECK(l_bus->received().front().m_text == "re:hello");
	// The probe reaches the other adapter of the desk: it read the presence of the desk
	CHECK(ask_agent(l_probe, l_echo_context->id(), "ping") == "re:ping");
	// Yet no list shows a client, and the environment called no hook for one
	CHECK(listed(l_probe.environments(), l_observed.get_id()));
	CHECK_FALSE(listed(l_probe.environments(), l_desk.get_id()));
	CHECK_FALSE(listed(l_desk.environments(), l_probe.get_id()));
	CHECK_FALSE(listed(l_observed.environments(), l_probe.get_id()));
	CHECK_FALSE(listed(l_observed.environments(), l_desk.get_id()));
	CHECK_FALSE(g_recorder.contains("joined:" + l_probe.get_id()));
	CHECK_FALSE(g_recorder.contains("joined:" + l_desk.get_id()));
}

TEST_CASE(
	"asking a client as an environment, or a client for an administration service, ends at once in UnknownDestination") {
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-not-asked"};
	Observed l_observed(l_network);
	const cam::AgentId l_answerer = l_observed.add<Answerer>("answerer");
	const Started l_started(l_observed);
	cam::Client l_probe(l_network, {.m_name = "probe"});
	const cam::Client l_other(l_network, {.m_name = "other"});
	const auto l_echo = std::make_shared<cam::test::MemoryAdapter>("echo", false, true);
	REQUIRE(l_probe.attach(l_echo));
	REQUIRE(l_echo->context());
	// The environment and the other client know the probe: they reached it
	REQUIRE(ask_agent(l_probe, l_answerer, "hi") == "re:hi");
	REQUIRE(ask_agent(l_other, l_echo->context()->id(), "ping") == "re:ping");
	const json l_request{{"cam-admin", 1}, {"op", "agents"}};
	auto l_from_environment = l_observed.ask_environment(l_probe.get_id(), l_request, 5s);
	REQUIRE(l_from_environment.wait_for(0s) == std::future_status::ready);
	CHECK(outcome(std::move(l_from_environment)) == "error:unknown destination");
	auto l_from_client = l_other.ask_environment(l_probe.get_id(), l_request, 5s);
	REQUIRE(l_from_client.wait_for(0s) == std::future_status::ready);
	CHECK(outcome(std::move(l_from_client)) == "error:unknown destination");
	// The administration service is the one of an environment, asked by its id: a client has none of its own
	for (const auto l_scope: {cam::transport::Scope::Local, cam::transport::Scope::Network}) {
		CAPTURE(static_cast<int>(l_scope));
		auto l_by_name =
			l_probe.ask_by_name("cam-admin", std::make_shared<const json>(l_request), 5s, {.m_scope = l_scope});
		REQUIRE(l_by_name.wait_for(0s) == std::future_status::ready);
		CHECK(outcome(std::move(l_by_name)) == "error:unknown destination");
	}
}

TEST_CASE("an add or an agent on the move sent to a client through the transport gets no answer") {
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-refuses"};
	Observed l_observed(l_network);
	l_observed.register_agent_type<Answerer>(
		"ClientAnswerer");  // in the catalogue of the process: what a client would build
	const Started l_started(l_observed);
	const cam::Client l_client(l_network);
	REQUIRE(knows(l_client, l_observed.get_id()));
	// A program of the machine, which may act: the environment answers its add
	Watcher l_tool("client-refuses");
	const json l_add{{"cam-admin", 1}, {"op", "add"}, {"type", "ClientAnswerer"}, {"name", "added"}};
	l_tool.ask_admin(l_observed.get_id(), l_add);
	CHECK(cam::test::wait_until(
		[&l_tool] { return l_tool.count_after(cam::transport::EnvelopeKind::Message, 0ms) == 1; }, 10s));
	CHECK(cam::test::wait_until([&l_observed] { return l_observed.agents_count() == 1; }, 10s));
	// The same add to the client, then an agent offered to it: a client hosts no agent and has no channel
	l_tool.ask_admin(l_client.get_id(), l_add);
	l_tool.offer_agent(l_client.get_id(), "ClientAnswerer");
	CHECK(l_tool.count_after(cam::transport::EnvelopeKind::Message, 500ms) == 1);
	CHECK(l_tool.count_after(cam::transport::EnvelopeKind::AgentAccept, 0ms) == 0);
	CHECK(l_tool.count_after(cam::transport::EnvelopeKind::AgentReject, 0ms) == 0);
}

TEST_CASE("an agent asked to move to a client stays where it is") {
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "client-move"};
	Observed l_observed(l_network);
	l_observed.register_agent_type<Answerer>("ClientAnswerer");
	const cam::AgentId l_answerer = l_observed.add<Answerer>("answerer");
	const Started l_started(l_observed);
	const cam::Client l_client(l_network);
	REQUIRE(ask_agent(l_client, l_answerer, "hi") == "re:hi");  // the environment knows the client
	auto l_moved = l_client.ask_environment(
		l_observed.get_id(),
		json{{"cam-admin", 1}, {"op", "move"}, {"id", l_answerer.str()}, {"to", l_client.get_id()}}, 5s);
	REQUIRE(l_moved.wait_for(10s) == std::future_status::ready);
	const auto l_answer = l_moved.get();
	REQUIRE(l_answer);
	CHECK(l_answer.value()->as_json().value("error", std::string()) == "unknown destination");
	std::this_thread::sleep_for(500ms);
	CHECK(l_observed.agents_count() == 1);
}
