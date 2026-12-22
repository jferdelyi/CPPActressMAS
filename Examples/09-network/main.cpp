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

// Two processes talk. Start "Network pong" in a terminal, then "Network ping" in another: the ping agent asks the pong
// agent for news, by its name, across the processes, and the pong agent answers twice. Without a protocol, the
// processes of one machine meet on its machine bus, without any network; "zenoh" or "mqtt [host [port]]" after the
// role takes them through that network instead.

#include <cstdint>
#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>
#include <transport/all/Transports.h>

namespace {

	//! [ping]
	class Ping final : public cam::Agent {
		private:
			bool m_asked = false;
			int m_answers = 0;

		public:
			explicit Ping(const std::string& p_name) : Agent(p_name) {}

			// Asks once the environment of the pong agent is seen: a message by name reaches only the environments
			// known when it leaves
			void default_action() override {
				if (m_asked) {
					return;
				}
				for (const auto& l_environment: get_environment()->environments()) {
					if (l_environment.m_name == "pong" && l_environment.m_online) {
						cam::transport::SendOptions l_options;
						l_options.m_scope = cam::transport::Scope::Network;  // beyond this process
						m_asked = static_cast<bool>(send_by_name("pong", "any news?", true, l_options));
					}
				}
			}

			void action(const cam::MessagePointer& p_message) override {
				std::cout << get_name() << ": " << p_message->as_text() << std::endl;
				if (++m_answers == 2) {
					send(p_message->get_sender(), "thanks");
					stop();
				}
			}
	};
	//! [ping]

	//! [pong]
	class Pong final : public cam::Agent {
		public:
			explicit Pong(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				std::cout << get_name() << ": " << p_message->as_text() << " from " << p_message->get_sender_name()
						  << std::endl;
				if (p_message->as_text() == "thanks") {
					stop();
					return;
				}
				// The sender is an id: the answer goes back to the other process without a name to look up
				send(p_message->get_sender(), "the sea is calm");
				send(p_message->get_sender(), "the wind rises");
			}
	};
	//! [pong]

} // namespace

int main(int argc, char** argv) {
	const std::string l_role = argc > 1 ? argv[1] : "";
	if (l_role != "ping" && l_role != "pong") {
		std::cerr << "usage: Network ping|pong [zenoh|mqtt [host [port]]]" << std::endl;
		return 2;
	}

	//! [network]
	cam::transports::enable_all();  // the network transports of this build
	cam::NetworkConfig l_network{.m_namespace = "network-example"};
	if (argc > 2) {
		const auto l_protocol = cam::protocol_of(argv[2]);
		if (!l_protocol || *l_protocol == cam::Protocol::ActressMas) {
			std::cerr << "unknown protocol " << argv[2] << ": zenoh or mqtt" << std::endl;
			return 2;
		}
		l_network.m_protocol = *l_protocol;
		if (argc > 3) {
			l_network.m_host = argv[3];  // 127.0.0.1 by default
		}
		if (argc > 4) {
			l_network.m_port = static_cast<std::uint16_t>(std::stoi(argv[4]));  // that of the protocol by default
		}
	}
	cam::Environment l_environment(
		{.m_delay_after_turn = 50, .m_network = l_network, .m_endpoint = {.m_name = l_role}});
	if (l_network.m_protocol != cam::Protocol::None) {
		if (const auto l_connected = l_environment.connect(); !l_connected) {
			std::cerr << "cannot connect: " << l_connected.error().m_message << std::endl;
			return 1;
		}
	}
	//! [network]

	if (l_role == "ping") {
		l_environment.add<Ping>("ping");
	} else {
		l_environment.add<Pong>("pong");
	}
	l_environment.start();
	return 0;
}
