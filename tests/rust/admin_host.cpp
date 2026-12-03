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

// The C++ side of the tests of the Rust tools (tools/): an environment "site" of three sensors in the namespace given,
// on the loopback of the machine, on Zenoh (the peer that listens on 127.0.0.1:<port>) or on MQTT (the broker given),
// that runs until its standard input closes. It prints "ready <id>" once it runs, then, at the end, how many other
// environments it lists and the counters of its endpoint, so that a test sees whether the Rust client sent anything
// wrong or was taken for an environment. With "client" last, a client "desk" alone in its process takes the place of
// the environment: it prints "ready <id>", then how many environments it lists.
//   cam_admin_host <namespace> [zenoh <port> | mqtt <host> <port>] [client]

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <Client.h>
#include <Environment.h>

namespace {

	// Publishes its temperature and saves it.
	class Sensor final : public cam::Agent {
	private:
		double m_celsius;

	public:
		Sensor(const std::string& p_name, const double p_celsius) : Agent(p_name, true), m_celsius(p_celsius) {}

		void setup() override {
			(*m_observables)["celsius"] = m_celsius;
		}

		[[nodiscard]] json save_state() const override {
			return {{"celsius", m_celsius}};
		}
	};

	// Runs until the test closes the standard input.
	void wait_for_the_end_of_input() {
		for (std::string l_line; std::getline(std::cin, l_line);) {
		}
	}

	// "others <n> <names>": the environments listed beside the one of the given id (a client is never among them).
	void print_others(const std::vector<cam::transport::EnvironmentInfo>& p_environments, const std::string& p_own_id) {
		std::string l_names;
		std::size_t l_count = 0;
		for (const auto& l_environment: p_environments) {
			if (l_environment.m_id != p_own_id) {
				l_names += " " + l_environment.m_name;
				l_count++;
			}
		}
		std::cout << "others " << l_count << l_names << std::endl;
	}

	// A client alone in its process: no environment, no agent; the namespace hears its presence all the same.
	int run_client(const cam::NetworkConfig& p_network) {
		try {
			const cam::Client l_desk(p_network, {.m_name = "desk"});
			std::cout << "ready " << l_desk.get_id() << std::endl;
			wait_for_the_end_of_input();
			print_others(l_desk.environments(), l_desk.get_id());
		} catch (const cam::transport::TransportError& p_error) {
			std::cerr << "cannot connect: " << p_error.what() << std::endl;
			return 1;
		}
		return 0;
	}

} // namespace

int main(int argc, char** argv) {
	const bool l_client = argc > 2 && std::string(argv[argc - 1]) == "client";
	const int l_count = l_client ? argc - 1 : argc;
	const bool l_zenoh = l_count == 4 && std::string(argv[2]) == "zenoh";
	const bool l_mqtt = l_count == 5 && std::string(argv[2]) == "mqtt";
	if (l_count != 2 && !l_zenoh && !l_mqtt) {
		std::cerr << "usage: cam_admin_host <namespace> [zenoh <port> | mqtt <host> <port>] [client]" << std::endl;
		return 2;
	}
	cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = argv[1]};
	if (l_zenoh) {
		l_network.m_protocol = cam::Protocol::Zenoh;
		l_network.m_port = static_cast<std::uint16_t>(std::stoi(argv[3]));
	} else if (l_mqtt) {
		l_network.m_protocol = cam::Protocol::Mqtt;
		l_network.m_host = argv[3];
		l_network.m_port = static_cast<std::uint16_t>(std::stoi(argv[4]));
	}
	if (l_client) {
		return run_client(l_network);
	}
	cam::Environment l_site({.m_mode = cam::EnvironmentMasMode::Parallel, .m_delay_after_turn = 10, .m_network = l_network,
							 .m_endpoint = {.m_name = "site"}, .m_stop_if_empty = false});
	for (int i = 1; i <= 3; i++) {
		l_site.add<Sensor>("sensor-" + std::to_string(i), 19.5 + i);
	}
	// Connected before "ready": its socket is in the rendezvous folder when a client looks there
	if (const auto l_connected = l_site.connect(); !l_connected) {
		std::cerr << "cannot connect: " << l_connected.error().m_message << std::endl;
		return 1;
	}
	std::thread l_simulation(&cam::Environment::start, &l_site);
	std::cout << "ready " << l_site.get_id() << std::endl;
	wait_for_the_end_of_input();
	l_site.stop();
	l_simulation.join();
	print_others(l_site.environments(), l_site.get_id());
	const auto l_statistics = l_site.statistics();
	std::cout << "statistics received " << l_statistics.m_received << " rejected " << l_statistics.m_rejected << " lost "
			  << l_statistics.m_lost << " duplicates " << l_statistics.m_duplicates << " out_of_order " << l_statistics.m_out_of_order
			  << std::endl;
	return 0;
}
