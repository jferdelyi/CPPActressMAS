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

// How to call the functions of an environment (Environment.h) that no example shows: each passage is quoted by the
// reference.

#include <doctest/doctest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	// What the agents below received; one thread, the environments are sequential
	std::vector<std::string> g_notes;

	class Listener final : public cam::Agent {
		public:
			explicit Listener(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				g_notes.push_back(name() + ": " + p_message->to_string());
			}
	};

	struct Lap {
			int m_turns;
	};

	class Runner final : public cam::Agent {
		public:
			int m_turns = 0;

			explicit Runner(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				m_turns++;
				show(Lap{m_turns});
			}
	};

	//! [derived]
	// An environment of one's own: it looks at what its agents show after each turn, and concludes once
	class Race final : public cam::Environment {
		public:
			std::string m_conclusion;

			Race() : Environment({.m_mode = cam::Mode::Sequential}) { add<Runner>("ada"); }

			void turn_finished(int) override {
				for (const auto& l_seen: look<Lap>()) {
					if (l_seen.m_view.m_turns == 3) {
						remove(l_seen.m_id);  // no agent is left: the simulation ends
						return;
					}
				}
			}

			void simulation_finished() override { m_conclusion = "the race is over"; }
	};
	//! [derived]

	//! [get]
	// get() gives the agent itself, to a derived environment only, between two turns; null once it is gone
	class Judge final : public cam::Environment {
		public:
			using Environment::Environment;
			[[nodiscard]] bool has_run(const cam::AgentId& p_id) const {
				const cam::AgentPointer l_agent = get(p_id);
				return l_agent && l_agent->is_setup();
			}
	};
	//! [get]

	cam::EnvironmentConfig sequential(const int p_turns) {
		return {.m_turns = p_turns, .m_mode = cam::Mode::Sequential, .m_seed = 7};
	}

} // namespace

TEST_CASE("the agents, from outside") {
	cam::Environment l_environment(sequential(1));
	//! [find]
	const cam::AgentId l_ada = l_environment.add<Listener>("pupil-ada");
	l_environment.add<Listener>("pupil-bob");
	l_environment.add<Listener>("teacher");

	CHECK(l_environment.all_agents().size() == 3);
	CHECK(l_environment.agents_by_fragment("pupil-").size() == 2);  // every name that holds "pupil-"
	CHECK(l_environment.agents_by_name("teacher").size() == 1);
	CHECK(l_environment.agent_by_name("pupil-ada") == l_ada);
	CHECK_FALSE(l_environment.agent_by_name("nobody"));
	CHECK(l_environment.agent_name(l_ada) == "pupil-ada");
	//! [find]
}

TEST_CASE("an agent at random, the same at each run") {
	//! [random]
	// The same seed draws the same agents; without one, seed() tells the one drawn, to run the same again
	const auto draw = [](const unsigned int p_seed) {
		cam::Environment l_environment({.m_mode = cam::Mode::Sequential, .m_seed = p_seed});
		CHECK(l_environment.seed() == p_seed);
		for (const char* l_name: {"ada", "bob", "eve", "joe"}) {
			l_environment.add<Listener>(l_name);
		}
		std::vector<std::string> l_drawn;
		for (int i = 0; i < 5; i++) {
			const std::optional<cam::AgentId> l_id = l_environment.random_agent();  // nothing when no agent is left
			l_drawn.push_back(l_environment.agent_name(l_id.value()).value());
		}
		return l_drawn;
	};
	CHECK(draw(7) == draw(7));
	//! [random]
}

