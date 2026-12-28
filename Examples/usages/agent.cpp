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

#include <map>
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

				const std::optional<cam::AgentId> l_ada = agent_by_name("pupil-ada");  // nothing if nobody has it
				g_notes.push_back(l_ada ? "ada is here" : "ada is away");
				g_notes.push_back("called ada: " + std::to_string(agents_by_name("pupil-ada").size()));

				for (const cam::AgentId& l_id: agents_by_fragment("pupil-")) {  // every name that holds "pupil-"
					g_notes.push_back(agent_name(l_id).value_or("gone"));
				}
				for (const cam::AgentId& l_id: all_agents()) {
					if (l_id != id()) {  // all_agents() gives this agent too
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
				g_notes.push_back(name() + ": " + p_message->as_text());
				stop();
			}
	};

	//! [many]
	// The same message to a chosen few, by id
	class Captain final : public cam::Agent {
		public:
			explicit Captain(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				const cam::Result<void> l_sent = send(agents_by_fragment("sailor"), "all hands");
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

	//! [shared]
	// How many times its agents worked: any type of the program
	struct Work {
			int m_times = 0;
	};

	// Reads and changes a value that its environment shares with every agent
	class Worker final : public cam::Agent {
		public:
			explicit Worker(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				if (shared<Work>().m_times < 5) {
					change<Work>([](Work& p_work) { p_work.m_times++; });
				}
			}
	};
	//! [shared]

	//! [environment]
	// Brings another agent into its environment
	class Parent final : public cam::Agent {
		public:
			explicit Parent(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				environment()->add<Worker>("child of " + name());
				stop();
			}
	};
	//! [environment]

	//! [relations]
	// Agents tied by relations, not by a place: who knows whom, shared by all of them, and what each one shows
	struct Friends {
			std::map<std::string, std::vector<cam::AgentId>> m_of;
	};
	struct Mood {
			std::string m_word;
	};
	class Person final : public cam::Agent {
		private:
			std::string m_mood;

		public:
			Person(const std::string& p_name, std::string p_mood) : Agent(p_name), m_mood(std::move(p_mood)) {}

			void setup() override { show(Mood{m_mood}); }

			void default_action() override {
				for (const cam::AgentId& l_id: shared<Friends>().m_of.at(name())) {
					const Mood* const l_mood = look<Mood>(l_id);  // null for an agent that is gone, or shows none
					g_notes.push_back(name() + " sees " + (l_mood ? l_mood->m_word : "nobody"));
				}
			}
	};
	//! [relations]

	//! [look]
	// What a stall sells
	struct Price {
			int m_euros;
	};
	class Stall final : public cam::Agent {
		public:
			explicit Stall(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				if (turn() == 4) {
					stop();
					return;
				}
				show(Price{10 - turn()});
			}
	};

	// Compares all the prices at each turn, changed or not
	class Buyer final : public cam::Agent {
		public:
			explicit Buyer(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {
				const cam::Look<Price> l_prices = look<Price>();
				if (l_prices.empty()) {
					g_notes.push_back("no stall");
					return;
				}
				int l_total = 0;
				for (const auto& l_seen: l_prices) {  // l_seen.m_id and l_seen.m_name say whose price it is
					l_total += l_seen.m_view.m_euros;
				}
				g_notes.push_back("all of it for " + std::to_string(l_total));
			}
	};
	//! [look]

	//! [watch]
	// Follows the price of one stall, until it is low enough
	class Follower final : public cam::Agent {
		private:
			cam::AgentId m_stall;

		public:
			Follower(const std::string& p_name, const cam::AgentId& p_stall) : Agent(p_name), m_stall(p_stall) {}

			void setup() override {
				watch<Price>(m_stall, [this](const cam::Change<Price>& p_price) {
					if (!p_price.m_view) {
						g_notes.push_back(p_price.m_name + " is closed");
					} else if (p_price.m_view->m_euros <= 8) {
						g_notes.push_back("bought from " + p_price.m_name);
						unwatch<Price>();  // told no more, not even that the stall closes
					}
				});
			}
	};
	//! [watch]

	class Lamp final : public cam::Agent {
		public:
			explicit Lamp(const std::string& p_name) : Agent(p_name) {}

			void default_action() override {}
	};

} // namespace

TEST_CASE("an agent finds the others") {
	g_notes.clear();
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::Mode::Sequential});
	l_environment.add<Teacher>("teacher");
	l_environment.add<Pupil>("pupil-ada");
	l_environment.add<Pupil>("pupil-bob");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"agents: 3", "ada is here", "called ada: 1", "pupil-ada", "pupil-bob",
											  "pupil-ada: sit down", "pupil-bob: sit down"});
}

TEST_CASE("an agent writes to several others, and logs with their names") {
	g_notes.clear();
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::Mode::Sequential});
	l_environment.add<Captain>("captain");
	l_environment.add<Sailor>("sailor-1");
	l_environment.add<Sailor>("sailor-2");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"[captain -> sailor-1]: all hands", "[captain -> sailor-2]: all hands"});
}

TEST_CASE("an agent reaches its environment, and what it shares") {
	cam::Environment l_environment({.m_turns = 4, .m_mode = cam::Mode::Sequential});
	l_environment.share(Work{});
	l_environment.add<Worker>("a");
	l_environment.add<Parent>("b");
	l_environment.start();
	CHECK(l_environment.agents_count() == 2);
	CHECK(l_environment.shared<Work>().m_times == 5);
}

TEST_CASE("agents tied by relations") {
	g_notes.clear();
	cam::Environment l_environment({.m_turns = 2, .m_mode = cam::Mode::Sequential});
	const cam::AgentId l_ada = l_environment.add<Person>("ada", "glad");
	const cam::AgentId l_bob = l_environment.add<Person>("bob", "tired");
	l_environment.add<Person>("eve", "bored");
	l_environment.share(Friends{{{"ada", {l_bob}}, {"bob", {}}, {"eve", {l_ada, cam::AgentId::generate()}}}});
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"ada sees tired", "eve sees glad", "eve sees nobody"});
}

TEST_CASE("an agent looks at all the others that show something, or follows one of them") {
	g_notes.clear();
	cam::Environment l_environment({.m_turns = 5, .m_mode = cam::Mode::Sequential});
	const cam::AgentId l_stall = l_environment.add<Stall>("stall-1");
	l_environment.add<Stall>("stall-2");
	l_environment.add<Follower>("follower", l_stall);
	l_environment.add<Buyer>("buyer");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"all of it for 18", "bought from stall-1", "all of it for 16",
											  "all of it for 14", "no stall"});
}

TEST_CASE("a program that keeps its agent reads its state") {
	//! [state]
	const auto l_lamp = std::make_shared<Lamp>("lamp");
	CHECK_FALSE(l_lamp->is_setup());

	cam::Environment l_environment({.m_turns = 2, .m_mode = cam::Mode::Sequential});
	l_environment.add(l_lamp);
	l_environment.start();
	CHECK(l_lamp->is_setup());
	CHECK_FALSE(l_lamp->is_in_transit());  // true from move() to the answer of the destination

	l_lamp->stop();
	CHECK(l_lamp->is_dead());
	//! [state]
}

TEST_CASE("something later") {
	g_notes.clear();
	cam::Environment l_environment({.m_mode = cam::Mode::Sequential});
	l_environment.add<Gunner>("gunner");
	l_environment.start();
	CHECK(g_notes == std::vector<std::string>{"bang at turn 3"});
}
