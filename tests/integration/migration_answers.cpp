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

// The migration protocol as one environment answers it, move by move: a bare endpoint on the same loopback speaks for
// the other side, so that each offer and each control is the one the test writes, a refused one included. The agents
// never assert.

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>
#include <CPPActressMAS/util/Identifier.h>

#include "Recorder.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::transport::EnvelopeKind;

	cam::test::Recorder g_recorder;

	// Records its messages, and moves once when it is given a target; a state that is not an object does not load.
	struct Visitor final : cam::Agent {
		explicit Visitor(const std::string& p_name) : Agent(p_name) {}
		Visitor(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(get_name() + ":" + p_message->to_string());
		}
		void default_action() override {
			if (!m_target.empty()) {
				(void) move(std::exchange(m_target, {}));
			}
		}
		void load_state(const json& p_state) override { (void) p_state.at("known"); }

	private:
		std::string m_target;
	};

	// An environment that takes a visitor, one turn at each start.
	struct Site final : cam::Environment {
		explicit Site(const std::shared_ptr<cam::transport::Transport>& p_transport) :
				Environment({.m_turns = 1, .m_mode = cam::EnvironmentMasMode::Sequential}) {
			register_agent_type<Visitor>("Visitor");
			REQUIRE(connect(p_transport, cam::transport::EndpointConfig{.m_name = "site"}));
		}
	};

	// The other side of the moves: what it sends is what the test writes, what it receives is kept.
	class Peer final {
	public:
		Peer(const std::shared_ptr<cam::transport::Transport>& p_transport, std::string p_site) :
				m_endpoint(cam::generate_uuid(), cam::transport::EndpointConfig{.m_name = "peer"}),
				m_site(std::move(p_site)) {
			REQUIRE(m_endpoint.attach(p_transport));
			cam::transport::Envelope l_presence = m_endpoint.make_envelope(EnvelopeKind::Presence);
			cam::transport::Presence l_online;
			l_online.m_node_id = p_transport->node_id();
			l_online.m_environment_id = id();
			l_online.m_environment_name = "peer";
			l_online.m_namespace = m_endpoint.ns();
			l_online.m_online = true;
			l_presence.m_payload = std::move(l_online);
			send(cam::transport::AddressKind::EnvPresence, id(), std::move(l_presence));
		}

		[[nodiscard]] const std::string& id() const { return m_endpoint.environment_id(); }

		void offer(cam::transport::AgentTransfer p_transfer) {
			cam::transport::Envelope l_envelope = m_endpoint.make_envelope(EnvelopeKind::AgentOffer);
			l_envelope.m_payload = std::move(p_transfer);
			send(cam::transport::AddressKind::EnvAgent, m_site, std::move(l_envelope));
		}

		void control(const EnvelopeKind p_kind, const std::string& p_transfer_id, const std::string& p_agent_id,
					 const std::uint32_t p_hold_ms = 0) {
			cam::transport::Envelope l_envelope = m_endpoint.make_envelope(p_kind);
			cam::transport::AgentControl l_control;
			l_control.m_transfer_id = p_transfer_id;
			l_control.m_agent_id = p_agent_id;
			l_control.m_accepted = p_kind != EnvelopeKind::AgentReject;
			l_control.m_hold_ms = p_hold_ms;
			l_envelope.m_payload = std::move(l_control);
			send(cam::transport::AddressKind::EnvIn, m_site, std::move(l_envelope));
		}

		// The answers of the site since the last call, each as "<kind>:<reason>", the offers as "offer".
		std::vector<std::string> answers() {
			std::vector<std::string> l_answers;
			for (const cam::transport::Envelope& l_envelope: m_endpoint.drain()) {
				if (const auto* l_transfer = std::get_if<cam::transport::AgentTransfer>(&l_envelope.m_payload)) {
					m_offered = *l_transfer;
					l_answers.emplace_back("offer");
				} else if (const auto* l_control = std::get_if<cam::transport::AgentControl>(&l_envelope.m_payload)) {
					m_answered = l_control->m_agent_id;
					l_answers.push_back(name_of(l_envelope.m_kind) + ":" + l_control->m_reason);
				}
			}
			return l_answers;
		}

		// The last agent the site offered.
		[[nodiscard]] const cam::transport::AgentTransfer& offered() const { return m_offered; }

		// The agent the last answer is about.
		[[nodiscard]] const std::string& answered() const { return m_answered; }

		// How many envelopes of the site it could not read.
		[[nodiscard]] std::uint64_t rejected() const { return m_endpoint.statistics().m_rejected; }

		void leave() { REQUIRE(m_endpoint.detach()); }

	private:
		static std::string name_of(const EnvelopeKind p_kind) {
			switch (p_kind) {
				case EnvelopeKind::AgentAccept: return "accept";
				case EnvelopeKind::AgentReject: return "reject";
				case EnvelopeKind::AgentCommit: return "commit";
				case EnvelopeKind::AgentAbort: return "abort";
				case EnvelopeKind::AgentCommitted: return "committed";
				default: return "?";
			}
		}

		void send(const cam::transport::AddressKind p_kind, const std::string& p_target,
				  cam::transport::Envelope&& p_envelope) {
			REQUIRE(m_endpoint.enqueue(m_endpoint.address(p_kind, p_target), std::move(p_envelope)));
			REQUIRE(m_endpoint.flush_outbox().empty());
		}

		cam::transport::Endpoint m_endpoint;
		std::string m_site;
		cam::transport::AgentTransfer m_offered;
		std::string m_answered;
	};

	cam::transport::AgentTransfer visitor(const std::string& p_agent_id) {
		cam::transport::AgentTransfer l_transfer;
		l_transfer.m_transfer_id = cam::generate_uuid();
		l_transfer.m_type_name = "Visitor";
		l_transfer.m_agent_id = p_agent_id;
		l_transfer.m_agent_name = "v";
		return l_transfer;
	}

	std::shared_ptr<cam::transport::LoopbackTransport> open_loopback() {
		auto l_transport = std::make_shared<cam::transport::LoopbackTransport>(cam::transport::TransportConfig{},
																			   cam::transport::LoopbackOptions{});
		REQUIRE(l_transport->open());
		return l_transport;
	}

	using Answers = std::vector<std::string>;

} // namespace