TEST_CASE("messages from outside the agents") {
	g_notes.clear();
	cam::Environment l_environment(sequential(3));
	l_environment.add<Listener>("pupil-ada");
	l_environment.add<Listener>("pupil-bob");
	//! [outside]
	// The sender is whoever you say: "ext" here, an id no agent has. To get a reply, ask() instead
	const cam::AgentId l_ada = l_environment.agent_by_name("pupil-ada").value();
	(void) l_environment.send("ext", l_ada, "by id");
	(void) l_environment.send_by_name("ext", "pupil-bob", "by name");
	(void) l_environment.send_by_fragment_name("ext", "pupil-", {{"by", "part of a name"}}, {.m_to_all = true});
	(void) l_environment.broadcast("ext", "to all");
	//! [outside]
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"pupil-ada: by id", "pupil-ada: {\"by\":\"part of a name\"}",
											  "pupil-ada: to all", "pupil-bob: by name",
											  "pupil-bob: {\"by\":\"part of a name\"}", "pupil-bob: to all"});
}

TEST_CASE("an agent open to the outside, then closed again") {
	cam::Environment l_environment(sequential(3));
	//! [private]
	const cam::AgentId l_ada = l_environment.add<Listener>("ada");
	REQUIRE(l_environment.make_public(l_ada));  // the outside asks "ada", and writes to its id
	l_environment.make_private(l_ada);   // refused again
	//! [private]
	auto l_reply = l_environment.ask("ada", "anyone?", std::chrono::seconds(1));
	CHECK(l_reply.get().error().m_code == cam::ErrorCode::UnknownDestination);
}

TEST_CASE("bytes from outside the agents") {
	g_notes.clear();
	cam::Environment l_environment(sequential(3));
	const cam::AgentId l_ada = l_environment.add<Listener>("ada");
	//! [bytes]
	// Opaque bytes, read by the agent with as_bytes()
	const std::vector<std::uint8_t> l_frame = {'a', 'b'};
	(void) l_environment.send("ext", l_ada, l_frame);
	(void) l_environment.send_by_name("ext", "ada", l_frame);
	(void) l_environment.broadcast("ext", l_frame);
	//! [bytes]
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"ada: ab", "ada: ab", "ada: ab"});
}

TEST_CASE("a simulation in two parts") {
	//! [continue]
	cam::Environment l_environment({.m_turns = 3, .m_mode = cam::Mode::Sequential});
	const auto l_runner = std::make_shared<Runner>("ada");
	l_environment.add(l_runner);
	l_environment.start();  // the turn of the setup, then two others
	CHECK(l_runner->m_turns == 2);

	// Look at the state, change something, then go on with the same agents
	l_environment.continue_simulation(5);
	CHECK(l_runner->m_turns == 7);
	//! [continue]
}

TEST_CASE("an environment of one's own") {
	Race l_race;
	l_race.start();
	CHECK(l_race.agents_count() == 0);
	CHECK(l_race.m_conclusion == "the race is over");
}

TEST_CASE("an agent itself, for a derived environment") {
	Judge l_judge(sequential(1));
	const cam::AgentId l_id = l_judge.add<Runner>("bob");
	CHECK_FALSE(l_judge.has_run(l_id));
	l_judge.start();
	CHECK(l_judge.has_run(l_id));
}

TEST_CASE("what the agents show, from outside") {
	cam::Environment l_environment(sequential(3));
	l_environment.add<Runner>("ada");
	l_environment.add<Listener>("bob");  // it shows nothing
	l_environment.start();
	//! [look]
	std::vector<std::string> l_laps;
	for (const auto& l_seen: l_environment.look<Lap>()) {  // a view, an id and a name for each
		l_laps.push_back(l_seen.m_name + ": " + std::to_string(l_seen.m_view.m_turns));
	}
	//! [look]
	CHECK(l_laps == std::vector<std::string>{"ada: 2"});
}

TEST_CASE("a value the agents share") {
	cam::Environment l_environment(sequential(1));
	//! [share]
	struct Weather {  // any type of the program
			std::string m_sky;
			int m_wind = 0;
	};
	l_environment.share(Weather{"rain", 12});  // the agents read it with shared<Weather>()
	l_environment.change<Weather>([](Weather& p_weather) { p_weather.m_wind = 0; });
	CHECK(l_environment.shared<Weather>().m_wind == 0);
	//! [share]
}
