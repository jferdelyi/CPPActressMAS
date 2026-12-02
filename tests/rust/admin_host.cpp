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
// on the loopback of the machine, that runs until its standard input closes. It prints "ready <id>" once it runs, then,
// at the end, the counters of its endpoint, so that a test sees whether the Rust client sent anything wrong.
//   cam_admin_host <namespace>

#include <iostream>
#include <string>
#include <thread>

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

} // namespace

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cerr << "usage: cam_admin_host <namespace>" << std::endl;
		return 2;
	}
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = argv[1]};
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
	// Runs until the test closes the standard input
	for (std::string l_line; std::getline(std::cin, l_line);) {
	}
	l_site.stop();
	l_simulation.join();
	const auto l_statistics = l_site.statistics();
	std::cout << "statistics received " << l_statistics.m_received << " rejected " << l_statistics.m_rejected << " lost "
			  << l_statistics.m_lost << " duplicates " << l_statistics.m_duplicates << " out_of_order " << l_statistics.m_out_of_order
			  << std::endl;
	return 0;
}
