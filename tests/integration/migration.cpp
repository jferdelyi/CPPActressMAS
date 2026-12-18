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

// Three-step agent migration (offer, accept or reject, commit or abort) between environments connected
// through the loopback transport. Each environment runs one turn per start() (p_no_turns = 1), so the
// turns of two or three environments interleave deterministically on one thread. Agents record into a
// Recorder and never assert.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <thread>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>

#include "Recorder.hpp"

namespace {

	using namespace std::chrono_literals;
	using Mode = cam::EnvironmentMasMode;

	cam::test::Recorder g_recorder;

	const std::uint8_t* raw(const std::string& p_text) {
		return reinterpret_cast<const std::uint8_t*>(p_text.data());
	}

	std::string code(const cam::transport::Result<void>& p_result) {
		return p_result ? "ok" : to_string(p_result.error().m_code);
	}

	// Label of each test environment, by id: agents only know their environment's id.
	std::map<std::string, std::string> g_labels;

	// Environment with a label, recording its transport hooks.
	struct TestEnvironment final : cam::Environment {
		explicit TestEnvironment(std::string p_label, const Mode p_mode = Mode::Sequential) : Environment(1, p_mode), m_label(std::move(p_label)) {
			g_labels[get_id()] = m_label;
		}
		// From a whole configuration
		TestEnvironment(std::string p_label, const cam::EnvironmentConfig& p_config) : Environment(p_config), m_label(std::move(p_label)) {
			g_labels[get_id()] = m_label;
		}
		// Accepting only the given agent types: the catalogue of the process is shared by every environment
		TestEnvironment(std::string p_label, std::vector<std::string> p_accepted_types) :
				Environment({.m_turns = 1, .m_mode = Mode::Sequential, .m_accepted_agent_types = std::move(p_accepted_types)}),
				m_label(std::move(p_label)) {
			g_labels[get_id()] = m_label;
		}
		void on_environment_joined(const cam::transport::EnvironmentInfo& p_info) override { g_recorder.record(m_label + ":joined:" + p_info.m_name); }
		void on_environment_left(const cam::transport::EnvironmentInfo& p_info) override { g_recorder.record(m_label + ":left:" + p_info.m_name); }
		void on_delivery_failure(const cam::transport::Error& p_error) override { g_recorder.record(m_label + ":failure:" + to_string(p_error.m_code)); }
	private:
		std::string m_label;
	};

	std::string label_of(const cam::Environment* p_environment) {
		return g_labels.at(p_environment->get_id());
	}

	// Goes to "away", comes back "home", then stops; counts its turns in its state.
	struct Traveler final : cam::Agent {
		explicit Traveler(const std::string& p_name) : Agent(p_name) {}
		Traveler(const std::string& p_name, std::string p_home, std::string p_away) :
				Agent(p_name), m_home(std::move(p_home)), m_away(std::move(p_away)) {}

		void setup() override {
			m_observables->insert_or_assign("hops", m_hops);
			g_recorder.record(get_name() + ":setup@" + label_of(get_environment()) + " counter=" + std::to_string(m_counter));
		}

		void default_action() override {
			++m_counter;
			if (m_hops == 0) {
				m_hops = 1;
				g_recorder.record(get_name() + ":move:" + code(move(m_away)));
			} else if (m_hops == 1) {
				m_hops = 2;
				g_recorder.record(get_name() + ":move:" + code(move(m_home)));
			} else {
				g_recorder.record(get_name() + ":done@" + label_of(get_environment()) + " counter=" + std::to_string(m_counter)
								  + " hops=" + get_observables()->at("hops").dump());
				stop();
			}
		}

		[[nodiscard]] json save_state() const override {
			return {{"home", m_home}, {"away", m_away}, {"hops", m_hops}, {"counter", m_counter}};
		}

		void load_state(const json& p_state) override {
			m_home = p_state.at("home").get<std::string>();
			m_away = p_state.at("away").get<std::string>();
			m_hops = p_state.at("hops").get<int>();
			m_counter = p_state.at("counter").get<int>();
		}

	private:
		std::string m_home;
		std::string m_away;
		int m_hops = 0;
		int m_counter = 0;
	};

	// Uses observables and records the hops it sees, at each perception.
	struct Spotter final : cam::Agent {
		explicit Spotter(const std::string& p_name) : Agent(p_name, true) {}
		[[nodiscard]] bool perception_filter(const cam::ObservablesPointer& p_observed) const override {
			return p_observed->contains("hops");
		}
		void see(const std::vector<cam::ObservablesPointer>& p_observable_agents) override {
			for (const auto& l_observed: p_observable_agents) {
				g_recorder.record(get_name() + ":hops=" + l_observed->at("hops").dump());
			}
		}
	};

