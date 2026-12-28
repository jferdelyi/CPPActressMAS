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

// The world outside asks the system: the environment says what it answers, and how. It gives the average temperature of
// its rooms itself, and lets an agent, the valve, take its time to answer another request, without showing it. Its agents
// are private, but for the one it opens: the hall. First the program that runs the agents asks, then a client, as another
// program would.

#include <chrono>
#include <iostream>
#include <string>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

namespace {

	using namespace std::chrono_literals;

	// What a room shows
	struct Temperature {
			double m_degrees = 0;
	};

	// Shows its temperature, and tells it to an agent that asks
	class Room final : public cam::Agent {
		private:
			Temperature m_temperature;

		public:
			Room(const std::string& p_name, const double p_degrees) : Agent(p_name), m_temperature{p_degrees} {}

			void setup() override { show(m_temperature); }

			void action(const cam::MessagePointer& p_message) override {
				send(p_message->sender(), cam::json(m_temperature.m_degrees));
			}
	};

	//! [valve]
	// Told to open, it asks the boiler room first, then answers whoever told it. It says nothing to any other order
	class Valve final : public cam::Agent {
		public:
			explicit Valve(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				if (p_message->as_text() != "open") {
					return;
				}
				const auto l_boiler = agent_by_name("boiler");
				if (!l_boiler) {
					return;
				}
				const cam::AgentId l_asker = p_message->sender();
				ask(*l_boiler, "how warm?", 5, [this, l_asker](const Replies& p_replies) {
					const bool l_safe = !p_replies.empty() && p_replies.front()->as_json().get<double>() < 80;
					send(l_asker, l_safe ? "open" : "too hot to open");
				});
			}
	};
	//! [valve]

	// What became of a question: the reply, or why there is none
	std::string outcome(const cam::Result<cam::MessagePointer>& p_result) {
		if (p_result) {
			return p_result.value()->to_string();
		}
		switch (p_result.error().m_code) {
			case cam::ErrorCode::Timeout: return "no reply in time";
			case cam::ErrorCode::UnknownDestination: return "the system does not answer that";
			default: return "error: " + p_result.error().m_message;
		}
	}

}  // namespace

int main() {
	const cam::NetworkConfig l_network = {.m_namespace = "example-ask"};  // this machine only
	cam::Environment l_building(
		{.m_network = l_network, .m_endpoint = {.m_name = "building"}, .m_stop_if_empty = false});
	l_building.add<Room>("boiler", 61.0);
	const cam::AgentId l_hall = l_building.add<Room>("hall", 19.0);
	l_building.add<Room>("office", 22.0);
	l_building.add<Valve>("valve");

	//! [answer]
	// All that the outside may ask. The first is answered here, between two turns, from what the agents show
	l_building.answer("temperature", [&l_building](const cam::Message&) {
		double l_sum = 0;
		int l_rooms = 0;
		for (const auto& l_seen: l_building.look<Temperature>()) {
			l_sum += l_seen.m_view.m_degrees;
			++l_rooms;
		}
		return cam::json{{"rooms", l_rooms}, {"average", l_rooms > 0 ? l_sum / l_rooms : 0}};
	});
	l_building.answer_by("valve order", "valve");  // the second by an agent, whose name stays here
	//! [answer]
	//! [public]
	// Every agent is private: this one alone is opened, and the outside asks it by its name
	if (!l_building.make_public(l_hall)) {
		std::cout << "no hall" << std::endl;
		return 1;
	}
	//! [public]

	const cam::Run l_simulation = l_building.start_in_background();  // stopped and awaited at the end of main

	//! [ask]
	// The program that runs the agents asks; each question waits for its reply, at most for its deadline
	cam::FutureReply l_opened = l_building.ask("valve order", "open", 5s);
	std::cout << "valve order, open: " << outcome(l_opened.get()) << std::endl;
	//! [ask]
	std::cout << "valve order, sing: " << outcome(l_building.ask("valve order", "sing", 200ms).get()) << std::endl;

	//! [client]
	// Another program asks: it names the system and the request
	const cam::Client l_visitor(l_network);
	if (!l_visitor.wait_for_environment("building", 5s)) {
		std::cout << "no building" << std::endl;
		return 1;
	}
	std::cout << "temperature: " << outcome(l_visitor.ask("building", "temperature", {}, 5s).get()) << std::endl;
	//! [client]
	// The valve is there, and nobody outside reaches it by its name; the hall is public
	std::cout << "valve: " << outcome(l_visitor.ask("building", "valve", "open", 5s).get()) << std::endl;
	std::cout << "hall: " << outcome(l_visitor.ask("building", "hall", "how warm?", 5s).get()) << std::endl;

	return 0;
}
