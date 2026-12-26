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

// How to call the functions of an agent (Agent.h) that no example shows: each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	// What the agents below found or received; one thread, the environments are sequential
	std::vector<std::string> g_notes;

	//! [after]
	// Lights a fuse in its first turn, and hears it three turns later
	class Gunner final : public cam::Agent {
		public:
			explicit Gunner(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				after(3, [this] {
					g_notes.push_back("bang at turn " + std::to_string(turn()));
					stop();
				});
			}
	};
	//! [after]

	//! [others]
	// Looks for the others: an agent is found by its name, by a part of it, or among all
	class Teacher final : public cam::Agent {
		public:
			explicit Teacher(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				g_notes.push_back("agents: " + std::to_string(agents_count()));

				const std::optional<cam::AgentId> l_ada =
					get_first_agent_by_name("pupil-ada");  // nothing if nobody has it
				g_notes.push_back(l_ada ? "ada is here" : "ada is away");
				g_notes.push_back("called ada: " + std::to_string(get_agents_by_name("pupil-ada").size()));

				for (const cam::AgentId& l_id: get_filtered_agents("pupil-")) {  // every name that holds "pupil-"
					g_notes.push_back(get_agent_name(l_id).value_or("gone"));
				}
				for (const cam::AgentId& l_id: all_agents()) {
					if (l_id != get_id()) {  // all_agents() gives this agent too
						send(l_id, "sit down");
					}
				}
				stop();
			}
	};
	//! [others]

	class Pupil final : public cam::Agent {
		public:
			explicit Pupil(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				g_notes.push_back(get_name() + ": " + p_message->as_text());
				stop();
			}
	};

	//! [many]
	// The same message to a chosen few, by id
	class Captain final : public cam::Agent {
		public:
			explicit Captain(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				const cam::transport::Result<void> l_sent = send_to_many(get_filtered_agents("sailor"), "all hands");
				if (!l_sent) {  // the first receiver that could not be reached; the others got it
					g_notes.push_back(l_sent.error().m_message);
				}
				stop();
			}
	};
	//! [many]

	//! [format]
	// Writes a message with the names of both sides, for a log
	class Sailor final : public cam::Agent {
		public:
			explicit Sailor(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				g_notes.push_back(format(p_message));  // [captain -> sailor-1]: all hands
				stop();
			}
	};
	//! [format]

	//! [environment]
	// Reads and writes the data its environment shares between the agents
	class Counter final : public cam::Agent {
		public:
			explicit Counter(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				const int l_count = get_environment()->get_global_data("count").value_or(0).get<int>();
				get_environment()->set_global_data("count", l_count + 1);
			}
	};
	//! [environment]

	class Lamp final : public cam::Agent {
		public:
			explicit Lamp(const std::string& p_name) : Agent(p_name) {}

			void default_action() override { (*m_observables)["light"] = "on"; }
	};

} // namespace

TEST_CASE("an agent finds the others") {
	g_notes.clear();
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<Teacher>("teacher");
	l_environment.add<Pupil>("pupil-ada");
	l_environment.add<Pupil>("pupil-bob");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"agents: 3", "ada is here", "called ada: 1", "pupil-ada", "pupil-bob",
											  "pupil-ada: sit down", "pupil-bob: sit down"});
}

TEST_CASE("an agent writes to several others, and logs with their names") {
	g_notes.clear();
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<Captain>("captain");
	l_environment.add<Sailor>("sailor-1");
	l_environment.add<Sailor>("sailor-2");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"[captain -> sailor-1]: all hands", "[captain -> sailor-2]: all hands"});
}

TEST_CASE("an agent reaches the data of its environment") {
	cam::Environment l_environment({.m_turns = 4, .m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<Counter>("a");
	l_environment.add<Counter>("b");
	l_environment.start();
	CHECK(l_environment.get_global_data("count") == 6);  // a turn of setup, then three turns of both
}

TEST_CASE("a program that keeps its agent reads its state") {
	//! [state]
	const auto l_lamp = std::make_shared<Lamp>("lamp");
	CHECK_FALSE(l_lamp->is_setup());

	cam::Environment l_environment({.m_turns = 2, .m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add(l_lamp);
	l_environment.start();
	CHECK(l_lamp->is_setup());
	CHECK_FALSE(l_lamp->is_using_observables());  // it shows its own, it does not look at those of the others
	CHECK(l_lamp->get_observables()->at("light") == "on");
	CHECK_FALSE(l_lamp->is_in_transit());  // true from move() to the answer of the destination

	l_lamp->stop();
	CHECK(l_lamp->is_dead());
	//! [state]
}

TEST_CASE("something later") {
	g_notes.clear();
	cam::Environment l_environment({.m_mode = cam::EnvironmentMasMode::Sequential});
	l_environment.add<Gunner>("gunner");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"bang at turn 3"});
}
