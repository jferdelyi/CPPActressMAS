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

// The world outside asks, an agent answers. The main thread asks the sensor for its reading and waits for the reply;
// the sensor answers its sender as it answers anyone. A question it does not understand ends at its deadline, and a
// name nobody has is told at once. The environment runs on its own thread, kept alive without a turn limit, and the
// main thread ends it.

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include <CPPActressMAS/Environment.h>

namespace {

	using namespace std::chrono_literals;

	// Answers "reading?" with its temperature; any other question gets no answer
	class Sensor final : public cam::Agent {
		public:
			explicit Sensor(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				if (p_message->as_text() == "reading?") {
					send(p_message->get_sender(), "21.5 degrees");
				}
			}
	};

	// What became of a question: the reply, or why there is none
	std::string outcome(const cam::transport::Result<cam::MessagePointer>& p_result) {
		if (p_result) {
			return "reply \"" + p_result.value()->as_text() + "\"";
		}
		if (p_result.error().m_code == cam::transport::ErrorCode::Timeout) {
			return "no reply in time";
		}
		if (p_result.error().m_code == cam::transport::ErrorCode::UnknownDestination) {
			return "nobody of that name";
		}
		return "error: " + p_result.error().m_message;
	}

} // namespace

int main() {
	cam::Environment l_environment({.m_stop_if_empty = false});  // runs until stop(), even with no agent
	l_environment.add<Sensor>("sensor");
	std::thread l_simulation(&cam::Environment::start, &l_environment);

	//! [ask]
	// Each question waits for its reply, at most for its deadline
	auto l_reading = l_environment.ask_by_name("sensor", std::string("reading?"), 2s);
	std::cout << "reading? " << outcome(l_reading.get()) << std::endl;
	//! [ask]
	std::cout << "colour? " << outcome(l_environment.ask_by_name("sensor", std::string("colour?"), 200ms).get())
			  << std::endl;
	std::cout << "reading? to a sensor that is not there: "
			  << outcome(l_environment.ask_by_name("thermometer", std::string("reading?"), 2s).get()) << std::endl;

	l_environment.stop();
	l_simulation.join();
	return 0;
}
