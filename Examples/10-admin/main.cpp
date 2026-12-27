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
// in the background; a client (cam::Client), which hosts no agent, asks the site for its environment, its agents and
// what they show, then for the saved state of one sensor. "Admin serve" keeps the site running, to read it with the
// tool cam from another terminal.

#include <chrono>
#include <iostream>
#include <optional>
#include <string>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

namespace {

	using namespace std::chrono_literals;

	//! [view]
	// What a sensor shows; with to_json(), the administration channel shows it too
	struct Temperature {
			double m_celsius;
	};
	void to_json(cam::json& p_json, const Temperature& p_temperature) {
		p_json = {{"celsius", p_temperature.m_celsius}};
	}
	//! [view]

	// Shows its temperature and saves it
	class Sensor final : public cam::Agent {
		private:
			double m_celsius;

		public:
			Sensor(const std::string& p_name, const double p_celsius) : Agent(p_name), m_celsius(p_celsius) {}

			void setup() override { show(Temperature{m_celsius}); }

			[[nodiscard]] cam::json save_state() const override { return {{"celsius", m_celsius}}; }
	};

	//! [ask]
	// One request of the administration channel (docs/ADMIN.md), and its answer, or nothing when there is none
	std::optional<cam::json> ask(const cam::Client& p_client, const std::string& p_environment, cam::json p_request) {
		p_request["cam-admin"] = 1;
		const auto l_reply = p_client.ask_environment(p_environment, std::move(p_request), 2s).get();
		if (!l_reply) {
			std::cout << "no answer: " << cam::transport::to_string(l_reply.error().m_code) << std::endl;
			return std::nullopt;
		}
		return l_reply.value()->as_json();
	}
	//! [ask]

	// The environment, its agents with what they show, then one agent in detail
	int read(const cam::Client& p_client) {
		//! [client]
		// The site appears once its presence reaches the client
		const auto l_found = p_client.wait_for_environment("site", 5s);
		if (!l_found) {
			std::cout << "no environment seen" << std::endl;
			return 1;
		}
		const std::string& l_site = *l_found;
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
	// The site and the client meet on this machine, as the tool cam does, in the namespace "admin-example"
	const cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "admin-example"};
	cam::Environment l_site({.m_delay_after_turn = 100,
							 .m_network = l_network,
							 .m_endpoint = {.m_name = "site"},
							 .m_stop_if_empty = false});
	for (int i = 1; i <= 3; i++) {
		l_site.add<Sensor>("sensor-" + std::to_string(i), 19.5 + i);
	}
	cam::Run l_simulation = l_site.start_in_background();
	//! [site]

	if (l_serve) {
		std::cout << "the site runs in the namespace admin-example: cam -n admin-example env list" << std::endl;
		l_simulation.wait();  // until the process is stopped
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
	return l_result;
}
