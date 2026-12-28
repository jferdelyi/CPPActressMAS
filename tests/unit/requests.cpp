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

// The door of an environment (Environment::answer, answer_by, make_public): the outside names a request, or a public agent.
// What is not declared is refused, and what a client sends straight to a private agent is refused and counted.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/detail/Correspondents.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>

#include "Forger.hpp"
#include "MemoryAdapter.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::ErrorCode;
	using cam::Mode;

	cam::test::Recorder g_recorder;

	// What an agent shows
	struct Heat {
		double m_degrees = 0;
	};

	// Shows its heat, records what it receives and answers "re:<text>"; told "write to <name>", it writes to that name
	struct Room final : cam::Agent {
		Room(const std::string& p_name, const double p_degrees) : Agent(p_name), m_degrees(p_degrees) {}
		void setup() override { show(Heat{m_degrees}); }
		void action(const cam::MessagePointer& p_message) override {
			const std::string l_text = p_message->to_string();
			g_recorder.record(name() + ":" + l_text);
			if (l_text.starts_with("write to ")) {
				(void) send_by_name(l_text.substr(9), "hello from " + name(), {.m_scope = cam::Scope::Network});
			} else {
				(void) send(p_message->sender(), "re:" + l_text);
			}
		}
		double m_degrees;
	};

	// An environment that runs until the end of the test, records its failures, and has two rooms
	struct House final : cam::Environment {
		explicit House(const std::string& p_namespace, const Mode p_mode = Mode::Parallel) :
				Environment(cam::EnvironmentConfig{.m_mode = p_mode,
												   .m_network = loopback(p_namespace),
												   .m_endpoint = {.m_name = "house"},
												   .m_stop_if_empty = false}) {
			g_recorder.clear();
			m_hall = add<Room>("hall", 19.0);
			add<Room>("attic", 23.0);
		}
		void on_delivery_failure(const cam::Error& p_error) override {
			g_recorder.record("failure:" + p_error.m_message);
		}
		static cam::NetworkConfig loopback(const std::string& p_namespace) {
			return {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace};
		}
		cam::AgentId m_hall;
	};

	std::string outcome(cam::FutureReply p_reply) {
		if (p_reply.wait_for(10s) != std::future_status::ready) {
			return "not resolved";
		}
		const auto l_result = p_reply.get();
		return l_result ? l_result.value()->to_string()
						: std::string("error:") + cam::to_string(l_result.error().m_code);
	}

	// The average of what the rooms show
	cam::Content average(const House& p_house) {
		double l_sum = 0;
		int l_count = 0;
		for (const auto& l_seen: p_house.look<Heat>()) {
			l_sum += l_seen.m_view.m_degrees;
			l_count++;
		}
		return cam::json(l_count == 0 ? 0 : l_sum / l_count);
	}

}  // namespace

TEST_CASE("a function of the program answers a request between two turns, from what the agents show") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel}) {
		CAPTURE(static_cast<int>(l_mode));
		House l_house("requests-answer", l_mode);
		l_house.answer("heat", [&l_house](const cam::Message&) { return average(l_house); });
		l_house.answer_by("hall", "hall");
		const cam::Run l_run = l_house.start_in_background();
		REQUIRE(outcome(l_house.ask("hall", "ready?", 5s)) == "re:ready?");  // the rooms showed their heat
		CHECK(outcome(l_house.ask("heat", {}, 5s)) == "21.0");

		const cam::Client l_client(House::loopback("requests-answer"));
		REQUIRE(l_client.wait_for_environment("house", 10s));
		CHECK(outcome(l_client.ask("house", "heat", {}, 5s)) == "21.0");
		CHECK(outcome(l_client.ask(l_house.id(), "heat", {}, 5s)) == "21.0");
		CHECK(outcome(l_client.ask("house", "hall", "hi", 5s)) == "re:hi");
	}
}

