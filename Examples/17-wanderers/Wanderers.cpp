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

// The host of the wanderers (no C# original): wandering agents in environments of one program, by default four, zone-1
// to zone-4, that the window of the wanderers (cam-wanderers, beside this file) draws and moves from one environment to
// another by drag and drop, through the administration channel (docs/ADMIN.md). Each wanderer walks in its square, x
// and y from 0 to 1, a step per turn, and publishes its position (observables x and y) and its walls (observable walls,
// "open" or "closed"); its state (x, y, heading, walls) travels with it, so a moved wanderer goes on from the same
// place in its new environment.
// The window sends it three messages:
//   {"place": {"x": 0.8, "y": 0.25}}  where it was dropped: it goes on from there;
//   {"hold": {"x": 0.42, "y": 0.6}}   where the pointer found it: it stands there, still, until half a second after the
//                                     last one, even if the window is gone;
//   {"walls": "open"}                 its walls open, or "closed": a side that gives onto another zone lets it go on
//                                     there by itself (Agent::move), on the facing side, the same heading.
// The zones lie as the window draws them, row by row in the order of their names, as many columns as rows or one more:
// zone-1 and zone-2 above, zone-3 and zone-4 below; the outer sides stay walls. Wanderer is a registered type: the
// window adds more. The window also creates a zone, empty, and stops one, through the channel: a stopped zone leaves
// the namespace, and the neighbours follow the zones that remain.
//   Wanderers [--turns N] [--scenario <file>] [namespace [zenoh <port>]]
// The namespace wanderers on the loopback of the machine by default, or the Zenoh peer that listens on
// 127.0.0.1:<port>; with a scenario file (the window saves one), its environments and their wanderers, each from its
// saved state, instead of the four zones; "ready" once the environments are connected; until the standard input closes,
// or for N turns; then the wanderers of each zone and the counters of its transport. A file that cannot be read, or
// that is not a scenario of wanderers, is said on the error output, with the exit code 2, before any environment opens.

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <transport/all/Transports.h>

namespace {

	// Walks in its square, a step per turn, turning a little at random and bouncing on the sides; with its walls open, a
	// side that gives onto another zone lets it go on there.
	class Wanderer final : public cam::Agent {
		private:
			static constexpr double STEP = 0.01;
			static constexpr double TURN = 0.3;
			// How long it stands still after the last message that holds it
			static constexpr std::chrono::milliseconds HOLD_FOR{500};

			// On its way to the next zone: where it arrives there, and its heading if the move fails (a wall after all)
			struct Crossing {
					double m_x;
					double m_y;
					double m_heading_back;
			};

			// Its own generator, seeded from its name: no state shared with the other agents, which run in parallel
			std::mt19937 m_random;
			double m_x;
			double m_y;
			double m_heading;
			bool m_open = false;
			std::chrono::steady_clock::time_point m_held_until;
			std::optional<Crossing> m_crossing;

			// Rounded to 4 decimals: the window reads every position several times a second
			static double rounded(const double p_value) { return std::round(p_value * 10000.0) / 10000.0; }

			void publish() {
				(*m_observables)["x"] = rounded(m_x);
				(*m_observables)["y"] = rounded(m_y);
				(*m_observables)["walls"] = m_open ? "open" : "closed";
			}

			// The number of an object at a key, from 0 to 1, or the value kept when it has none
			static double unit_at(const json& p_object, const char* p_key, const double p_kept) {
				const auto l_value = p_object.find(p_key);
				return l_value != p_object.end() && l_value->is_number() ? std::clamp(l_value->get<double>(), 0.0, 1.0)
																		 : p_kept;
			}

			// A place sent by the window, {"x": 0.8, "y": 0.25}
			void set_place(const json& p_place) {
				m_x = unit_at(p_place, "x", m_x);
				m_y = unit_at(p_place, "y", m_y);
				publish();
			}