TEST_SUITE("migration answers") {
	TEST_CASE("an offer that cannot be taken is refused with its reason, and counted") {
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		const cam::AgentId l_resident = l_site.add<Visitor>("r");
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		(void) l_peer.answers();
		cam::transport::AgentTransfer l_transfer = visitor("visitor-1");
		std::string l_reason;
		SUBCASE("the name of the administration service") {
			l_transfer.m_agent_name = "cam-admin";
			l_reason = "reserved name cam-admin";
		}
		SUBCASE("a type nobody registered") {
			l_transfer.m_type_name = "Nobody";
			l_reason = "unknown agent type Nobody";
		}
		SUBCASE("an agent already here") {
			l_transfer.m_agent_id = l_resident.str();
			l_reason = "agent already present";
		}
		SUBCASE("a state that is not a JSON value") {
			l_transfer.m_state_encoding = cam::ContentEncoding::Text;
			l_transfer.m_state = {'x'};
			l_reason = "invalid agent state: agent state is not a JSON value";
		}
		SUBCASE("a state that does not decode") {
			l_transfer.m_state_encoding = cam::ContentEncoding::Json;
			l_transfer.m_state = {'{'};
			l_reason = "invalid agent state: ";
		}
		SUBCASE("a state the agent does not load") {
			l_transfer.m_state_encoding = cam::ContentEncoding::Json;
			l_transfer.m_state = {'{', '}'};
			l_reason = "invalid agent state: ";
		}
		l_peer.offer(l_transfer);
		l_site.start();
		const Answers l_answers = l_peer.answers();
		REQUIRE(l_answers.size() == 1);
		if (l_reason.ends_with(": ")) {  // the reason goes on in the words of the JSON library
			CHECK(l_answers.front().starts_with("reject:" + l_reason));
			CHECK(l_answers.front().size() > ("reject:" + l_reason).size());
		} else {
			CHECK(l_answers.front() == "reject:" + l_reason);
		}
		CHECK(l_site.statistics().m_migrations_failed == 1);
		CHECK(l_site.agents_count() == 1);
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}

	TEST_CASE("an offer of an agent whose identifier is too long is refused, and its origin reads why") {
		// The refusal gives back the identifier received: without one it is an invalid envelope, which the origin
		// rejects, to wait for its own time out
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		(void) l_peer.answers();
		const auto l_unreadable = l_peer.rejected();
		const std::string l_long = cam::generate_uuid();
		l_peer.offer(visitor(l_long));
		l_site.start();
		CHECK(l_peer.answers() == Answers{"reject:agent identifier longer than 15 characters"});
		CHECK(l_peer.answered() == l_long);
		CHECK(l_peer.rejected() == l_unreadable);
		CHECK(l_site.statistics().m_migrations_failed == 1);
		CHECK(l_site.agents_count() == 0);
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}

	TEST_CASE("an offer is accepted once, its confirmation answered as often as it comes, the agent started once") {
		g_recorder.clear();
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		(void) l_peer.answers();
		const cam::transport::AgentTransfer l_transfer = visitor("visitor-1");
		l_peer.offer(l_transfer);
		l_peer.offer(l_transfer);  // while the agent is held
		l_site.start();
		CHECK(l_peer.answers() == Answers{"accept:"});
		CHECK(l_site.agents_count() == 0);
		l_peer.control(EnvelopeKind::AgentCommit, l_transfer.m_transfer_id, l_transfer.m_agent_id);
		l_site.start();
		CHECK(l_peer.answers() == Answers{"committed:"});
		CHECK(l_site.agents_count() == 1);
		l_peer.offer(l_transfer);  // once it started
		l_peer.control(EnvelopeKind::AgentCommit, l_transfer.m_transfer_id, l_transfer.m_agent_id);
		l_site.start();
		CHECK(l_peer.answers() == Answers{"committed:"});
		CHECK(l_site.agents_count() == 1);
		CHECK(l_site.statistics().m_migrations_completed == 1);
		CHECK(l_site.statistics().m_stale_control == 0);
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}

	TEST_CASE("an order for a move that is not here is counted, and answered by nothing") {
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		(void) l_peer.answers();
		for (const EnvelopeKind l_kind: {EnvelopeKind::AgentCommit, EnvelopeKind::AgentAbort, EnvelopeKind::AgentAccept,
										 EnvelopeKind::AgentReject, EnvelopeKind::AgentCommitted}) {
			l_peer.control(l_kind, cam::generate_uuid(), "visitor-1");
		}
		l_site.start();
		CHECK(l_peer.answers().empty());
		CHECK(l_site.statistics().m_stale_control == 5);
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}

	TEST_CASE("a queued message that cannot be read is refused and counted, the others reach the agent in order") {
		g_recorder.clear();
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		(void) l_peer.answers();
		cam::transport::AgentTransfer l_transfer = visitor("visitor-1");
		const auto l_queue = [&](const std::string& p_sender, const cam::ContentEncoding p_encoding,
								 const std::string& p_content) {
			cam::transport::Envelope l_queued;
			l_queued.m_kind = EnvelopeKind::Message;
			l_queued.m_sender_environment = l_peer.id();
			l_queued.m_stream_kind = cam::transport::StreamKind::In;
			l_queued.m_stream_target = l_site.get_id();
			l_queued.m_sender_agent = p_sender;
			l_queued.m_target_kind = cam::transport::TargetKind::Id;
			l_queued.m_target_id = l_transfer.m_agent_id;
			l_queued.m_content_encoding = p_encoding;
			l_queued.m_content.assign(p_content.begin(), p_content.end());
			l_transfer.m_queue.push_back(std::move(l_queued));
		};
		l_queue("friend", cam::ContentEncoding::Text, "first");
		l_queue("friend", cam::ContentEncoding::Json, "{");
		l_queue(cam::generate_uuid(), cam::ContentEncoding::Text, "sender too long");
		l_queue("friend", cam::ContentEncoding::Text, "last");
		const auto l_rejected = l_site.statistics().m_rejected;
		l_peer.offer(l_transfer);
		l_site.start();
		CHECK(l_peer.answers() == Answers{"accept:"});
		CHECK(l_site.statistics().m_rejected == l_rejected + 2);
		l_peer.control(EnvelopeKind::AgentCommit, l_transfer.m_transfer_id, l_transfer.m_agent_id);
		l_site.start();
		l_site.start();
		CHECK(g_recorder.entries() == Answers{"v:first", "v:last"});
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}

	TEST_CASE("an acceptance after the confirmation is counted, and the confirmation is not sent again for it") {
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		l_site.add<Visitor>("v", l_peer.id());
		l_site.start();
		l_site.start();
		REQUIRE(l_peer.answers() == Answers{"offer"});
		const std::string l_transfer_id = l_peer.offered().m_transfer_id;
		const std::string l_agent_id = l_peer.offered().m_agent_id;
		SUBCASE("a proof before the confirmation") {
			l_peer.control(EnvelopeKind::AgentCommitted, l_transfer_id, l_agent_id);
			l_site.start();
			CHECK(l_peer.answers().empty());
			CHECK(l_site.statistics().m_stale_control == 1);
			CHECK(l_site.agents_count() == 1);
			l_peer.control(EnvelopeKind::AgentAccept, l_transfer_id, l_agent_id, 10000);
			l_site.start();
			CHECK(l_peer.answers() == Answers{"commit:"});
		}
		SUBCASE("a second acceptance") {
			l_peer.control(EnvelopeKind::AgentAccept, l_transfer_id, l_agent_id, 10000);
			l_peer.control(EnvelopeKind::AgentAccept, l_transfer_id, l_agent_id, 10000);
			l_site.start();
			CHECK(l_peer.answers() == Answers{"commit:"});
			CHECK(l_site.statistics().m_stale_control == 1);
		}
		CHECK(l_site.agents_count() == 0);
		l_peer.control(EnvelopeKind::AgentCommitted, l_transfer_id, l_agent_id);
		l_site.start();
		CHECK(l_site.statistics().m_migrations_completed == 1);
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}

	TEST_CASE("an environment that stops while it waits for a proof refuses the agents offered meanwhile") {
		const auto l_transport = open_loopback();
		Site l_site(l_transport);
		Peer l_peer(l_transport, l_site.get_id());
		l_site.start();
		l_site.add<Visitor>("v", l_peer.id());
		l_site.start();
		l_site.start();
		REQUIRE(l_peer.answers() == Answers{"offer"});
		l_peer.control(EnvelopeKind::AgentAccept, l_peer.offered().m_transfer_id, l_peer.offered().m_agent_id, 10000);
		l_site.start();
		REQUIRE(l_peer.answers() == Answers{"commit:"});
		l_site.stop();
		std::thread l_run([&l_site] { l_site.start(); });  // ends at the proof only
		bool l_refused = false;
		const auto l_deadline = std::chrono::steady_clock::now() + 10s;
		for (int i = 0; !l_refused && std::chrono::steady_clock::now() < l_deadline; i++) {
			l_peer.offer(visitor("visitor-" + std::to_string(i)));
			std::this_thread::sleep_for(5ms);
			const Answers l_answers = l_peer.answers();
			l_refused = std::ranges::find(l_answers, "reject:the destination is stopping") != l_answers.end();
		}
		l_peer.control(EnvelopeKind::AgentCommitted, l_peer.offered().m_transfer_id, l_peer.offered().m_agent_id);
		l_run.join();
		CHECK(l_refused);
		CHECK(l_site.statistics().m_migrations_completed == 1);
		CHECK(l_site.agents_count() == 0);
		l_peer.leave();
		REQUIRE(l_site.disconnect());
	}
}
