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

// C++ feature example (no C# original): a REST adapter (docs/ADAPTERS.md) between HTTP clients and a site of charging
// stations watched by a supervisor agent. The stations push their power, the supervisor lowers the setpoint of a station
// that draws too much (the agent sets the value of a path, read by a GET), an operator asks the supervisor for the state
// of the site, and a tool reads the agents through the administration service (docs/ADMIN.md), all over HTTP. The
// clients are played by a client of cpp-httplib of this program.
//   RestAdapter   listens on a free port of 127.0.0.1

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include <httplib.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/rest/RestAdapter.h>

namespace {

	using namespace std::chrono_literals;

	// Lowers the setpoint of a station that draws more than 40 kW; answers the state of the site.
	class Supervisor final : public cam::Agent {
	private:
		int m_stations_seen = 0;

	public:
		explicit Supervisor(const std::string& p_name) : Agent(p_name) {}

		void action(const cam::MessagePointer& p_message) override {
			const json& l_content = p_message->as_json();
			const std::string l_path = l_content["path"].get<std::string>();
			if (l_path.ends_with("/power")) {
				// /v1/stations/<id>/power
				const std::string l_station = l_path.substr(0, l_path.size() - std::string("/power").size());
				++m_stations_seen;
				if (l_content["payload"].get<double>() > 40.0) {
					(void) send_by_name("web", json{{"path", l_station + "/setpoint"}, {"payload", 32}});
				}
			} else if (l_path.ends_with("/state")) {
				(void) send(p_message->get_sender(), json{{"stations", m_stations_seen}, {"state", "supervised"}});
			}
		}
	};

} // namespace

int main() {
	// The site: a supervisor, and the adapter between it and the HTTP clients
	cam::Environment l_site({.m_mode = cam::EnvironmentMasMode::Sequential, .m_stop_if_empty = false});
	l_site.add<Supervisor>("supervisor");
	const auto l_web = std::make_shared<cam::RestAdapter>("web", cam::RestAdapterConfig{
			.m_port = 0,                                                 // a free port of 127.0.0.1
			.m_push = {{"/v1/stations/:id/power", "supervisor"}},        // the stations push their power
			.m_ask = {{"/v1/site/state", "supervisor"},                  // the operator asks the supervisor
					  {"/v1/cam-admin", "cam-admin", true}}});           // a tool asks the administration service
	if (const auto l_attached = l_site.attach(l_web); !l_attached) {
		std::cout << "the REST adapter cannot listen: " << l_attached.error().m_message << std::endl;
		return 1;
	}
	std::thread l_simulation(&cam::Environment::start, &l_site);

	httplib::Client l_client("127.0.0.1", l_web->port());
	(void) l_client.Post("/v1/stations/07/power", "48.5", "application/json");  // too much
	(void) l_client.Post("/v1/stations/08/power", "22", "application/json");
	std::string l_setpoint;
	for (int l_try = 0; l_try < 100 && l_setpoint.empty(); ++l_try) {
		if (const auto l_read = l_client.Get("/v1/stations/07/setpoint"); l_read && l_read->status == 200) {
			l_setpoint = l_read->body;
		} else {
			std::this_thread::sleep_for(50ms);
		}
	}
	const auto l_state = l_client.Post("/v1/site/state", "{}", "application/json");
	const auto l_agents = l_client.Post("/v1/cam-admin", R"({"cam-admin": 1, "op": "agents"})", "application/json");

	l_site.stop();
	l_simulation.join();
	const std::string l_answer = l_state && l_state->status == 200 ? l_state->body : std::string();
	std::string l_names;
	if (l_agents && l_agents->status == 200) {
		const json l_list = json::parse(l_agents->body);
		for (const auto& l_agent: l_list["agents"]) {
			l_names += (l_names.empty() ? "" : ", ") + l_agent["name"].get<std::string>();
		}
	}
	std::cout << "station 07 setpoint: " << l_setpoint << std::endl;
	std::cout << "operator answer: " << l_answer << std::endl;
	std::cout << "agents: " << l_names << std::endl;
	const auto l_statistics = l_web->statistics();
	std::cout << l_statistics.m_pushed << " pushed, " << l_statistics.m_answered << " answered, " << l_statistics.m_set << " set" << std::endl;
	return l_setpoint == "32" && !l_answer.empty() && l_names == "supervisor" ? 0 : 1;
}
