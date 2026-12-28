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
// on the loopback of the machine, on Zenoh (the peer that listens on 127.0.0.1:<port>, encrypted with
// the certificates of a folder of tests/tools/certificates.sh) or on MQTT (the broker given), that runs until its standard input closes. It prints "ready <id>" once it runs, then, at the end, how many other
// environments it lists and the counters of its endpoint, so that a test sees whether the Rust client sent anything
// wrong or was taken for an environment. With "client" last, a client "desk" alone in its process takes the place of
// the environment: it prints "ready <id>", then how many environments it lists. With "labo" last, for the actions of the
// tools: the agent type "Display" is registered, "site" gets a display "display-1", a second environment "labo" runs
// in the same process, on the same network, and "site" creates the environments it is asked for ("labo" creates none).
//   cam_admin_host <namespace> [zenoh <port> | zenoh-tls <port> <folder> | mqtt <host> <port>] [client | labo]

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <list>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <transport/all/Transports.h>

namespace {

	// Shows its temperature and saves it.
	class Sensor final : public cam::Agent {
	private:
		double m_celsius;

	public:
		Sensor(const std::string& p_name, const double p_celsius) : Agent(p_name), m_celsius(p_celsius) {}

		void setup() override { show(cam::json{{"celsius", m_celsius}}); }

		[[nodiscard]] cam::json save_state() const override { return {{"celsius", m_celsius}}; }
	};

	// Shows the last message it received, a text or JSON, in the field "last"; its state is that message. Built
	// from its name alone, it can be added by the tools and travel.
	class Display final : public cam::Agent {
	private:
		cam::json m_last;

	public:
		explicit Display(const std::string& p_name) : Agent(p_name) {}

		void setup() override { show(cam::json{{"last", m_last}}); }

		void action(const cam::MessagePointer& p_message) override {
			switch (p_message->kind()) {
				case cam::ContentKind::Text: m_last = p_message->as_text(); break;
				case cam::ContentKind::Json: m_last = p_message->as_json(); break;
				default: return;
			}
			show(cam::json{{"last", m_last}});
		}

		[[nodiscard]] cam::json save_state() const override { return {{"last", m_last}}; }

		void load_state(const cam::json& p_state) override { m_last = p_state.value("last", cam::json()); }
	};

	// Runs until the test closes the standard input.
	void wait_for_the_end_of_input() {
		for (std::string l_line; std::getline(std::cin, l_line);) {}
	}

	// "others <n> <names>": the environments listed beside the one of the given id (a client is never among them).
	void print_others(const std::vector<cam::EnvironmentInfo>& p_environments, const std::string& p_own_id) {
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
			std::cout << "ready " << l_desk.id() << std::endl;
			wait_for_the_end_of_input();
			print_others(l_desk.environments(), l_desk.id());
		} catch (const cam::TransportError& p_error) {
			std::cerr << "cannot connect: " << p_error.what() << std::endl;
			return 1;
		}
		return 0;
	}

}  // namespace