			// Goes on into the zone beyond a side ("left", "right", "up", "down"), when its walls are open and its
			// environment has one there (data "neighbours"): it arrives at (x, y). False when the side stays a wall.
			bool cross(const char* p_side, const double p_x, const double p_y, const double p_heading_back) {
				if (!m_open) {
					return false;
				}
				const auto l_neighbours = get_environment()->get_global_data("neighbours");
				if (!l_neighbours || !l_neighbours->contains(p_side) || !(*l_neighbours)[p_side].is_string()) {
					return false;
				}
				// Known before the move: its state, the place where it arrives, is saved for the journey
				m_crossing = Crossing{p_x, p_y, p_heading_back};
				if (!move((*l_neighbours)[p_side].get<std::string>())) {
					m_crossing.reset();
					return false;
				}
				// Seen on the side it leaves until it arrives
				m_x = std::clamp(m_x, 0.0, 1.0);
				m_y = std::clamp(m_y, 0.0, 1.0);
				publish();
				return true;
			}

		public:
			explicit Wanderer(const std::string& p_name) :
					Agent(p_name, true),
					m_random(static_cast<std::uint32_t>(std::hash<std::string>{}(p_name))),
					m_x(std::uniform_real_distribution<double>(0.1, 0.9)(m_random)),
					m_y(std::uniform_real_distribution<double>(0.1, 0.9)(m_random)),
					m_heading(std::uniform_real_distribution<double>(0.0, 2.0 * std::numbers::pi)(m_random)) {}

			void setup() override { publish(); }

			void default_action() override {
				// Still here after it set off for the next zone: the move failed, the side was a wall after all
				if (m_crossing) {
					m_heading = m_crossing->m_heading_back;
					m_crossing.reset();
				}
				// Held by the window: it stands where it was put
				if (std::chrono::steady_clock::now() < m_held_until) {
					return;
				}
				m_heading += std::uniform_real_distribution<double>(-TURN, TURN)(m_random);
				m_x += STEP * std::cos(m_heading);
				m_y += STEP * std::sin(m_heading);
				// A side lets it go on into the zone beyond, or sends it back as a ball off a wall
				if (m_x < 0.0 || m_x > 1.0) {
					if (cross(m_x < 0.0 ? "left" : "right", m_x < 0.0 ? m_x + 1.0 : m_x - 1.0,
							  std::clamp(m_y, 0.0, 1.0), std::numbers::pi - m_heading)) {
						return;
					}
					m_x = std::clamp(m_x < 0.0 ? -m_x : 2.0 - m_x, 0.0, 1.0);
					m_heading = std::numbers::pi - m_heading;
				}
				if (m_y < 0.0 || m_y > 1.0) {
					if (cross(m_y < 0.0 ? "up" : "down", m_x, m_y < 0.0 ? m_y + 1.0 : m_y - 1.0, -m_heading)) {
						return;
					}
					m_y = std::clamp(m_y < 0.0 ? -m_y : 2.0 - m_y, 0.0, 1.0);
					m_heading = -m_heading;
				}
				publish();
			}

			// The messages of the window: its place, a hold, its walls (above); any other message is let go
			void action(const cam::MessagePointer& p_message) override {
				const json& l_content = p_message->as_json();
				if (const auto l_place = l_content.find("place"); l_place != l_content.end() && l_place->is_object()) {
					set_place(*l_place);
				}
				if (const auto l_hold = l_content.find("hold"); l_hold != l_content.end() && l_hold->is_object()) {
					set_place(*l_hold);
					m_held_until = std::chrono::steady_clock::now() + HOLD_FOR;
				}
				if (const auto l_walls = l_content.find("walls");
					l_walls != l_content.end() && (*l_walls == "open" || *l_walls == "closed")) {
					m_open = *l_walls == "open";
					publish();
				}
			}

			// On its way to the next zone, the place where it arrives there
			[[nodiscard]] json save_state() const override {
				const double l_x = m_crossing ? m_crossing->m_x : m_x;
				const double l_y = m_crossing ? m_crossing->m_y : m_y;
				return {{"x", l_x}, {"y", l_y}, {"heading", m_heading}, {"walls", m_open ? "open" : "closed"}};
			}

