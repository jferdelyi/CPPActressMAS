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

// The multi-agent system joined to the world outside through an adapter (docs/ADAPTERS.md): here a REST adapter, on a
// free port of 127.0.0.1. The stations push their power, the supervisor lowers the setpoint of a station that draws too
// much (it sets the value of a path, read by a GET), an operator asks for the state of the site, and a
// tool reads the agents through the administration channel. The HTTP clients are played by cpp-httplib, in this
// program. mqtt.cpp puts the same supervisor behind an MQTT adapter.

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include <httplib.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/rest/RestAdapter.h>

#include "Supervisor.hpp"

namespace {

	using namespace std::chrono_literals;

	struct Seen {
			std::string m_setpoint;
			std::string m_answer;
			std::string m_agents;
	};

	// The stations, the operator and the tool, as HTTP clients of the site
	Seen play_the_clients(const std::uint16_t p_port) {
		httplib::Client l_client("127.0.0.1", p_port);
		(void) l_client.Post("/v1/stations/07/power", "48.5", "application/json");  // too much
		(void) l_client.Post("/v1/stations/08/power", "22", "application/json");
		Seen l_seen;
		for (int i = 0; i < 100 && l_seen.m_setpoint.empty(); i++) {
			if (const auto l_read = l_client.Get("/v1/stations/07/setpoint"); l_read && l_read->status == 200) {
				l_seen.m_setpoint = l_read->body;
			} else {
				std::this_thread::sleep_for(50ms);
			}
		}
		if (const auto l_state = l_client.Post("/v1/site/state", "{}", "application/json");
			l_state && l_state->status == 200) {
			l_seen.m_answer = l_state->body;
		}
		const auto l_agents = l_client.Post("/v1/cam-admin", R"({"cam-admin": 1, "op": "agents"})", "application/json");
		if (l_agents && l_agents->status == 200) {
			const cam::json l_list = cam::json::parse(l_agents->body);
			for (const auto& l_agent: l_list["agents"]) {
				l_seen.m_agents += (l_seen.m_agents.empty() ? "" : ", ") + l_agent["name"].get<std::string>();
			}
		}
		return l_seen;
	}

}  // namespace

int main() {
	cam::Environment l_site({.m_stop_if_empty = false});
	l_site.add<site::Supervisor>("supervisor", "web", "path");

	//! [attach]
	// What the outside may ask, and the agent that answers
	l_site.answer_by("power", "supervisor");
	l_site.answer_by("state", "supervisor");
	// The adapter has the name of an agent: the supervisor sends to "web" to set the value of a path
	const auto l_web = std::make_shared<cam::RestAdapter>(
		"web",
		cam::RestAdapterConfig{.m_port = 0,  // a free port of 127.0.0.1
							   .m_push = {{"/v1/stations/:id/power", "power"}},
							   .m_ask = {{"/v1/site/state", "state"}, {"/v1/cam-admin", "cam-admin", true}}});
	if (const auto l_attached = l_site.attach(l_web); !l_attached) {
		std::cout << "the REST adapter cannot listen: " << l_attached.error().m_message << std::endl;
		return 1;
	}
	//! [attach]
	cam::Run l_simulation = l_site.start_in_background();
	const Seen l_seen = play_the_clients(l_web->port());
	l_site.stop();
	l_simulation.wait();

	std::cout << "station 07 setpoint: " << l_seen.m_setpoint << std::endl;
	std::cout << "operator answer: " << l_seen.m_answer << std::endl;
	std::cout << "agents: " << l_seen.m_agents << std::endl;
	const auto l_statistics = l_web->statistics();
	std::cout << l_statistics.m_pushed << " pushed, " << l_statistics.m_answered << " answered, " << l_statistics.m_set
			  << " set" << std::endl;
	return l_seen.m_setpoint == "32" && !l_seen.m_answer.empty() && l_seen.m_agents == "supervisor" ? 0 : 1;
}
