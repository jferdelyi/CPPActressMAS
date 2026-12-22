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

// A running multi-agent system, read from outside through its administration channel. A site of three sensors runs
// on its own thread; a client (cam::Client), which hosts no agent, asks the site for its environment, its agents and
// their observables, then for the saved state of one sensor. "Admin serve" keeps the site running, to read it with the
// tool cam from another terminal.

#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <thread>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

namespace {

	using namespace std::chrono_literals;

	// Publishes its temperature and saves it
	class Sensor final : public cam::Agent {
		private:
			double m_celsius;

		public:
			Sensor(const std::string& p_name, const double p_celsius) : Agent(p_name, true), m_celsius(p_celsius) {}

			void setup() override { (*m_observables)["celsius"] = m_celsius; }

			[[nodiscard]] json save_state() const override { return {{"celsius", m_celsius}}; }
	};

	//! [ask]
	// One request of the administration channel (docs/ADMIN.md), and its answer, or nothing when there is none
	std::optional<json> ask(const cam::Client& p_client, const std::string& p_environment, json p_request) {
		p_request["cam-admin"] = 1;
		const auto l_reply = p_client.ask_environment(p_environment, std::move(p_request), 2s).get();
		if (!l_reply) {
			std::cout << "no answer: " << cam::transport::to_string(l_reply.error().m_code) << std::endl;
			return std::nullopt;
		}
		return l_reply.value()->as_json();
	}
	//! [ask]

	// The environment, its agents with their observables, then one agent in detail
	int read(const cam::Client& p_client) {
		//! [client]
		// The site appears once its presence reaches the client
		for (int i = 0; i < 50 && p_client.environments().empty(); i++) {
			std::this_thread::sleep_for(100ms);
		}
		if (p_client.environments().empty()) {
			std::cout << "no environment seen" << std::endl;
			return 1;
		}
		const std::string l_site = p_client.environments().front().m_id;
		//! [client]

		const auto l_environment = ask(p_client, l_site, {{"op", "environment"}});
		const auto l_agents = ask(p_client, l_site, {{"op", "agents"}, {"observables", true}});
		if (!l_environment || !l_agents) {
			return 1;
		}
		std::cout << "environment " << (*l_environment)["name"].get<std::string>() << ": "
				  << (*l_environment)["mode"].get<std::string>() << ", " << (*l_environment)["agents"] << " agents"
				  << std::endl;
		for (const auto& l_agent: (*l_agents)["agents"]) {
			std::cout << "  " << l_agent["name"].get<std::string>() << ", " << l_agent["state"].get<std::string>()
					  << ", observables " << l_agent["observables"].dump() << std::endl;
		}
		const auto l_one = ask(p_client, l_site, {{"op", "agent"}, {"id", (*l_agents)["agents"][0]["id"]}});
		if (!l_one) {
			return 1;
		}
		std::cout << (*l_one)["name"].get<std::string>() << " saved " << (*l_one)["saved_state"].dump() << std::endl;
		return 0;
	}

} // namespace

int main(int argc, char** argv) {
	const bool l_serve = argc > 1 && std::string(argv[1]) == "serve";

	//! [site]
	// No protocol: the site and the client meet on the machine bus, in the namespace "admin-example"
	const cam::NetworkConfig l_network{.m_namespace = "admin-example"};
	cam::Environment l_site({.m_delay_after_turn = 100,
							 .m_network = l_network,
							 .m_endpoint = {.m_name = "site"},
							 .m_stop_if_empty = false});
	for (int i = 1; i <= 3; i++) {
		l_site.add<Sensor>("sensor-" + std::to_string(i), 19.5 + i);
	}
	std::thread l_simulation(&cam::Environment::start, &l_site);
	//! [site]

	if (l_serve) {
		std::cout << "the site runs in the namespace admin-example: cam -n admin-example env list" << std::endl;
		l_simulation.join();  // until the process is stopped
		return 0;
	}
	int l_result = 1;
	{
		//! [join]
		// A member of the namespace that hosts no agent: it leaves it when destroyed
		const cam::Client l_client(l_network, {.m_name = "admin-example"});
		//! [join]
		l_result = read(l_client);
	}
	l_site.stop();
	l_simulation.join();
	return l_result;
}