	// Moves once to a target, then records every turn it runs.
	struct Hopper final : cam::Agent {
		explicit Hopper(const std::string& p_name) : Agent(p_name) {}
		Hopper(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void setup() override { g_recorder.record(get_name() + ":setup@" + label_of(get_environment())); }
		void default_action() override {
			if (!m_moved) {
				m_moved = true;
				g_recorder.record(get_name() + ":move:" + code(move(m_target)));
				return;
			}
			g_recorder.record(get_name() + ":running@" + label_of(get_environment()));
		}
		[[nodiscard]] json save_state() const override { return {{"target", m_target}, {"moved", m_moved}}; }
		void load_state(const json& p_state) override {
			m_target = p_state.at("target").get<std::string>();
			m_moved = p_state.at("moved").get<bool>();
		}
	private:
		std::string m_target;
		bool m_moved = false;
	};

	// Receiver that moves once at its first default_action and records every message it handles.
	struct MovingReceiver final : cam::Agent {
		explicit MovingReceiver(const std::string& p_name) : Agent(p_name) {}
		MovingReceiver(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void setup() override { g_recorder.record(get_name() + ":setup@" + label_of(get_environment())); }
		void action(const cam::MessagePointer& p_message) override {
			g_recorder.record(get_name() + ":" + p_message->to_string() + "@" + label_of(get_environment())
							  + (p_message->get_sender_environment().empty() ? "" : " remote"));
			g_recorder.record(get_name() + ":from:" + p_message->get_sender_name() + ":" + p_message->to_string());
			if (p_message->kind() == cam::ContentKind::Text) {
				g_recorder.record(get_name() + ":text:" + p_message->as_text());
			}
		}
		void default_action() override {
			if (!m_moved) {
				m_moved = true;
				g_recorder.record(get_name() + ":move:" + code(move(m_target)));
			}
		}
		[[nodiscard]] json save_state() const override { return {{"target", m_target}, {"moved", m_moved}}; }
		void load_state(const json& p_state) override {
			m_target = p_state.at("target").get<std::string>();
			m_moved = p_state.at("moved").get<bool>();
		}
	private:
		std::string m_target;
		bool m_moved = false;
	};

	// How a Feeder sends its "<prefix><n>": bytes, a text, or a shared text.
	enum class FeedKind { Bytes, Text, SharedText };

	// Sends "<prefix><n>" to a given id every turn, from its second turn.
	struct Feeder final : cam::Agent {
		Feeder(const std::string& p_name, cam::AgentId p_target_id, std::string p_prefix, const FeedKind p_kind = FeedKind::Bytes) :
				Agent(p_name), m_target_id(p_target_id), m_prefix(std::move(p_prefix)), m_kind(p_kind) {}
		void default_action() override {
			const std::string l_text = m_prefix + std::to_string(++m_count);
			const auto l_result = m_kind == FeedKind::Bytes ? send(m_target_id, raw(l_text), l_text.size())
								: m_kind == FeedKind::Text ? send(m_target_id, l_text)
								: send(m_target_id, cam::Text(l_text));
			g_recorder.record(get_name() + ":" + l_text + ":" + code(l_result));
		}
	private:
		cam::AgentId m_target_id;
		std::string m_prefix;
		FeedKind m_kind;
		int m_count = 0;
	};

	// Agent type never named: anonymous namespace, never registered by any test (the catalogue is per process).
	struct Unlisted final : cam::Agent {
		Unlisted(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void default_action() override {
			if (!m_moved) {
				m_moved = true;
				g_recorder.record(get_name() + ":move:" + code(move(m_target)));
			}
		}
	private:
		std::string m_target;
		bool m_moved = false;
	};

	// Agent type named by one environment only; the destination does not accept it.
	struct Stranger final : cam::Agent {
		explicit Stranger(const std::string& p_name) : Agent(p_name) {}
		Stranger(const std::string& p_name, std::string p_target) : Agent(p_name), m_target(std::move(p_target)) {}
		void default_action() override {
			if (!m_done) {
				m_done = true;
				g_recorder.record(get_name() + ":move:" + code(move(m_target)));
			}
		}
	private:
		std::string m_target;
		bool m_done = false;
	};

	std::shared_ptr<cam::transport::LoopbackTransport> open_loopback(cam::transport::LoopbackOptions p_options = {}) {
		auto l_transport = std::make_shared<cam::transport::LoopbackTransport>(cam::transport::TransportConfig{}, std::move(p_options));
		REQUIRE(l_transport->open());
		return l_transport;
	}

	cam::transport::EndpointConfig config(const std::string& p_name, const std::chrono::milliseconds p_migration_timeout = 5000ms,
						  const std::chrono::milliseconds p_accept_hold = 15000ms,
						  const std::chrono::milliseconds p_commit_retry = 1000ms) {
		cam::transport::EndpointConfig l_config;
		l_config.m_name = p_name;
		l_config.m_migration_timeout = p_migration_timeout;
		l_config.m_accept_hold_timeout = p_accept_hold;
		l_config.m_commit_retry = p_commit_retry;
		return l_config;
	}