			// A state given by the window may lack a field: what it lacks keeps the value drawn at construction, the
			// walls closed. Published at once: on arrival, the observables it carried say the side it left until its
			// setup
			void load_state(const json& p_state) override {
				m_x = std::clamp(p_state.value("x", m_x), 0.0, 1.0);
				m_y = std::clamp(p_state.value("y", m_y), 0.0, 1.0);
				m_heading = p_state.value("heading", m_heading);
				const auto l_walls = p_state.find("walls");
				m_open = l_walls != p_state.end() && *l_walls == "open";
				publish();
			}
	};

	// Runs until the standard input closes.
	void wait_for_the_end_of_input() {
		for (std::string l_line; std::getline(std::cin, l_line);) {}
	}

	// A zone to open: its name, and its wanderers, each with the state it starts from (none: drawn from its name)
	struct ZonePlan {
			std::string m_name;
			std::vector<std::pair<std::string, std::optional<json>>> m_wanderers;
	};

	// Four zones, three wanderers each
	std::vector<ZonePlan> four_zones() {
		std::vector<ZonePlan> l_zones;
		for (int i = 1; i <= 4; i++) {
			ZonePlan& l_zone = l_zones.emplace_back(ZonePlan{"zone-" + std::to_string(i), {}});
			for (int j = 1; j <= 3; j++) {
				l_zone.m_wanderers.emplace_back("wanderer-" + std::to_string(3 * (i - 1) + j), std::nullopt);
			}
		}
		return l_zones;
	}

	// The zones of a scenario file, version 1, as the window saves it: a file that cannot be read, of another version
	// or with an agent of another type throws std::runtime_error; a file that is not a scenario, json::exception
	std::vector<ZonePlan> zones_of(const std::string& p_path) {
		std::ifstream l_file(p_path);
		if (!l_file) {
			throw std::runtime_error("cannot read the scenario " + p_path);
		}
		const json l_scenario = json::parse(l_file);
		if (const int l_version = l_scenario.at("cam-scenario"); l_version != 1) {
			throw std::runtime_error(p_path + ": version " + std::to_string(l_version) +
									 " unknown, this program reads version 1");
		}
		std::vector<ZonePlan> l_zones;
		for (const json& l_environment: l_scenario.at("environments")) {
			ZonePlan& l_zone = l_zones.emplace_back(ZonePlan{l_environment.at("name").get<std::string>(), {}});
			if (std::ranges::count(l_zones, l_zone.m_name, &ZonePlan::m_name) > 1) {
				throw std::runtime_error(p_path + ": two environments named " + l_zone.m_name);
			}
			for (const json& l_agent: l_environment.value("agents", json::array())) {
				if (const std::string l_type = l_agent.at("type"); l_type != "Wanderer") {
					throw std::runtime_error(p_path + ": unknown agent type " + l_type +
											 ", this program builds Wanderer");
				}
				const auto l_state = l_agent.find("saved_state");
				l_zone.m_wanderers.emplace_back(l_agent.at("name").get<std::string>(),
												l_state != l_agent.end() ? std::optional<json>(*l_state)
																		 : std::nullopt);
			}
		}
		return l_zones;
	}

	// The zones of the program, each run in its thread: those it opens, and those the window creates through the
	// channel ("create", docs/ADMIN.md), empty. A zone the window stops ("stop") leaves the namespace, and the others
	// take their neighbours again.
	class Zones {
		public:
			Zones(cam::NetworkConfig p_network, const int p_turns) :
					m_network(std::move(p_network)),
					m_turns(p_turns) {}

			// A zone, not connected yet: the settings of every zone, emptied by the moves it keeps running
			cam::Environment& open(const std::string& p_name) {
				Zone& l_zone = m_zones.emplace_back(p_name, std::make_unique<cam::Environment>(cam::EnvironmentConfig{
																.m_turns = m_turns,
																.m_mode = cam::EnvironmentMasMode::Parallel,
																.m_delay_after_turn = 50,
																.m_network = m_network,
																.m_endpoint = {.m_name = p_name},
																.m_stop_if_empty = false}));
				l_zone.m_environment->register_agent_type<Wanderer>("Wanderer");
				l_zone.m_environment->set_environment_factory([this](const std::string& p_zone) { create(p_zone); });
				return *l_zone.m_environment;
			}

