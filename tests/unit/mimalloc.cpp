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

// A program linked to CPPActressMAS_mimalloc (option CAM_MIMALLOC, allocator/): the memory it takes and the memory the
// core takes for it are in mimalloc, and a run where agents are born, write and stop gives what it gives without it.

#include <doctest/doctest.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include <mimalloc.h>

#include <CPPActressMAS/Environment.h>

namespace {

	std::atomic<int> s_born{0};
	std::atomic<int> s_received{0};
	std::atomic<int> s_destroyed{0};

	// Writes to the agent that made it, then stops.
	struct Child final : cam::Agent {
		Child(const std::string& p_name, const cam::AgentId& p_parent) : Agent(p_name), m_parent(p_parent) {}
		~Child() override { ++s_destroyed; }
		void setup() override {
			++s_born;
			send(m_parent, std::string(200, 'x'));
			stop();
		}

	private:
		cam::AgentId m_parent;
	};

	// Adds ten children at each of its first turns, and counts what they write.
	struct Parent final : cam::Agent {
		explicit Parent(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			s_received += p_message->as_text().size() == 200 ? 1 : 0;
		}
		void default_action() override { add_children(); }
		void setup() override { add_children(); }

	private:
		int m_rounds = 0;

		void add_children() {
			if (m_rounds == 20) {
				return;
			}
			++m_rounds;
			for (int i = 0; i < 10; ++i) {
				environment()->add<Child>("child", id());
			}
		}
	};

} // namespace

TEST_CASE("mimalloc: the memory of the program and of the core comes from it") {
	const auto l_number = std::make_unique<int>(3);
	CHECK(mi_any_heap_contains(l_number.get()));
	cam::Environment l_environment({.m_turns = 1});
	l_environment.add<Parent>("parent");
	// Taken inside the core, a library of its own when it is shared
	const std::vector<cam::AgentId> l_ids = l_environment.all_agents();
	REQUIRE(l_ids.size() == 1);
	CHECK(mi_any_heap_contains(l_ids.data()));
	// What is not in it is seen as such
	const int l_local = 0;
	CHECK_FALSE(mi_any_heap_contains(&l_local));
}

TEST_CASE("mimalloc: agents born, written to and stopped by several threads, as without it") {
	{
		cam::Environment l_environment({.m_turns = 60});
		for (int i = 0; i < 50; ++i) {
			l_environment.add<Parent>("parent");
		}
		l_environment.start();
		CHECK(l_environment.agents_count() == 50);
	}
	CHECK(s_born == 50 * 20 * 10);
	CHECK(s_received == 50 * 20 * 10);
	CHECK(s_destroyed == 50 * 20 * 10);
}
