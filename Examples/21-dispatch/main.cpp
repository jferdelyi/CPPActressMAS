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

// Orders in words, and a simulation that goes on. The dispatcher sends a line of text to each courier; a courier splits
// it into an action and its parameters, does it, and answers in the conversation of the order. After five turns the
// program takes the floor: it looks at who is there, writes to one courier drawn at random, and lets the turns go on.

#include <optional>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [courier]
	class Courier final : public cam::Agent {
		public:
			explicit Courier(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				cam::print(format(p_message));  // "[dispatcher -> ann]: carry parcel-7 harbour"
				const auto [l_action, l_words] = p_message->parse();
				if (l_action == "carry" && l_words.size() == 2) {
					// The same conversation: the dispatcher knows which order this is about
					send(p_message->sender(), l_words[0] + " is at the " + l_words[1],
						 {.m_conversation_id = p_message->conversation_id()});
				} else if (l_action == "note") {
					// The rest of the line, as one text
					cam::print(name(), " notes: ", p_message->parse_rest().second);
				} else {
					cam::print(name(), " does not know how to ", l_action);
				}
			}
	};
	//! [courier]

	//! [dispatcher]
	class Dispatcher final : public cam::Agent {
		public:
			explicit Dispatcher(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				send_by_name("ann", "carry parcel-7 harbour", {.m_conversation_id = "order 1"});
				send_by_name("ben", "carry parcel-8 station", {.m_conversation_id = "order 2"});
				send_by_name("ben", "fly", {.m_conversation_id = "order 3"});
			}

			void action(const cam::MessagePointer& p_message) override {
				cam::print(p_message->conversation_id(), ": ", p_message->as_text());
			}
	};
	//! [dispatcher]

}  // namespace

int main() {
	//! [go on]
	cam::Environment l_environment({.m_turns = 5, .m_mode = cam::Mode::Sequential, .m_seed = 3});
	const cam::AgentId l_dispatcher = l_environment.add<Dispatcher>("dispatcher");
	l_environment.add<Courier>("ann");
	l_environment.add<Courier>("ben");
	l_environment.start();  // returns after five turns: the agents are still there

	cam::print("-- ", l_environment.agents_count(), " agents, seed ", l_environment.seed());
	// Any agent may be drawn: again, until it is a courier
	std::optional<cam::AgentId> l_drawn = l_environment.random_agent();
	while (l_drawn == l_dispatcher) {
		l_drawn = l_environment.random_agent();
	}
	if (l_drawn) {
		cam::print("-- a note for ", l_environment.agent_name(*l_drawn).value_or("nobody"));
		(void) l_environment.send(l_dispatcher, *l_drawn, "note the bridge is closed");
	}
	l_environment.continue_simulation(2);  // two turns more
	//! [go on]
	return 0;
}
