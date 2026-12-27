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

// The zones of the example: environments of one program, each on its own thread, in a grid. They lie as the window draws
// them, row by row in the order of their names, as many columns as rows or one more: zone-1 and zone-2 above, zone-3 and
// zone-4 below; the outer sides stay walls. The window also creates a zone, empty, and stops one, through the
// administration channel (docs/ADMIN.md): a stopped zone leaves the namespace, and the neighbours follow the zones that
// remain. What they start with comes from here (four zones of three wanderers) or from a scenario file.

#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <deque>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "Wanderer.hpp"

namespace wanderers {

	// The name of a wanderer, and the state it starts from (none: drawn from its name)
	using WandererPlan = std::pair<std::string, std::optional<cam::json>>;

	// A zone to open
	struct ZonePlan {
			std::string m_name;
			std::vector<WandererPlan> m_wanderers;
	};

	// Four zones, three wanderers each
	inline std::vector<ZonePlan> four_zones() {
		std::vector<ZonePlan> l_zones;
		for (int i = 1; i <= 4; i++) {
			ZonePlan& l_zone = l_zones.emplace_back(ZonePlan{"zone-" + std::to_string(i), {}});
			for (int j = 1; j <= 3; j++) {
				l_zone.m_wanderers.emplace_back("wanderer-" + std::to_string(3 * (i - 1) + j), std::nullopt);
			}
		}
		return l_zones;
	}

	// The error of an agent this program does not build
	inline std::runtime_error unknown_type(const std::string& p_path, const std::string& p_type) {
		return std::runtime_error(p_path + ": unknown agent type " + p_type + ", this program builds Wanderer");
	}

	// The wanderers of an environment of a scenario file
	inline std::vector<WandererPlan> wanderers_of(const cam::json& p_environment, const std::string& p_path) {
		std::vector<WandererPlan> l_wanderers;
		for (const cam::json& l_agent: p_environment.value("agents", cam::json::array())) {
			if (const std::string l_type = l_agent.at("type"); l_type != "Wanderer") {
				throw unknown_type(p_path, l_type);
			}
			const auto l_state = l_agent.find("saved_state");
			l_wanderers.emplace_back(l_agent.at("name").get<std::string>(),
									 l_state != l_agent.end() ? std::optional<cam::json>(*l_state) : std::nullopt);
		}
		return l_wanderers;
	}

	// The zones of a scenario file, version 1, as the window saves it: a file that cannot be read, of another version
	// or with an agent of another type throws std::runtime_error; a file that is not a scenario, json::exception
	inline std::vector<ZonePlan> zones_of(const std::string& p_path) {
		std::ifstream l_file(p_path);
		if (!l_file) {
			throw std::runtime_error("cannot read the scenario " + p_path);
		}
		const cam::json l_scenario = cam::json::parse(l_file);
		if (const int l_version = l_scenario.at("cam-scenario"); l_version != 1) {
			throw std::runtime_error(p_path + ": version " + std::to_string(l_version) +
									 " unknown, this program reads version 1");
		}
		std::vector<ZonePlan> l_zones;
		for (const cam::json& l_environment: l_scenario.at("environments")) {
			ZonePlan& l_zone = l_zones.emplace_back(ZonePlan{l_environment.at("name").get<std::string>(), {}});
			if (std::ranges::count(l_zones, l_zone.m_name, &ZonePlan::m_name) > 1) {
				throw std::runtime_error(p_path + ": two environments named " + l_zone.m_name);
			}
			l_zone.m_wanderers = wanderers_of(l_environment, p_path);
		}
		return l_zones;
	}

	// The zones of the program, each run in the background: those it opens, and those the window creates through the
	// channel ("create", docs/ADMIN.md), empty. A zone the window stops ("stop") leaves the namespace, and the others
	// take their neighbours again.
	class Zones {
		public:
			Zones(cam::NetworkConfig p_network, const int p_turns) :
					m_network(std::move(p_network)),
					m_turns(p_turns) {}

			// A zone, not connected yet: the settings of every zone, emptied by the moves it keeps running
			cam::Environment& open(const std::string& p_name) {
				Zone& l_zone = m_zones.emplace_back(
					p_name, std::make_unique<cam::Environment>(cam::EnvironmentConfig{.m_turns = m_turns,
																					  .m_mode = cam::Mode::Parallel,
																					  .m_delay_after_turn = 50,
																					  .m_network = m_network,
																					  .m_endpoint = {.m_name = p_name},
																					  .m_stop_if_empty = false}));
				l_zone.m_environment->share(Neighbours{});
				//! [types]
				l_zone.m_environment->register_agent_type<Wanderer>("Wanderer");
				l_zone.m_environment->set_environment_factory([this](const std::string& p_zone) { create(p_zone); });
				//! [types]
				return *l_zone.m_environment;
			}

			// The neighbours given, each zone connected, then run: false, said on the error output, when one cannot connect.
			// Connected before "ready": a tool that looks then finds them all
			bool start() {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				give_neighbours();
				//! [connect]
				for (const Zone& l_zone: m_zones) {
					if (const auto l_connected = l_zone.m_environment->connect(); !l_connected) {
						std::cerr << "cannot connect: " << l_connected.error().m_message << std::endl;
						return false;
					}
				}
				//! [connect]
				for (Zone& l_zone: m_zones) {
					run(l_zone);
				}
				return true;
			}