			// The neighbours given, each zone connected, then run: false, said on the error output, when one cannot connect.
			// Connected before "ready": a tool that looks then finds them all
			bool start() {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				give_neighbours();
				for (const Zone& l_zone: m_zones) {
					if (const auto l_connected = l_zone.m_environment->connect(); !l_connected) {
						std::cerr << "cannot connect: " << l_connected.error().m_message << std::endl;
						return false;
					}
				}
				for (Zone& l_zone: m_zones) {
					l_zone.m_thread = std::thread(&Zones::run, this, std::ref(l_zone));
				}
				return true;
			}

			// Until the standard input closes, or for the turns asked; then the wanderers of each zone, a stopped one too,
			// the messages its transport refused or lost, its failed moves, and the wanderers that left it without the
			// proof that they started elsewhere (a stop settles every move under way)
			void finish() {
				if (m_turns == 0) {
					wait_for_the_end_of_input();
					const std::lock_guard<std::mutex> l_lock(m_mutex);
					m_ending = true;
					for (const Zone& l_zone: m_zones) {
						l_zone.m_environment->stop();
					}
				}
				// Joined one at a time, outside the lock that a zone takes when it ends; the last one closes the creations
				for (std::size_t i = 0;; i++) {
					std::thread l_thread;
					{
						const std::lock_guard<std::mutex> l_lock(m_mutex);
						if (i == m_zones.size()) {
							m_ending = true;
							break;
						}
						l_thread = std::move(m_zones[i].m_thread);
					}
					l_thread.join();
				}
				for (const Zone& l_zone: m_zones) {
					const auto l_statistics = l_zone.m_environment->statistics();
					std::cout << l_zone.m_name << ": " << l_zone.m_environment->agents_count()
							  << " wanderers, rejected " << l_statistics.m_rejected << " lost " << l_statistics.m_lost
							  << ", failed " << l_statistics.m_migrations_failed << ", unconfirmed "
							  << l_statistics.m_migrations_unconfirmed << std::endl;
				}
			}

		private:
			struct Zone {
					Zone(std::string p_name, std::unique_ptr<cam::Environment> p_environment) :
							m_name(std::move(p_name)),
							m_environment(std::move(p_environment)) {}
					std::string m_name;
					std::unique_ptr<cam::Environment> m_environment;
					std::thread m_thread;
					bool m_live = true;
			};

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
				m_zones.back().m_thread = std::thread(&Zones::run, this, std::ref(m_zones.back()));
			}

			// The simulation of a zone; stopped by the window (not by the end of the program, nor by its turns), it leaves the
			// namespace and the others take their neighbours again
			void run(Zone& p_zone) {
				p_zone.m_environment->start();
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				if (!m_ending && m_turns == 0) {
					(void) p_zone.m_environment->disconnect();
					p_zone.m_live = false;
					give_neighbours();
				}
			}

