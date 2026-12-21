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

// C++ feature example (no C# original): a service that asks the agents of its environment from its own thread and
// waits for their replies (Environment::ask_by_name), as a web service built on ActressMAS needs. The agents answer
// their sender as they answer anyone. The environment keeps running even with no agent (m_stop_if_empty false), and
// the service ends it with stop().

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include <CPPActressMAS/Environment.h>

namespace {

	using namespace std::chrono_literals;

	// Answers "reading?" with its temperature; any other question gets no answer.
	class Sensor final : public cam::Agent {
		private:
			double m_celsius;

		public:
			Sensor(const std::string& p_name, const double p_celsius) : Agent(p_name), m_celsius(p_celsius) {}

			void action(const cam::MessagePointer& p_message) override {
				if (p_message->as_text() == "reading?") {
					send(p_message->get_sender(), json{{"sensor", get_name()}, {"celsius", m_celsius}});
				}
			}
	};

} // namespace

int main() {
	cam::Environment l_environment(
		{.m_turns = 0, .m_mode = cam::EnvironmentMasMode::Parallel, .m_stop_if_empty = false});
	for (int i = 1; i <= 3; i++) {
		l_environment.add<Sensor>("sensor-" + std::to_string(i), 19.5 + i);
	}
	std::thread l_simulation(&cam::Environment::start, &l_environment);

	// The service: each request waits for its reply, at most 2 s
	int l_replies = 0;
	for (int i = 1; i <= 3; i++) {
		auto l_reply = l_environment.ask_by_name("sensor-" + std::to_string(i), std::string("reading?"), 2s);
		if (const auto l_result = l_reply.get(); l_result) {
			std::cout << l_result.value()->as_json().dump() << std::endl;
			++l_replies;
		}
	}
	// A question the sensors do not understand: no reply, the request ends at its deadline
	int l_timeouts = 0;
	if (const auto l_result = l_environment.ask_by_name("sensor-1", std::string("colour?"), 200ms).get();
		!l_result && l_result.error().m_code == cam::transport::ErrorCode::Timeout) {
		++l_timeouts;
	}
	// Nobody of that name: said at once
	int l_unknown = 0;
	if (const auto l_result = l_environment.ask_by_name("sensor-9", std::string("reading?"), 2s).get();
		!l_result && l_result.error().m_code == cam::transport::ErrorCode::UnknownDestination) {
		++l_unknown;
	}

	l_environment.stop();
	l_simulation.join();
	std::cout << l_replies << " replies, " << l_timeouts << " timeout, " << l_unknown << " unknown destination"
			  << std::endl;
	return l_replies == 3 && l_timeouts == 1 && l_unknown == 1 ? 0 : 1;
}