	bool is_kind(const cam::transport::Envelope& p_envelope, const cam::transport::EnvelopeKind p_kind) {
		return p_envelope.m_kind == p_kind;
	}

} // namespace

TEST_SUITE("migration") {

	TEST_CASE("move: pre-conditions") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");

		SUBCASE("offline: NotConnected, the agent stays and runs on") {
			l_a.add<Hopper>("h", l_b.get_id());
			l_a.start();
			l_a.start();
			l_a.start();
			CHECK(g_recorder.contains("h:move:not connected"));
			CHECK(g_recorder.contains("h:running@A"));
			CHECK(l_a.agents_count() == 1);
		}
		SUBCASE("unknown destination and own environment") {
			l_a.register_agent_type<Hopper>("Hopper");
			REQUIRE(l_a.connect(l_transport, config("A")));
			l_a.add<Hopper>("h1", "cccccccc-0000-4000-8000-000000000003");
			l_a.add<Hopper>("h2", l_a.get_id());
			l_a.start();
			l_a.start();
			CHECK(g_recorder.contains("h1:move:unknown destination"));
			CHECK(g_recorder.contains("h2:move:invalid target"));
			REQUIRE(l_a.disconnect());
		}
		SUBCASE("type not registered at the origin") {
			REQUIRE(l_b.connect(l_transport, config("B")));
			REQUIRE(l_a.connect(l_transport, config("A")));
			l_a.add<Unlisted>("h", l_b.get_id());  // Hopper is named by the other cases of this process
			l_a.start();
			l_a.start();
			CHECK(g_recorder.contains("h:move:unknown agent type"));
			CHECK(l_a.agents_count() == 1);
			REQUIRE(l_a.disconnect());
			REQUIRE(l_b.disconnect());
		}
	}

	TEST_CASE("round trip: the agent keeps its id, its state, its observables, and runs setup again") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Traveler>("Traveler");
		l_b.register_agent_type<Traveler>("Traveler");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		const cam::AgentId l_id = l_a.add<Traveler>("t", l_a.get_id(), l_b.get_id());
		l_b.start();

		l_a.start();  // inserted, setup
		l_a.start();  // counter 1: move to B (offer sent at the end of the turn)
		CHECK(g_recorder.contains("t:move:ok"));
		CHECK(l_a.agents_count() == 1);  // still here, in transit
		l_b.start();  // offer: copy kept aside, accept sent
		CHECK(l_b.agents_count() == 0);
		l_a.start();  // accept: commit sent; the agent stays here, in transit, until B proves its start
		l_b.start();  // commit: inserted; setup runs again with the carried state; proof sent
		CHECK(l_b.agents_count() == 1);
		CHECK(l_b.get_agent_name(l_id) == "t");
		CHECK(g_recorder.contains("t:setup@B counter=1"));
		CHECK(l_b.statistics().m_migrations_completed == 1);
		l_a.start();  // proof: copy destroyed
		CHECK(l_a.agents_count() == 0);
		CHECK(l_a.statistics().m_migrations_completed == 1);

		l_b.start();  // counter 2: move home
		l_a.start();  // offer: accept
		l_b.start();  // accept: commit
		l_a.start();  // commit: inserted, setup
		CHECK(g_recorder.contains("t:setup@A counter=2"));
		l_a.start();  // counter 3: done
		CHECK(g_recorder.contains("t:done@A counter=3 hops=2"));
		l_b.start();  // proof of the way home
		CHECK(l_a.statistics().m_migrations_completed == 2);
		CHECK(l_b.statistics().m_migrations_completed == 2);
		CHECK(l_a.statistics().m_migrations_failed == 0);
		CHECK(l_b.statistics().m_migrations_failed == 0);
		CHECK(l_a.statistics().m_stale_control == 0);

