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

// C++ feature example (no C# original): a client (cam::Client) looks at a running multi-agent system through the
// administration channel (cam-admin, read only, docs/ADMIN.md): the environments of a namespace, their agents, and the
// observables and saved state of one agent.
//   AdminProbe                                  a small site of its own (three sensors), looked at by the client
//   AdminProbe <namespace> [protocol host port] the environments already running in that namespace, on the loopback of
//                                               the machine or through a network (loopback, zenoh, mqtt)

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>
#include <transport/all/Transports.h>

namespace {

	using namespace std::chrono_literals;

	// Publishes its temperature and saves it.
	class Sensor final : public cam::Agent {
		private:
			double m_celsius;

		public:
			Sensor(const std::string& p_name, const double p_celsius) : Agent(p_name, true), m_celsius(p_celsius) {}

			void setup() override { (*m_observables)["celsius"] = m_celsius; }

			[[nodiscard]] json save_state() const override { return {{"celsius", m_celsius}}; }
	};

	json request(const std::string& p_operation) {
		return {{"cam-admin", 1}, {"op", p_operation}};
	}

	// The answer of an environment, or nothing (printed) when there is none
	std::optional<json> answer(const cam::Client& p_client, const std::string& p_environment, json p_request) {
		const auto l_result = p_client.ask_environment(p_environment, std::move(p_request), 2s).get();
		if (!l_result) {
			std::cout << "  no answer: " << cam::transport::to_string(l_result.error().m_code) << std::endl;
			return std::nullopt;
		}
		json l_answer = l_result.value()->as_json();
		if (l_answer.contains("error")) {
			std::cout << "  error: " << l_answer["error"].get<std::string>() << std::endl;
			return std::nullopt;
		}
		return l_answer;
	}

	// Every environment of the namespace, its agents, and the first agent in detail
	int probe(const cam::Client& p_client) {
		int l_seen = 0;
		for (const auto& l_info: p_client.environments()) {
			if (!l_info.m_online) {
				continue;
			}
			const auto l_environment = answer(p_client, l_info.m_id, request("environment"));
			if (!l_environment) {
				continue;
			}
			++l_seen;
			std::cout << "environment " << (*l_environment)["name"].get<std::string>() << " (" << l_info.m_id << "), "
					  << (*l_environment)["mode"].get<std::string>() << ", "
					  << (*l_environment)["agents"].get<std::size_t>() << " agents" << std::endl;
			const auto l_agents = answer(p_client, l_info.m_id, request("agents"));
			if (!l_agents) {
				continue;
			}
			for (const auto& l_agent: (*l_agents)["agents"]) {
				std::cout << "  agent " << l_agent["name"].get<std::string>() << " " << l_agent["id"].get<std::string>()
						  << " " << l_agent["state"].get<std::string>() << std::endl;
			}
			if (!(*l_agents)["agents"].empty()) {
				json l_one = request("agent");
				l_one["id"] = (*l_agents)["agents"][0]["id"];
				if (const auto l_detail = answer(p_client, l_info.m_id, l_one)) {
					std::cout << "  " << (*l_detail)["name"].get<std::string>() << ": observables "
							  << (*l_detail)["observables"].dump() << ", saved state "
							  << (*l_detail)["saved_state"].dump() << std::endl;
				}
			}
		}
		std::cout << l_seen << " environment(s) looked at" << std::endl;
		return l_seen > 0 ? 0 : 1;
	}

	// Waits for the environments of the namespace to be seen
	void settle(const cam::Client& p_client, const std::size_t p_at_least) {
		for (int i = 0; i < 50 && p_client.environments().size() < p_at_least; i++) {
			std::this_thread::sleep_for(100ms);
		}
		std::this_thread::sleep_for(200ms);  // their directories follow their presences
	}

} // namespace

int main(int argc, char** argv) {
	cam::transports::enable_all();  // the network transports of this build
	if (argc > 1) {
		cam::NetworkConfig l_network{.m_namespace = argv[1]};
		if (argc > 2) {
			// zenoh or mqtt; any other name stays on the loopback of the machine
			const auto l_protocol = cam::protocol_of(argv[2]);
			l_network.m_protocol = l_protocol == cam::Protocol::Zenoh || l_protocol == cam::Protocol::Mqtt
									   ? *l_protocol
									   : cam::Protocol::Loopback;
		}
		if (argc > 3) {
			l_network.m_host = argv[3];
		}
		if (argc > 4) {
			l_network.m_port = static_cast<std::uint16_t>(std::atoi(argv[4]));
		}
		const cam::Client l_client(l_network, {.m_name = "admin-probe"});
		settle(l_client, 1);
		return probe(l_client);
	}

	// A site of its own: three sensors in an environment that runs, looked at by a client of the same namespace
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "admin-probe"};
	cam::Environment l_site({.m_mode = cam::EnvironmentMasMode::Parallel,
							 .m_network = l_network,
							 .m_endpoint = {.m_name = "site"},
							 .m_stop_if_empty = false});
	for (int i = 1; i <= 3; i++) {
		l_site.add<Sensor>("sensor-" + std::to_string(i), 19.5 + i);
	}
	std::thread l_simulation(&cam::Environment::start, &l_site);
	int l_result = 1;
	{
		const cam::Client l_client(l_network, {.m_name = "admin-probe"});
		settle(l_client, 1);
		l_result = probe(l_client);
	}
	l_site.stop();
	l_simulation.join();
	return l_result;
}