TEST_CASE("the answer comes from the environment, and the function gets what came with the request") {
	House l_house("requests-sender");
	l_house.answer("double", [](const cam::Message& p_message) {
		return cam::json{{"twice", p_message.as_json()["value"].get<int>() * 2}};
	});
	const cam::Run l_run = l_house.start_in_background();
	const cam::Client l_client(House::loopback("requests-sender"));
	REQUIRE(l_client.wait_for_environment("house", 10s));
	const auto l_inside = l_house.ask("double", cam::json{{"value", 4}}, 5s).get();
	const auto l_outside = l_client.ask("house", "double", cam::json{{"value", 5}}, 5s).get();
	REQUIRE(l_inside);
	REQUIRE(l_outside);
	CHECK(l_inside.value()->as_json()["twice"] == 8);
	CHECK(l_outside.value()->as_json()["twice"] == 10);
	for (const auto& l_reply: {l_inside.value(), l_outside.value()}) {
		CHECK(l_reply->sender().str() == "cam-environment");
		CHECK(l_reply->sender_name() == "house");
	}
	CHECK(l_outside.value()->sender_environment() == l_house.id());
}

TEST_CASE("an agent that answers a request stays hidden: the environment signs, wherever the request comes from") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel}) {
		CAPTURE(static_cast<int>(l_mode));
		House l_house("requests-hidden", l_mode);
		l_house.answer_by("welcome", "hall");
		const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
		REQUIRE(l_house.attach(l_bus));
		cam::Client l_client(House::loopback("requests-hidden"));
		const auto l_remote = std::make_shared<cam::test::MemoryAdapter>("remote");
		REQUIRE(l_client.attach(l_remote));
		const cam::Run l_run = l_house.start_in_background();
		REQUIRE(l_client.wait_for_environment("house", 10s));
		std::vector<cam::FutureReply> l_replies;
		l_replies.push_back(l_house.ask("welcome", "hi", 5s));
		l_replies.push_back(l_bus->context()->ask("welcome", "hi", 5s));
		l_replies.push_back(l_client.ask("house", "welcome", "hi", 5s));
		l_replies.push_back(l_remote->context()->ask("welcome", "hi", 5s, "house"));
		for (auto& l_waiting: l_replies) {
			REQUIRE(l_waiting.wait_for(10s) == std::future_status::ready);
			const auto l_reply = l_waiting.get();
			REQUIRE(l_reply);
			CHECK(l_reply.value()->to_string() == "re:hi");
			CHECK(l_reply.value()->sender().str() == "cam-environment");
			CHECK(l_reply.value()->sender_name() == "house");
		}
	}
}

TEST_CASE("an agent stays hidden from an adapter of another environment, which reads who was asked") {
	House l_house("requests-neighbour");
	l_house.answer_by("welcome", "hall");
	const cam::Run l_run = l_house.start_in_background();
	cam::Environment l_office({.m_network = House::loopback("requests-neighbour"),
							   .m_endpoint = {.m_name = "office"},
							   .m_stop_if_empty = false});
	const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
	REQUIRE(l_office.attach(l_bus));
	const cam::Run l_office_run = l_office.start_in_background();
	REQUIRE(l_office.wait_for_environment("house", 10s));
	const auto l_reply = l_bus->context()->ask("welcome", "hi", 5s, "house").get();
	REQUIRE(l_reply);
	CHECK(l_reply.value()->to_string() == "re:hi");
	CHECK(l_reply.value()->sender().str() == "cam-environment");
	CHECK(l_reply.value()->sender_name() == "house");
}

TEST_CASE("what leaves for a client holds neither the id nor the name of the agent that answers") {
	House l_house("requests-wire");
	l_house.answer_by("welcome", "hall");
	const cam::Run l_run = l_house.start_in_background();
	cam::test::Forger l_forger("requests-wire");
	const auto l_answer = l_forger.ask(l_house.id(), "welcome", "hi", [] {});
	REQUIRE(l_answer);
	CHECK(l_answer->m_target_name.empty());  // an answer, not a refusal
	CHECK(l_answer->m_sender_agent == "cam-environment");
	CHECK(l_answer->m_sender_name == "house");
	// The whole envelope, as a network carries it
	const auto l_wire = l_forger.endpoint().transport()->codec()->encode(*l_answer);
	REQUIRE(l_wire);
	const std::string l_text(l_wire.value().begin(), l_wire.value().end());
	CHECK(l_text.find("cam-environment") != std::string::npos);  // what is looked for would be seen
	CHECK(l_text.find("hall") == std::string::npos);
	CHECK(l_text.find(l_house.m_hall.str()) == std::string::npos);
}

