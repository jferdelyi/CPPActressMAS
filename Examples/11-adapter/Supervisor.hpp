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

// The agent of the example: it knows nothing of the bus behind its adapter. Each message of the adapter carries the
// path (REST) or the topic (MQTT) it came from, and the value sent there.

#pragma once

#include <string>
#include <utility>

#include <CPPActressMAS/Agent.h>

namespace site {

	//! [supervisor]
	// Lowers the setpoint of a station that draws more than 40 kW; answers the state of the site
	class Supervisor final : public cam::Agent {
		private:
			std::string m_bus;  // the name of the adapter
			std::string m_key;  // "path" for REST, "topic" for MQTT
			int m_stations_seen = 0;

		public:
			Supervisor(const std::string& p_name, std::string p_bus, std::string p_key) :
					Agent(p_name),
					m_bus(std::move(p_bus)),
					m_key(std::move(p_key)) {}

			void action(const cam::MessagePointer& p_message) override {
				const cam::json& l_content = p_message->as_json();
				const std::string l_where = l_content[m_key].get<std::string>();
				if (l_where.ends_with("/power")) {
					// .../stations/<id>/power: the setpoint goes to .../stations/<id>/setpoint
					const std::string l_station = l_where.substr(0, l_where.size() - std::string("/power").size());
					++m_stations_seen;
					if (l_content["payload"].get<double>() > 40.0) {
						(void) send_by_name(m_bus, cam::json{{m_key, l_station + "/setpoint"}, {"payload", 32}});
					}
				} else if (l_where.ends_with("/state")) {
					(void) send(p_message->sender(), cam::json{{"stations", m_stations_seen}, {"state", "supervised"}});
				}
			}
	};
	//! [supervisor]

} // namespace site