			// Until the standard input closes, or for the turns asked; then the wanderers of each zone, a stopped one too,
			// the messages its transport refused or lost, its failed moves, and the wanderers that left it without the
			// proof that they started elsewhere (a stop settles every move under way)
			void finish() {
				if (m_turns == 0) {
					for (std::string l_line; std::getline(std::cin, l_line);) {}
					const std::lock_guard<std::mutex> l_lock(m_mutex);
					m_ending = true;
					for (const Zone& l_zone: m_zones) {
						l_zone.m_environment->stop();
					}
				}
				wait_all();
				print_counters();
			}

		private:
			struct Zone {
					Zone(std::string p_name, std::unique_ptr<cam::Environment> p_environment) :
							m_name(std::move(p_name)),
							m_environment(std::move(p_environment)) {}
					std::string m_name;
					std::unique_ptr<cam::Environment> m_environment;
					std::optional<cam::Run> m_run;
					bool m_live = true;
			};

			// Awaited one at a time, outside the lock that a zone takes when it ends; the last one closes the creations
			void wait_all() {
				for (std::size_t i = 0;; i++) {
					std::optional<cam::Run> l_run;
					{
						const std::lock_guard<std::mutex> l_lock(m_mutex);
						if (i == m_zones.size()) {
							m_ending = true;
							break;
						}
						l_run = std::move(m_zones[i].m_run);
					}
					if (l_run) {
						l_run->wait();
					}
				}
			}

			//! [statistics]
			void print_counters() const {
				for (const Zone& l_zone: m_zones) {
					const auto l_statistics = l_zone.m_environment->statistics();
					std::cout << l_zone.m_name << ": " << l_zone.m_environment->agents_count()
							  << " wanderers, rejected " << l_statistics.m_rejected << " lost " << l_statistics.m_lost
							  << ", failed " << l_statistics.m_migrations_failed << ", unconfirmed "
							  << l_statistics.m_migrations_unconfirmed << std::endl;
				}
			}
			//! [statistics]

			// The factory of the channel, on the thread of the zone asked: an empty zone, connected, run, and every zone
			// given its neighbours again; a name taken here, or a program that ends, is refused with its reason
			void create(const std::string& p_name) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				if (m_ending) {
					throw std::runtime_error("the program ends");
				}
				if (std::ranges::any_of(
						m_zones, [&p_name](const Zone& p_zone) { return p_zone.m_live && p_zone.m_name == p_name; })) {
					throw std::runtime_error("a zone named " + p_name + " runs here");
				}
				cam::Environment& l_environment = open(p_name);
				if (const auto l_connected = l_environment.connect(); !l_connected) {
					m_zones.pop_back();
					throw std::runtime_error(l_connected.error().m_message);
				}
				give_neighbours();
				run(m_zones.back());
			}

			// The simulation of a zone, in the background
			void run(Zone& p_zone) {
				p_zone.m_run = p_zone.m_environment->start_in_background([this, &p_zone] { ended(p_zone); });
			}

			//! [disconnect]
			// Once the simulation of a zone has ended: stopped by the window (not by the end of the program, nor by its turns), it leaves the
			// namespace and the others take their neighbours again
			void ended(Zone& p_zone) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				if (!m_ending && m_turns == 0) {
					(void) p_zone.m_environment->disconnect();
					p_zone.m_live = false;
					give_neighbours();
				}
			}
			//! [disconnect]

			// The live zones in the order of the map: by their names, letter case aside
			std::vector<cam::Environment*> in_order() const {
				std::vector<std::pair<std::string, cam::Environment*>> l_named;
				for (const Zone& l_zone: m_zones) {
					if (l_zone.m_live) {
						std::string l_lower = l_zone.m_name;
						std::ranges::transform(l_lower, l_lower.begin(), [](const unsigned char p_letter) {
							return static_cast<char>(std::tolower(p_letter));
						});
						l_named.emplace_back(std::move(l_lower), l_zone.m_environment.get());
					}
				}
				std::ranges::sort(l_named);
				std::vector<cam::Environment*> l_order;
				l_order.reserve(l_named.size());
				for (const auto& [l_name, l_environment]: l_named) {
					l_order.push_back(l_environment);
				}
				return l_order;
			}

			// The zones beyond the sides of each live zone, as the window draws them: row by row, as many columns as rows
			// or one more; read by a wanderer when it goes through a side. A side with no zone beyond stays a wall
			void give_neighbours() {
				const std::vector<cam::Environment*> l_order = in_order();
				const std::size_t l_count = l_order.size();
				std::size_t l_columns = 1;
				while (l_columns * l_columns < l_count) {
					l_columns++;
				}
				for (std::size_t k = 0; k < l_count; k++) {
					Neighbours l_neighbours;
					if (k % l_columns > 0) {
						l_neighbours.m_beyond["left"] = l_order[k - 1]->id();
					}
					if (k % l_columns + 1 < l_columns && k + 1 < l_count) {
						l_neighbours.m_beyond["right"] = l_order[k + 1]->id();
					}
					if (k >= l_columns) {
						l_neighbours.m_beyond["up"] = l_order[k - l_columns]->id();
					}
					if (k + l_columns < l_count) {
						l_neighbours.m_beyond["down"] = l_order[k + l_columns]->id();
					}
					l_order[k]->change<Neighbours>(
						[l_neighbours](Neighbours& p_neighbours) { p_neighbours = l_neighbours; });
				}
			}

			const cam::NetworkConfig m_network;
			const int m_turns;
			// Guards the zones, their liveness and the end; a zone that ends, and the factory, take it
			std::mutex m_mutex;
			std::deque<Zone> m_zones;
			bool m_ending = false;
	};

}  // namespace wanderers