int main(int argc, char** argv) {
	cam::transports::enable_all();  // the network transports of this build
	const std::string l_last = argc > 2 ? argv[argc - 1] : "";
	const bool l_client = l_last == "client";
	const bool l_with_labo = l_last == "labo";
	const int l_count = l_client || l_with_labo ? argc - 1 : argc;
	const bool l_zenoh = l_count == 4 && std::string(argv[2]) == "zenoh";
	const bool l_zenoh_tls = l_count == 5 && std::string(argv[2]) == "zenoh-tls";
	const bool l_mqtt = l_count == 5 && std::string(argv[2]) == "mqtt";
	if (l_count != 2 && !l_zenoh && !l_zenoh_tls && !l_mqtt) {
		std::cerr
			<< "usage: cam_admin_host <namespace> [zenoh <port> | zenoh-tls <port> <folder> | mqtt <host> <port>] "
			   "[client | labo]"
			<< std::endl;
		return 2;
	}
	cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = argv[1]};
	if (l_zenoh || l_zenoh_tls) {
		l_network.m_protocol = cam::Protocol::Zenoh;
		l_network.m_port = static_cast<std::uint16_t>(std::stoi(argv[3]));
		if (l_zenoh_tls) {
			const std::string l_folder = argv[4];
			l_network.m_ca_file = l_folder + "/ca.crt";
			l_network.m_certificate_file = l_folder + "/member.crt";
			l_network.m_key_file = l_folder + "/member.key";
		}
	} else if (l_mqtt) {
		l_network.m_protocol = cam::Protocol::Mqtt;
		l_network.m_host = argv[3];
		l_network.m_port = static_cast<std::uint16_t>(std::stoi(argv[4]));
	}
	if (l_client) {
		return run_client(l_network);
	}
	cam::Environment l_site({.m_mode = cam::Mode::Parallel,
							 .m_delay_after_turn = 10,
							 .m_network = l_network,
							 .m_endpoint = {.m_name = "site"},
							 .m_stop_if_empty = false});
	for (int i = 1; i <= 3; i++) {
		l_site.add<Sensor>("sensor-" + std::to_string(i), 19.5 + i);
	}
	// For the actions: the type of the display in the catalogue of the process (both environments accept it), a display,
	// and a second environment to move it to
	std::optional<cam::Environment> l_labo;
	// The environments "site" creates, empty, each run in its thread; stopped by the tools, it leaves the namespace
	std::mutex l_created_mutex;
	std::list<cam::Environment> l_created;
	std::list<std::thread> l_created_simulations;
	if (l_with_labo) {
		l_site.register_agent_type<Display>("Display");
		l_site.add<Display>("display-1");
		l_labo.emplace(cam::EnvironmentConfig{.m_mode = cam::Mode::Parallel,
											  .m_delay_after_turn = 10,
											  .m_network = l_network,
											  .m_endpoint = {.m_name = "labo"},
											  .m_stop_if_empty = false});
		l_site.set_environment_factory([&](const std::string& p_name) {
			const std::lock_guard<std::mutex> l_lock(l_created_mutex);
			cam::Environment& l_environment =
				l_created.emplace_back(cam::EnvironmentConfig{.m_mode = cam::Mode::Parallel,
															  .m_delay_after_turn = 10,
															  .m_network = l_network,
															  .m_endpoint = {.m_name = p_name},
															  .m_stop_if_empty = false});
			if (const auto l_connected = l_environment.connect(); !l_connected) {
				l_created.pop_back();
				throw std::runtime_error(l_connected.error().m_message);
			}
			l_created_simulations.emplace_back([&l_environment] {
				l_environment.start();
				(void) l_environment.disconnect();
			});
		});
	}
	// Connected before "ready": its socket is in the rendezvous folder when a client looks there
	const auto l_connect = [](cam::Environment& p_environment) {
		const auto l_connected = p_environment.connect();
		if (!l_connected) {
			std::cerr << "cannot connect: " << l_connected.error().m_message << std::endl;
		}
		return l_connected.has_value();
	};
	if (!l_connect(l_site) || (l_labo && !l_connect(*l_labo))) {
		return 1;
	}
	std::thread l_simulation(&cam::Environment::start, &l_site);
	std::thread l_labo_simulation;
	if (l_labo) {
		l_labo_simulation = std::thread(&cam::Environment::start, &*l_labo);
	}
	std::cout << "ready " << l_site.id() << std::endl;
	wait_for_the_end_of_input();
	l_site.stop();
	l_simulation.join();
	if (l_labo) {
		l_labo->stop();
		l_labo_simulation.join();
	}
	{
		const std::lock_guard<std::mutex> l_lock(l_created_mutex);
		for (auto& l_environment: l_created) {
			l_environment.stop();
		}
		for (auto& l_created_simulation: l_created_simulations) {
			l_created_simulation.join();
		}
	}
	print_others(l_site.environments(), l_site.id());
	const auto l_statistics = l_site.statistics();
	std::cout << "statistics received " << l_statistics.m_received << " rejected " << l_statistics.m_rejected
			  << " lost " << l_statistics.m_lost << " duplicates " << l_statistics.m_duplicates << " out_of_order "
			  << l_statistics.m_out_of_order << std::endl;
	return 0;
}