TEST_CASE(
	"an agent made public is reached by its name and its id, signs its answers, and its neighbours stay private") {
	for (const Mode l_mode: {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel}) {
		CAPTURE(static_cast<int>(l_mode));
		House l_house("requests-public", l_mode);
		cam::Client l_client(House::loopback("requests-public"));
		const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
		REQUIRE(l_client.attach(l_bus));
		const cam::Run l_run = l_house.start_in_background();
		REQUIRE(l_client.wait_for_environment("house", 10s));
		CHECK(outcome(l_client.ask("house", "hall", "hi", 5s)) == "error:unknown destination");  // private at first
		REQUIRE(l_house.make_public(l_house.m_hall));

		// By its name, from this program and from another
		const auto l_near = l_house.ask("hall", "near", 5s).get();
		const auto l_far = l_client.ask("house", "hall", "far", 5s).get();
		REQUIRE(l_near);
		REQUIRE(l_far);
		CHECK(l_near.value()->to_string() == "re:near");
		CHECK(l_far.value()->to_string() == "re:far");
		for (const auto& l_reply: {l_near.value(), l_far.value()}) {
			CHECK(l_reply->sender() == l_house.m_hall);
			CHECK(l_reply->sender_name() == "hall");
		}
		// By its id, from an adapter, which it answers
		REQUIRE(l_bus->context()->send(l_house.m_hall, "by id"));
		REQUIRE(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
		CHECK(l_bus->received().front().m_text == "re:by id");

		// Its neighbour is as private as before, by its name and by its id
		const auto l_attic = l_house.agent_by_name("attic");
		REQUIRE(l_attic);
		CHECK(outcome(l_client.ask("house", "attic", "hi", 5s)) == "error:unknown destination");
		std::uint64_t l_rejected = l_house.statistics().m_rejected;
		REQUIRE(l_bus->context()->send(*l_attic, "hi"));
		CHECK(cam::test::wait_until([&] { return l_house.statistics().m_rejected > l_rejected; }, 5s));

		// Closed again
		l_house.make_private(l_house.m_hall);
		CHECK(outcome(l_client.ask("house", "hall", "closed", 5s)) == "error:unknown destination");
		CHECK(outcome(l_house.ask("hall", "closed", 5s)) == "error:unknown destination");
		CHECK(g_recorder.count_of("hall:closed") == 0);
		CHECK(g_recorder.count_of("attic:hi") == 0);
	}
}

TEST_CASE("a declared request comes before a public agent of its name, and a private one of that name is passed over") {
	House l_house("requests-order");
	const cam::AgentId l_second = l_house.add<Room>("hall", 21.0);
	REQUIRE(l_house.make_public(l_second));  // added, not inserted yet
	const cam::Run l_run = l_house.start_in_background();
	const auto l_reply = l_house.ask("hall", "who?", 5s).get();
	REQUIRE(l_reply);
	CHECK(l_reply.value()->sender() == l_second);
	l_house.answer("hall", [](const cam::Message&) { return cam::Content("the house"); });
	CHECK(outcome(l_house.ask("hall", "who?", 5s)) == "the house");
}

TEST_CASE("an agent that is not here cannot be made public, and one removed is reached no more") {
	House l_house("requests-gone");
	const auto l_nobody = l_house.make_public(cam::AgentId::generate());
	REQUIRE_FALSE(l_nobody);
	CHECK(l_nobody.error().m_code == ErrorCode::UnknownDestination);
	l_house.make_private(cam::AgentId::generate());  // private already
	REQUIRE(l_house.make_public(l_house.m_hall));
	const cam::Run l_run = l_house.start_in_background();
	REQUIRE(outcome(l_house.ask("hall", "hi", 5s)) == "re:hi");
	l_house.remove(l_house.m_hall);
	CHECK(outcome(l_house.ask("hall", "hi", 1s)) == "error:unknown destination");
	CHECK_FALSE(l_house.make_public(l_house.m_hall));
}

TEST_CASE("a request that nobody declared is refused at once, here and from a client, and counted") {
	House l_house("requests-unknown");
	l_house.answer_by("lost", "nobody");  // its agent is not there
	const cam::Run l_run = l_house.start_in_background();
	const cam::Client l_client(House::loopback("requests-unknown"));
	REQUIRE(l_client.wait_for_environment("house", 10s));
	std::uint64_t l_rejected = l_house.statistics().m_rejected;
	for (const std::string l_request: {"hall", "lost", ""}) {
		CAPTURE(l_request);
		CHECK(outcome(l_house.ask(l_request, "hi", 5s)) == "error:unknown destination");
		const auto l_begin = std::chrono::steady_clock::now();
		CHECK(outcome(l_client.ask("house", l_request, "hi", 20s)) == "error:unknown destination");
		CHECK(std::chrono::steady_clock::now() - l_begin < 10s);
	}
	CHECK(l_house.statistics().m_rejected == l_rejected + 2);  // without a name, it does not leave
	CHECK(outcome(l_client.ask("elsewhere", "hall", "hi", 5s)) == "error:unknown destination");
	CHECK(outcome(l_client.ask("", "hall", "hi", 5s)) == "error:unknown destination");
	CHECK(g_recorder.count_of("hall:hi") == 0);
}

TEST_CASE("a function that throws leaves the reason here: the outside learns that there is no answer") {
	House l_house("requests-throw");
	l_house.answer("break",
				   [](const cam::Message&) -> cam::Content { throw std::runtime_error("the secret of the hall"); });
	const cam::Run l_run = l_house.start_in_background();
	const cam::Client l_client(House::loopback("requests-throw"));
	REQUIRE(l_client.wait_for_environment("house", 10s));
	const auto l_outside = l_client.ask("house", "break", {}, 5s).get();
	REQUIRE_FALSE(l_outside);
	CHECK(l_outside.error().m_code == ErrorCode::Cancelled);
	CHECK(l_outside.error().m_message.find("secret") == std::string::npos);
	CHECK(outcome(l_house.ask("break", {}, 5s)) == "error:cancelled");
	CHECK(cam::test::wait_until(
		[] { return g_recorder.count_of("failure:the request break failed: the secret of the hall") == 2; }, 5s));
}

TEST_CASE("an answer too large for the network is told as such") {
	House l_house("requests-large");
	l_house.answer("book", [](const cam::Message&) { return std::string(2u << 20, 'x'); });
	const cam::Run l_run = l_house.start_in_background();
	const cam::Client l_client(House::loopback("requests-large"));
	REQUIRE(l_client.wait_for_environment("house", 10s));
	CHECK(outcome(l_client.ask("house", "book", {}, 5s)) == "error:too large");
}

TEST_CASE("a request told has no answer, and one declared again changes hands") {
	House l_house("requests-tell");
	std::atomic<int> l_told{0};
	l_house.answer("count", [&l_told](const cam::Message&) -> cam::Content {
		if (l_told.fetch_add(1) == 1) {
			throw std::runtime_error("told");
		}
		return "counted";
	});
	const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
	REQUIRE(l_house.attach(l_bus));
	cam::Client l_client(House::loopback("requests-tell"));
	const auto l_remote = std::make_shared<cam::test::MemoryAdapter>("remote");
	REQUIRE(l_client.attach(l_remote));
	const cam::Run l_run = l_house.start_in_background();
	REQUIRE(l_client.wait_for_environment("house", 10s));
	REQUIRE(l_bus->context()->tell("count", {}));
	REQUIRE(cam::test::wait_until([&l_told] { return l_told.load() == 1; }, 5s));
	REQUIRE(l_remote->context()->tell("count", {}, "house"));
	REQUIRE(cam::test::wait_until([&l_told] { return l_told.load() == 2; }, 5s));
	REQUIRE(l_remote->context()->tell("count", {}, "house"));
	REQUIRE(cam::test::wait_until([&l_told] { return l_told.load() == 3; }, 5s));
	l_house.answer_by("count", "hall");
	CHECK(outcome(l_house.ask("count", "now", 5s)) == "re:now");
	CHECK(l_told.load() == 3);
	// An adapter of a client names the environment; a client answers nothing
	CHECK_FALSE(l_remote->context()->tell("count", {}));
	CHECK(outcome(l_remote->context()->ask("count", {}, 5s)) == "error:unknown destination");
	CHECK(outcome(l_remote->context()->ask("count", "far", 5s, "house")) == "re:far");
	std::this_thread::sleep_for(100ms);
	CHECK(l_bus->received().empty());
	CHECK(l_remote->received().empty());
}

TEST_CASE("a request needs a name, someone who answers, and never takes the name of the administration") {
	cam::Environment l_environment;
	const auto l_answer = [](const cam::Message&) { return cam::Content("here"); };
	CHECK_THROWS_AS(l_environment.answer("", l_answer), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.answer("cam-admin", l_answer), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.answer("time", nullptr), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.answer_by("", "clerk"), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.answer_by("cam-admin", "clerk"), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.answer_by("time", ""), std::invalid_argument);
	CHECK_THROWS_AS(l_environment.answer_by("time", "cam-admin"), std::invalid_argument);
}

TEST_CASE("a request to an environment that does not run waits for it, or ends at its deadline or with it") {
	cam::FutureReply l_cancelled;
	{
		House l_house("requests-stopped");
		l_house.answer("heat", [&l_house](const cam::Message&) { return average(l_house); });
		REQUIRE(l_house.connect());
		const cam::Client l_client(House::loopback("requests-stopped"));
		REQUIRE(l_client.wait_for_environment("house", 10s));
		CHECK(outcome(l_client.ask("house", "heat", {}, 200ms)) == "error:timeout");
		auto l_waiting = l_client.ask("house", "heat", {}, 10s);
		{
			const cam::Run l_run = l_house.start_in_background();
			CHECK(outcome(std::move(l_waiting)).starts_with("error") == false);
		}
		l_cancelled = l_house.ask("heat", {}, 60s);
		CHECK(l_cancelled.wait_for(50ms) == std::future_status::timeout);
	}
	CHECK(outcome(std::move(l_cancelled)) == "error:cancelled");
}

TEST_CASE("what a client sends straight to an agent is refused and counted, whatever way it names it") {
	House l_house("requests-forged");
	const cam::Run l_run = l_house.start_in_background();
	cam::test::Forger l_forger("requests-forged");

	using cam::transport::TargetKind;
	std::uint64_t l_rejected = l_house.statistics().m_rejected;
	for (const TargetKind l_kind: {TargetKind::Id, TargetKind::Name, TargetKind::Fragment, TargetKind::Broadcast}) {
		CAPTURE(static_cast<int>(l_kind));
		auto l_bytes =
			cam::transport::encode_content(cam::MessageContent(std::string("forged")), cam::ContentEncoding::Text);
		REQUIRE(l_bytes);
		cam::transport::Envelope l_envelope = l_forger.endpoint().make_envelope(cam::transport::EnvelopeKind::Message);
		l_envelope.m_sender_agent = cam::AgentId::generate().str();
		l_envelope.m_target_kind = l_kind;
		l_envelope.m_target_id = l_kind == TargetKind::Id ? l_house.m_hall.str() : std::string();
		l_envelope.m_target_name = l_kind == TargetKind::Id || l_kind == TargetKind::Broadcast ? "" : "hall";
		l_envelope.m_content_encoding = cam::ContentEncoding::Text;
		l_envelope.m_content = std::move(l_bytes.value());
		l_forger.send(l_house.id(), std::move(l_envelope));
		++l_rejected;
		CHECK(cam::test::wait_until([&] { return l_house.statistics().m_rejected == l_rejected; }, 5s));
	}
	std::this_thread::sleep_for(100ms);
	CHECK(g_recorder.count() == 0);
}

TEST_CASE("a public agent is written to by its id alone: a broadcast, a name and a fragment stay refused") {
	House l_house("requests-ways");
	REQUIRE(l_house.make_public(l_house.m_hall));
	const cam::Run l_run = l_house.start_in_background();
	cam::test::Forger l_forger("requests-ways");
	using cam::transport::TargetKind;
	std::uint64_t l_rejected = l_house.statistics().m_rejected;
	for (const TargetKind l_kind: {TargetKind::Name, TargetKind::Fragment, TargetKind::Broadcast, TargetKind::Id}) {
		CAPTURE(static_cast<int>(l_kind));
		const std::string l_text = "way " + std::to_string(static_cast<int>(l_kind));
		cam::transport::Envelope l_envelope = l_forger.endpoint().make_envelope(cam::transport::EnvelopeKind::Message);
		l_envelope.m_sender_agent = cam::AgentId::generate().str();
		l_envelope.m_target_kind = l_kind;
		l_envelope.m_target_id = l_kind == TargetKind::Id ? l_house.m_hall.str() : std::string();
		l_envelope.m_target_name = l_kind == TargetKind::Id || l_kind == TargetKind::Broadcast ? "" : "hall";
		l_envelope.m_content_encoding = cam::ContentEncoding::Text;
		l_envelope.m_content.assign(l_text.begin(), l_text.end());
		l_forger.send(l_house.id(), std::move(l_envelope));
		if (l_kind == TargetKind::Id) {
			CHECK(cam::test::wait_until([&] { return g_recorder.count_of("hall:" + l_text) == 1; }, 5s));
		} else {
			++l_rejected;
			CHECK(cam::test::wait_until([&] { return l_house.statistics().m_rejected == l_rejected; }, 5s));
		}
	}
	CHECK(g_recorder.count() == 1);  // the hall, by its id
}

TEST_CASE("an adapter of a client writes back to an agent that wrote to it, and to no other") {
	House l_house("requests-adapter");
	l_house.answer_by("hall", "hall");
	cam::Client l_client(House::loopback("requests-adapter"));
	const auto l_bus = std::make_shared<cam::test::MemoryAdapter>("bus");
	REQUIRE(l_client.attach(l_bus));
	const cam::Run l_run = l_house.start_in_background();
	REQUIRE(l_client.wait_for_environment("house", 10s));
	cam::AdapterContext& l_context = *l_bus->context();
	// By its id, which the client knows: refused on arrival
	const std::uint64_t l_rejected = l_house.statistics().m_rejected;
	REQUIRE(cam::test::wait_until([&] { return static_cast<bool>(l_context.send(l_house.m_hall, "uninvited")); }, 5s));
	CHECK(cam::test::wait_until([&] { return l_house.statistics().m_rejected > l_rejected; }, 5s));
	CHECK(g_recorder.count_of("hall:uninvited") == 0);
	// The hall writes to the bus: the bus may answer it
	REQUIRE(l_context.tell("hall", "write to bus", "house"));
	REQUIRE(cam::test::wait_until([&l_bus] { return l_bus->received().size() == 1; }, 5s));
	CHECK(l_bus->received().front().m_text == "hello from hall");
	REQUIRE(l_context.send(l_bus->received().front().m_sender, "invited"));
	CHECK(cam::test::wait_until([] { return g_recorder.count_of("hall:invited") == 1; }, 5s));
	CHECK(g_recorder.count_of("hall:uninvited") == 0);
}

TEST_CASE("the adapters an agent wrote to are remembered by id, name and fragment, the oldest forgotten first") {
	using cam::detail::Correspondents;
	Correspondents l_correspondents;
	const cam::AgentId l_first = cam::AgentId::generate();
	const cam::AgentId l_second = cam::AgentId::generate();
	l_correspondents.note(l_first, Correspondents::By::Id, "id-1");
	l_correspondents.note(l_first, Correspondents::By::Name, "bus");
	l_correspondents.note(l_second, Correspondents::By::Fragment, "line");
	CHECK(l_correspondents.wrote_to(l_first, "id-1", "any"));
	CHECK(l_correspondents.wrote_to(l_first, "other", "bus"));
	CHECK_FALSE(l_correspondents.wrote_to(l_first, "other", "bus-2"));
	CHECK_FALSE(l_correspondents.wrote_to(l_first, "bus", "id-1"));
	CHECK(l_correspondents.wrote_to(l_second, "other", "my-line-2"));
	CHECK_FALSE(l_correspondents.wrote_to(l_second, "id-1", "bus"));
	// Noted again, it takes no more room; two entries are there before the last of the capacity
	for (std::size_t i = 0; i < Correspondents::CAPACITY; ++i) {
		l_correspondents.note(l_second, Correspondents::By::Fragment, "line");
	}
	CHECK(l_correspondents.wrote_to(l_first, "id-1", "any"));
	for (std::size_t i = 0; i < Correspondents::CAPACITY - 2; ++i) {
		l_correspondents.note(l_second, Correspondents::By::Id, "id-" + std::to_string(i + 2));
	}
	CHECK_FALSE(l_correspondents.wrote_to(l_first, "id-1", "any"));
	CHECK(l_correspondents.wrote_to(l_first, "other", "bus"));
	CHECK(l_correspondents.wrote_to(l_second, "other", "my-line-2"));
}
