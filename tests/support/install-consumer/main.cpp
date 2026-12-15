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

// A program outside the project, built against the installed core (support/check_install.cmake): an agent sends a
// message to itself and stops when it receives it; the exit code says whether it did.

#include <atomic>
#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {
	std::atomic<bool> s_received{false};
}

class EchoAgent final : public cam::Agent {
	public:
		explicit EchoAgent(const std::string& p_name) : Agent(p_name) {}

		void setup() override {
			send_by_name(get_name(), "ping");
		}

		void action(const cam::MessagePointer&) override {
			s_received = true;
			stop();
		}
};

int main() {
	cam::Environment l_environment({.m_turns = 10});
	l_environment.add<EchoAgent>("echo");
	l_environment.start();
	std::cout << (s_received ? "install consumer: message received" : "install consumer: no message") << std::endl;
	return s_received ? 0 : 1;
}