			// The zones beyond the sides of each live zone, as the window draws them: in the order of their names, letter case
			// aside, row by row, as many columns as rows or one more; read by a wanderer when it goes through a side. A side
			// with no zone beyond stays a wall
			void give_neighbours() {
				std::vector<std::pair<std::string, cam::Environment*>> l_order;
				for (const Zone& l_zone: m_zones) {
					if (l_zone.m_live) {
						std::string l_lower = l_zone.m_name;
						std::ranges::transform(l_lower, l_lower.begin(), [](const unsigned char p_letter) {
							return static_cast<char>(std::tolower(p_letter));
						});
						l_order.emplace_back(std::move(l_lower), l_zone.m_environment.get());
					}
				}
				std::ranges::sort(l_order);
				const std::size_t l_count = l_order.size();
				std::size_t l_columns = 1;
				while (l_columns * l_columns < l_count) {
					l_columns++;
				}
				const auto l_id = [&l_order](const std::size_t p_rank) { return l_order[p_rank].second->get_id(); };
				for (std::size_t k = 0; k < l_count; k++) {
					json l_neighbours = json::object();
					if (k % l_columns > 0) {
						l_neighbours["left"] = l_id(k - 1);
					}
					if (k % l_columns + 1 < l_columns && k + 1 < l_count) {
						l_neighbours["right"] = l_id(k + 1);
					}
					if (k >= l_columns) {
						l_neighbours["up"] = l_id(k - l_columns);
					}
					if (k + l_columns < l_count) {
						l_neighbours["down"] = l_id(k + l_columns);
					}
					l_order[k].second->set_global_data("neighbours", l_neighbours);
				}
			}

			const cam::NetworkConfig m_network;
			const int m_turns;
			// Guards the zones, their liveness and the end; a zone that ends, and the factory, take it
			std::mutex m_mutex;
			std::deque<Zone> m_zones;
			bool m_ending = false;
	};

}  // namespace

int main(int argc, char** argv) {
	cam::transports::enable_all();  // the network transports of this build
	std::vector<std::string> l_arguments(argv + 1, argv + argc);
	int l_turns = 0;
	std::optional<std::string> l_scenario;
	bool l_unknown_option = false;
	while (!l_unknown_option && !l_arguments.empty() && l_arguments[0].starts_with("--")) {
		if (l_arguments.size() >= 2 && l_arguments[0] == "--turns") {
			l_turns = std::stoi(l_arguments[1]);
		} else if (l_arguments.size() >= 2 && l_arguments[0] == "--scenario") {
			l_scenario = l_arguments[1];
		} else {
			l_unknown_option = true;
			continue;
		}
		l_arguments.erase(l_arguments.begin(), l_arguments.begin() + 2);
	}
	const bool l_zenoh = l_arguments.size() == 3 && l_arguments[1] == "zenoh";
	if (l_unknown_option || l_turns < 0 || (l_arguments.size() > 1 && !l_zenoh)) {
		std::cerr << "usage: Wanderers [--turns N] [--scenario <file>] [namespace [zenoh <port>]]" << std::endl;
		return 2;
	}
	std::vector<ZonePlan> l_plans;
	try {
		l_plans = l_scenario ? zones_of(*l_scenario) : four_zones();
	} catch (const std::runtime_error& p_error) {
		std::cerr << "Wanderers: " << p_error.what() << std::endl;
		return 2;
	} catch (const json::exception& p_error) {
		std::cerr << "Wanderers: " << *l_scenario << " is not a scenario: " << p_error.what() << std::endl;
		return 2;
	}
	cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback,
								 .m_namespace = l_arguments.empty() ? "wanderers" : l_arguments[0]};
	if (l_zenoh) {
		l_network.m_protocol = cam::Protocol::Zenoh;
		l_network.m_port = static_cast<std::uint16_t>(std::stoi(l_arguments[2]));
	}

	Zones l_zones(l_network, l_turns);
	try {
		for (const ZonePlan& l_plan: l_plans) {
			cam::Environment& l_zone = l_zones.open(l_plan.m_name);
			for (const auto& [l_name, l_state]: l_plan.m_wanderers) {
				if (!l_state) {
					l_zone.add<Wanderer>(l_name);
					continue;
				}
				// Built, then its saved state, as a wanderer that arrives: it starts where the file put it
				const auto l_wanderer = std::make_shared<Wanderer>(l_name);
				l_wanderer->load_state(*l_state);
				l_zone.add(l_wanderer);
			}
		}
	} catch (const std::invalid_argument& p_error) {
		std::cerr << "Wanderers: " << p_error.what() << std::endl;
		return 2;
	}
	if (!l_zones.start()) {
		return 1;
	}
	std::cout << "ready" << std::endl;
	l_zones.finish();
	return 0;
}