		const auto l_entries = g_recorder.entries();
		const std::vector<std::string> l_expected = {
				"A:joined:B", "B:joined:A", "t:setup@A counter=0", "t:move:ok", "t:setup@B counter=1", "t:move:ok",
				"t:setup@A counter=2", "t:done@A counter=3 hops=2"};
		CHECK(l_entries == l_expected);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("an agent that arrives is seen with the observables it brings, before its setup runs again") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Traveler>("Traveler");
		l_b.register_agent_type<Traveler>("Traveler");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_b.add<Spotter>("s");  // inserted before the traveler arrives: it runs first in each turn of B
		l_a.add<Traveler>("t", l_a.get_id(), l_b.get_id());
		l_b.start();  // the setup of the spotter
		l_a.start();  // setup: hops 0 observable
		l_a.start();  // move to B
		l_b.start();  // offer: accept sent; nothing to see yet
		l_a.start();  // accept: commit sent
		l_b.start();  // commit: inserted with the hops it brings, seen at once; then its setup shows hops 1
		CHECK(g_recorder.count_of("s:hops=0") == 1);
		CHECK(g_recorder.count_of("s:hops=1") == 0);
		l_b.start();
		CHECK(g_recorder.count_of("s:hops=1") == 1);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("with the setup in the same turn, an agent that arrives runs its setup and its action in its first turn there") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B", cam::EnvironmentConfig{.m_turns = 1, .m_mode = Mode::Sequential, .m_run_setup_separately = false});
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_a.start();  // setup alone, the default of A
		l_a.start();  // move to B
		l_b.start();  // offer: accept
		l_a.start();  // accept: commit
		l_b.start();  // commit: inserted; setup, then its action, in the same turn
		CHECK(g_recorder.count_of("h:setup@B") == 1);
		CHECK(g_recorder.count_of("h:running@B") == 1);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("refused by the destination: unregistered type, the agent resumes at the origin") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B", std::vector<std::string>{});  // B accepts no type
		l_a.register_agent_type<Hopper>("Hopper");  // B does not register it
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();  // setup
		l_a.start();  // move: offer
		l_b.start();  // reject
		CHECK(l_b.statistics().m_migrations_failed == 1);
		l_a.start();  // reject applied: agent restored and runs this turn
		CHECK(g_recorder.contains("A:failure:unknown agent type"));
		CHECK(g_recorder.contains("h:running@A"));
		CHECK(l_a.agents_count() == 1);
		CHECK(l_a.statistics().m_migrations_failed == 1);
		CHECK(l_b.agents_count() == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("lost acceptance: the origin times out, aborts and restores; the destination discards") {
		g_recorder.clear();
		cam::transport::LoopbackOptions l_options;
		l_options.m_drop_if = [](const cam::transport::Envelope& p_envelope) { return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentAccept); };
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B", 50ms, 150ms)));
		REQUIRE(l_a.connect(l_transport, config("A", 50ms, 150ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept (dropped by the transport)
		l_a.start();  // nothing yet: agent in transit, does not run
		CHECK_FALSE(g_recorder.contains("h:running@A"));
		std::this_thread::sleep_for(60ms);
		l_a.start();  // deadline passed: abort sent, agent restored and runs
		CHECK(g_recorder.contains("A:failure:timeout"));
		CHECK(g_recorder.contains("h:running@A"));
		CHECK(l_a.statistics().m_migrations_failed == 1);
		l_b.start();  // abort: pending copy dropped
		CHECK(l_b.agents_count() == 0);
		CHECK(l_b.statistics().m_migrations_failed == 1);
		CHECK(l_b.statistics().m_stale_control == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("late acceptance: ignored and counted, the agent stays at the origin") {
		g_recorder.clear();
		cam::transport::LoopbackOptions l_options;
		l_options.m_hold_if = [](const cam::transport::Envelope& p_envelope) { return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentAccept); };
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B", 50ms, 150ms)));
		REQUIRE(l_a.connect(l_transport, config("A", 50ms, 150ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept (held)
		std::this_thread::sleep_for(60ms);
		l_a.start();  // timeout: abort, restore
		CHECK(g_recorder.contains("h:running@A"));
		l_b.start();  // abort applied
		CHECK(l_transport->release_held() == 1);
		l_a.start();  // late accept: stale
		CHECK(l_a.statistics().m_stale_control == 1);
		CHECK(l_a.agents_count() == 1);
		CHECK(l_b.agents_count() == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("every confirmation lost: the destination releases the agent, which comes back to its origin") {
		g_recorder.clear();
		cam::transport::LoopbackOptions l_options;
		l_options.m_drop_if = [](const cam::transport::Envelope& p_envelope) { return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommit); };
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B", 50ms, 100ms)));
		REQUIRE(l_a.connect(l_transport, config("A", 1000ms, 100ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept, with its hold of 100 ms
		l_a.start();  // commit (dropped): the agent stays here, in transit
		CHECK(l_a.agents_count() == 1);
		CHECK(l_a.statistics().m_migrations_completed == 0);
		std::this_thread::sleep_for(110ms);
		l_b.start();  // hold deadline passed: the pending copy is released, and the origin told
		CHECK(l_b.agents_count() == 0);
		CHECK(l_b.statistics().m_migrations_failed == 1);
		l_a.start();  // release: the agent runs here again
		CHECK(l_a.agents_count() == 1);
		CHECK(l_a.statistics().m_migrations_completed == 0);
		CHECK(l_a.statistics().m_migrations_failed == 1);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 0);
		CHECK(g_recorder.contains("h:running@A"));
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("messages during and after the move follow the agent, in order") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		TestEnvironment l_c("C");
		l_a.register_agent_type<MovingReceiver>("MovingReceiver");
		l_b.register_agent_type<MovingReceiver>("MovingReceiver");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		REQUIRE(l_c.connect(l_transport, config("C")));
		const cam::AgentId l_receiver = l_a.add<MovingReceiver>("r", l_b.get_id());
		l_a.add<Feeder>("f", l_receiver, "m");
		l_c.add<Feeder>("g", l_receiver, "c");

		l_b.start();
		l_a.start();  // r and f inserted (AgentAdded published), setup
		l_c.start();  // C learns r@A; g set up
		l_a.start();  // r: move (offer at the end of the turn); f: m1 to r (local, held in r's queue, carried by the offer)
		CHECK(g_recorder.contains("f:m1:ok"));
		l_b.start();  // offer accepted
		l_c.start();  // g: c1 to r, routed to A (C still believes r is at A)
		l_a.start();  // boundary: accept -> commit, r stays at A until B proves it started; turn: f: m2 to r, held
		CHECK(l_a.agents_count() == 2);
		CHECK(g_recorder.contains("f:m2:ok"));
		l_b.start();  // commit: r inserted, proof sent to A; setup runs again
		CHECK(g_recorder.contains("r:setup@B"));
		l_a.start();  // proof: r removed, m2 and c1 held for it forwarded to B, directory r@B; f: m3 to r through it
		CHECK(l_a.statistics().m_forwarded == 2);
		CHECK(g_recorder.contains("f:m3:ok"));
		l_b.start();  // r handles m1; m2, c1 and m3 follow
		l_b.start();
		const auto l_entries = g_recorder.entries();
		const auto l_position = [&](const std::string& p_entry) {
			return std::find(l_entries.begin(), l_entries.end(), p_entry) - l_entries.begin();
		};
		CHECK(g_recorder.contains("r:m1@B remote"));
		CHECK(g_recorder.contains("r:m2@B remote"));
		CHECK(g_recorder.contains("r:c1@B remote"));
		CHECK(g_recorder.contains("r:m3@B remote"));
		CHECK(l_position("r:m1@B remote") < l_position("r:m2@B remote"));
		CHECK(l_position("r:m2@B remote") < l_position("r:m3@B remote"));
		// Each message names its sender: carried by the offer (m1), forwarded by A (m2, c1), sent to B (m3)
		CHECK(g_recorder.contains("r:from:f:m1"));
		CHECK(g_recorder.contains("r:from:f:m2"));
		CHECK(g_recorder.contains("r:from:g:c1"));
		CHECK(g_recorder.contains("r:from:f:m3"));
		CHECK(l_b.statistics().m_unknown_destination == 0);
		CHECK(l_a.statistics().m_unknown_destination == 0);
		l_c.start();  // C applies AgentMoved: r@B
		l_c.start();  // g: c2 straight to B
		l_b.start();
		l_b.start();
		CHECK(g_recorder.contains("r:c2@B remote"));
		CHECK(g_recorder.contains("r:from:g:c2"));
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
		REQUIRE(l_c.disconnect());
	}

	TEST_CASE("texts carried by the offer and forwarded after the move arrive as text, shared or not") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		TestEnvironment l_c("C");
		l_a.register_agent_type<MovingReceiver>("MovingReceiver");
		l_b.register_agent_type<MovingReceiver>("MovingReceiver");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		REQUIRE(l_c.connect(l_transport, config("C")));
		const cam::AgentId l_receiver = l_a.add<MovingReceiver>("r", l_b.get_id());
		l_a.add<Feeder>("f", l_receiver, "t", FeedKind::Text);
		l_c.add<Feeder>("g", l_receiver, "s", FeedKind::SharedText);

		// Same course as above: t1 is carried by the offer, t2 and s1 are held by A until the proof, then forwarded
		l_b.start();
		l_a.start();
		l_c.start();
		l_a.start();
		l_b.start();
		l_c.start();
		l_a.start();
		l_b.start();
		l_a.start();
		l_b.start();
		l_b.start();
		CHECK(g_recorder.contains("r:text:t1"));
		CHECK(g_recorder.contains("r:text:s1"));
		CHECK(g_recorder.contains("r:text:t2"));
		CHECK(l_a.statistics().m_forwarded == 2);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
		REQUIRE(l_c.disconnect());
	}

	TEST_CASE("an unknown type is refused before any agent is built") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B", std::vector<std::string>{});  // B accepts no type
		l_a.register_agent_type<Stranger>("Stranger");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Stranger>("s", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();
		l_b.start();
		l_a.start();
		CHECK(g_recorder.contains("s:move:ok"));
		CHECK(g_recorder.contains("A:failure:unknown agent type"));
		CHECK(l_a.agents_count() == 1);
		CHECK(l_b.agents_count() == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("parallel mode: several agents move in the same turn") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A", Mode::Parallel);
		TestEnvironment l_b("B", Mode::Parallel);
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		constexpr int l_count = 8;
		for (int i = 0; i < l_count; i++) {
			l_a.add<Hopper>("h" + std::to_string(i), l_b.get_id());
		}
		l_b.start();
		l_a.start();  // setup
		l_a.start();  // every hopper asks to move, from the pool threads
		CHECK(g_recorder.count_of("h0:move:ok") == 1);
		l_b.start();  // offers accepted
		l_a.start();  // commits: the hoppers stay here until B proves their start
		l_b.start();  // inserted, setup; proofs sent
		CHECK(l_b.agents_count() == l_count);
		l_a.start();  // proofs: the hoppers leave
		CHECK(l_a.agents_count() == 0);
		l_b.start();  // running at B
		for (int i = 0; i < l_count; i++) {
			CHECK(g_recorder.count_of("h" + std::to_string(i) + ":running@B") == 1);
		}
		CHECK(l_a.statistics().m_migrations_completed == l_count);
		CHECK(l_b.statistics().m_migrations_completed == l_count);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("disconnecting during a move restores the agent") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		REQUIRE(l_a.disconnect());  // transit abandoned
		CHECK(g_recorder.contains("A:failure:not connected"));
		l_a.start();
		CHECK(g_recorder.contains("h:running@A"));
		CHECK(l_a.agents_count() == 1);
		l_b.start();  // offer applied (accept sent to a departed environment), then A's offline presence
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("stopping the origin during a move: the agent stays at the origin") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer; then A runs no more turn, as a stopped environment
		CHECK(l_a.agents_count() == 1);  // in transit, still in the collection of the origin
		CHECK(l_b.agents_count() == 0);
		REQUIRE(l_a.disconnect());  // the transit is abandoned: the agent is restored where it is
		CHECK(l_a.agents_count() == 1);
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("stopping the destination after its acceptance: it releases the agent, which comes back to its origin") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept
		l_b.stop();
		l_b.start();  // ends on the stop: the copy waiting for its confirmation is released, and counted
		CHECK(l_b.statistics().m_migrations_failed == 1);
		l_a.start();  // accept, then release: the agent runs here again
		CHECK(l_a.agents_count() == 1);
		CHECK(l_a.statistics().m_migrations_completed == 0);
		CHECK(l_a.statistics().m_migrations_failed == 1);
		CHECK(l_b.agents_count() == 0);
		REQUIRE(l_b.disconnect());
		REQUIRE(l_a.disconnect());
	}

	TEST_CASE("stopping the destination once the confirmation is in: the agent arrives") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept
		l_a.start();  // commit
		l_b.stop();
		l_b.start();  // ends on the stop, the confirmation applied first
		CHECK(l_b.agents_count() == 1);
		CHECK(l_b.statistics().m_migrations_completed == 1);
		CHECK(l_b.statistics().m_migrations_failed == 0);
		REQUIRE(l_b.disconnect());
		REQUIRE(l_a.disconnect());
	}

	TEST_CASE("a confirmation lost once is sent again: the agent arrives, one success on each side") {
		g_recorder.clear();
		auto l_commits = std::make_shared<std::atomic<int>>(0);
		cam::transport::LoopbackOptions l_options;
		l_options.m_drop_if = [l_commits](const cam::transport::Envelope& p_envelope) {
			return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommit) && ++*l_commits == 1;
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A", 5000ms, 15000ms, 0ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept
		l_a.start();  // commit (dropped): the agent stays here, in transit
		CHECK(l_a.agents_count() == 1);
		l_b.start();  // nothing came
		CHECK(l_b.agents_count() == 0);
		l_a.start();  // no proof yet: commit sent again
		// The gap the lost commit left in its flow is waited for (two turns), then the commit sent again is applied:
		// inserted, proof sent
		for (int i = 0; i < 3; i++) {
			l_b.start();
		}
		l_a.start();  // proof: the agent leaves
		CHECK(l_a.agents_count() == 0);
		CHECK(l_b.agents_count() == 1);
		CHECK(g_recorder.count_of("h:setup@B") == 1);
		CHECK(l_a.statistics().m_migrations_completed == 1);
		CHECK(l_b.statistics().m_migrations_completed == 1);
		CHECK(l_a.statistics().m_migrations_failed == 0);
		CHECK(l_b.statistics().m_migrations_failed == 0);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a proof lost once: the confirmation sent again is answered again, and the agent starts once") {
		g_recorder.clear();
		auto l_proofs = std::make_shared<std::atomic<int>>(0);
		cam::transport::LoopbackOptions l_options;
		l_options.m_drop_if = [l_proofs](const cam::transport::Envelope& p_envelope) {
			return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommitted) && ++*l_proofs == 1;
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A", 5000ms, 15000ms, 0ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept
		l_a.start();  // commit
		l_b.start();  // commit: inserted, proof sent (dropped)
		CHECK(l_b.agents_count() == 1);
		l_a.start();  // no proof: commit sent again; the agent is still here
		CHECK(l_a.agents_count() == 1);
		l_b.start();  // the same commit: the proof again, nothing started twice
		// The gap the lost proof left in its flow is waited for (two turns), then the proof sent again is applied: the
		// agent leaves
		for (int i = 0; i < 3; i++) {
			l_a.start();
		}
		CHECK(l_a.agents_count() == 0);
		CHECK(l_b.agents_count() == 1);
		CHECK(g_recorder.count_of("h:setup@B") == 1);
		CHECK(l_a.statistics().m_migrations_completed == 1);
		CHECK(l_b.statistics().m_migrations_completed == 1);
		CHECK(l_b.statistics().m_stale_control == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("the destination disconnects after its acceptance: the agent comes back, its messages in order") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<MovingReceiver>("MovingReceiver");
		l_b.register_agent_type<MovingReceiver>("MovingReceiver");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		const cam::AgentId l_receiver = l_a.add<MovingReceiver>("r", l_b.get_id());
		l_a.add<Feeder>("f", l_receiver, "m");
		l_b.start();
		l_a.start();  // r and f inserted, setup
		l_a.start();  // r: move; f: m1 to r, carried by the offer
		l_b.start();  // accept
		l_a.start();  // commit; f: m2 to r, which waits here for the proof
		REQUIRE(l_b.disconnect());  // the copy waiting for its confirmation is released, and the origin told
		l_a.start();  // release: r runs here again, m1 then m2 given back; f: m3 to r
		l_a.start();  // r handles them
		CHECK(l_a.agents_count() == 2);
		CHECK(l_a.statistics().m_migrations_completed == 0);
		CHECK(l_a.statistics().m_migrations_failed == 1);
		const auto l_entries = g_recorder.entries();
		const auto l_position = [&](const std::string& p_entry) {
			return std::find(l_entries.begin(), l_entries.end(), p_entry) - l_entries.begin();
		};
		REQUIRE(g_recorder.contains("r:m1@A"));
		REQUIRE(g_recorder.contains("r:m2@A"));
		REQUIRE(g_recorder.contains("r:m3@A"));
		CHECK(l_position("r:m1@A") < l_position("r:m2@A"));
		CHECK(l_position("r:m2@A") < l_position("r:m3@A"));
		CHECK_FALSE(g_recorder.contains("r:setup@B"));
		REQUIRE(l_a.disconnect());
	}

	TEST_CASE("a confirmation held past the hold of the destination: the agent comes back, and starts nowhere else") {
		g_recorder.clear();
		cam::transport::LoopbackOptions l_options;
		l_options.m_hold_if = [](const cam::transport::Envelope& p_envelope) {
			return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommit);
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B", 5000ms, 100ms)));
		REQUIRE(l_a.connect(l_transport, config("A", 5000ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept, with its hold of 100 ms
		l_a.start();  // commit (held by the transport)
		std::this_thread::sleep_for(110ms);
		l_b.start();  // hold deadline passed: released, and the origin told
		l_a.start();  // release: the agent runs here again
		CHECK(l_a.agents_count() == 1);
		CHECK(l_transport->release_held() >= 1);
		l_b.start();  // the late commit: the release again, nothing started
		l_a.start();
		CHECK(l_b.agents_count() == 0);
		CHECK(l_a.agents_count() == 1);
		CHECK_FALSE(g_recorder.contains("h:setup@B"));
		CHECK(g_recorder.contains("h:running@A"));
		CHECK(l_a.statistics().m_migrations_failed == 1);
		CHECK(l_b.statistics().m_migrations_failed == 1);
		CHECK(l_a.statistics().m_migrations_completed == 0);
		CHECK(l_b.statistics().m_migrations_completed == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a destination silent after its acceptance: the agent leaves without the proof, counted apart") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B", 5000ms, 100ms)));
		REQUIRE(l_a.connect(l_transport, config("A", 50ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept, with its hold of 100 ms; then B runs no more turn, as a crashed environment
		l_a.start();  // commit: the agent stays here, in transit
		CHECK(l_a.agents_count() == 1);
		std::this_thread::sleep_for(160ms);
		l_a.start();  // the hold of B and the migration timeout of A passed: the agent leaves without the proof
		CHECK(l_a.agents_count() == 0);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 1);
		CHECK(l_a.statistics().m_migrations_completed == 0);
		CHECK(l_a.statistics().m_migrations_failed == 0);
		CHECK(g_recorder.contains("A:failure:timeout"));
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("the origin disconnects while it waits for the proof: the agent leaves, and runs in one place only") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept
		l_a.start();  // commit: the agent stays here, in transit
		REQUIRE(l_a.disconnect());  // B may have started it: it leaves, never to run in two places
		CHECK(g_recorder.contains("A:failure:not connected"));
		l_a.start();
		CHECK(l_a.agents_count() == 0);
		CHECK_FALSE(g_recorder.contains("h:running@A"));
		l_b.start();  // commit: inserted
		l_b.start();
		CHECK(l_b.agents_count() == 1);
		CHECK(g_recorder.count_of("h:running@B") == 1);
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("the agent comes back from its destination before the proof: its offer is the proof, one copy") {
		g_recorder.clear();
		auto l_proofs = std::make_shared<std::atomic<int>>(0);
		cam::transport::LoopbackOptions l_options;
		l_options.m_drop_if = [l_proofs](const cam::transport::Envelope& p_envelope) {
			return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommitted) && ++*l_proofs == 1;
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Traveler>("Traveler");
		l_b.register_agent_type<Traveler>("Traveler");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		const cam::AgentId l_id = l_a.add<Traveler>("t", l_a.get_id(), l_b.get_id());
		l_b.start();
		l_a.start();  // inserted, setup
		l_a.start();  // counter 1: move to B
		l_b.start();  // accept
		l_a.start();  // commit
		l_b.start();  // commit: inserted, setup; its proof is lost
		l_b.start();  // counter 2: move home, before A heard the proof
		CHECK(l_a.agents_count() == 1);
		l_a.start();  // the offer of B proves the first move: the agent leaves, then comes back; accept
		l_b.start();  // accept: commit
		l_a.start();  // commit: inserted, setup; proof
		l_b.start();  // proof
		CHECK(l_a.agents_count() == 1);
		CHECK(l_b.agents_count() == 0);
		CHECK(l_a.get_agent_name(l_id) == "t");
		CHECK(g_recorder.count_of("t:setup@A counter=2") == 1);
		CHECK(l_a.statistics().m_migrations_completed == 2);
		CHECK(l_b.statistics().m_migrations_completed == 2);
		CHECK(l_a.statistics().m_migrations_failed == 0);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("an origin of version 1.2: the destination announces no hold and proves nothing, as in 1.2") {
		g_recorder.clear();
		auto l_holds = std::make_shared<std::atomic<int>>(0);
		auto l_proofs = std::make_shared<std::atomic<int>>(0);
		cam::transport::LoopbackOptions l_options;
		l_options.m_rewrite = [l_holds, l_proofs](cam::transport::Envelope& p_envelope) {
			if (is_kind(p_envelope, cam::transport::EnvelopeKind::AgentOffer)) {
				p_envelope.m_version_minor = 2;
			}
			const auto* l_control = std::get_if<cam::transport::AgentControl>(&p_envelope.m_payload);
			if (l_control && l_control->m_hold_ms != 0) {
				++*l_holds;
			}
			if (is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommitted)) {
				++*l_proofs;
			}
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer, as 1.2
		l_b.start();  // accept, without a hold
		l_a.start();  // commit: the agent leaves at the acceptance
		CHECK(l_a.agents_count() == 0);
		CHECK(l_a.statistics().m_migrations_completed == 1);
		l_b.start();  // commit: inserted
		l_a.start();
		CHECK(l_b.agents_count() == 1);
		CHECK(l_b.statistics().m_migrations_completed == 1);
		CHECK(*l_holds == 0);
		CHECK(*l_proofs == 0);
		CHECK(l_a.statistics().m_stale_control == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("a destination of version 1.2: an acceptance without a hold lets the agent go at once, as in 1.2") {
		g_recorder.clear();
		cam::transport::LoopbackOptions l_options;
		l_options.m_rewrite = [](cam::transport::Envelope& p_envelope) {
			if (is_kind(p_envelope, cam::transport::EnvelopeKind::AgentAccept)) {
				p_envelope.m_version_minor = 2;
				std::get<cam::transport::AgentControl>(p_envelope.m_payload).m_hold_ms = 0;
			}
		};
		// A destination of 1.2 never proves the start
		l_options.m_drop_if = [](const cam::transport::Envelope& p_envelope) {
			return is_kind(p_envelope, cam::transport::EnvelopeKind::AgentCommitted);
		};
		auto l_transport = open_loopback(l_options);
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B")));
		REQUIRE(l_a.connect(l_transport, config("A")));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept, as 1.2
		l_a.start();  // commit: the agent leaves at the acceptance, counted then
		CHECK(l_a.agents_count() == 0);
		CHECK(l_a.statistics().m_migrations_completed == 1);
		l_b.start();  // commit: inserted
		CHECK(l_b.agents_count() == 1);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 0);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}

	TEST_CASE("the origin waits for the proof as long as its destination announced, not its own hold") {
		g_recorder.clear();
		auto l_transport = open_loopback();
		TestEnvironment l_a("A");
		TestEnvironment l_b("B");
		l_a.register_agent_type<Hopper>("Hopper");
		l_b.register_agent_type<Hopper>("Hopper");
		REQUIRE(l_b.connect(l_transport, config("B", 5000ms, 400ms)));
		REQUIRE(l_a.connect(l_transport, config("A", 50ms, 100ms)));
		l_a.add<Hopper>("h", l_b.get_id());
		l_b.start();
		l_a.start();
		l_a.start();  // offer
		l_b.start();  // accept, with its hold of 400 ms; then B runs no more turn
		l_a.start();  // commit: deadline in 400 + 50 ms, not 100 + 50 ms
		std::this_thread::sleep_for(200ms);
		l_a.start();
		CHECK(l_a.agents_count() == 1);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 0);
		std::this_thread::sleep_for(300ms);
		l_a.start();
		CHECK(l_a.agents_count() == 0);
		CHECK(l_a.statistics().m_migrations_unconfirmed == 1);
		REQUIRE(l_a.disconnect());
		REQUIRE(l_b.disconnect());
	}
}
