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

// The host of the toy (no C# original): wandering agents in four environments of one program, zone-1 to zone-4, that
// the window of the toy (cam-toy, beside this file) draws and moves from one environment to another by drag and drop,
// through the administration channel (docs/ADMIN.md). Each wanderer walks in its square, x and y from 0 to 1, a step
// per turn, and publishes its position (observables x and y); its state (x, y, heading) travels with it, so a moved
// wanderer goes on from the same place in its new environment, unless it is sent another place: the toy sends where
// it was dropped, {"place": {"x": 0.8, "y": 0.25}}. Wanderer is a registered type: the toy adds more.
//   Wanderers [--turns N] [namespace [zenoh <port>]]
// The namespace toy on the loopback of the machine by default, or the Zenoh peer that listens on 127.0.0.1:<port>;
// "ready" once the four environments are connected; until the standard input closes, or for N turns; then the wanderers
// of each zone and the counters of its transport.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <Environment.h>

namespace {

	// Walks in its square, a step per turn, turning a little at random and bouncing on the sides.
	class Wanderer final : public cam::Agent {
		private:
			static constexpr double STEP = 0.01;
			static constexpr double TURN = 0.3;

			// Its own generator, seeded from its name: no state shared with the other agents, which run in parallel
			std::mt19937 m_random;
			double m_x;
			double m_y;
			double m_heading;

			// Rounded to 4 decimals: the toy reads every position several times a second
			static double rounded(const double p_value) {
				return std::round(p_value * 10000.0) / 10000.0;
			}

			void publish() {
				(*m_observables)["x"] = rounded(m_x);
				(*m_observables)["y"] = rounded(m_y);
			}

			// The number of an object at a key, from 0 to 1, or the value kept when it has none
			static double unit_at(const json& p_object, const char* p_key, const double p_kept) {
				const auto l_value = p_object.find(p_key);
				return l_value != p_object.end() && l_value->is_number() ? std::clamp(l_value->get<double>(), 0.0, 1.0) : p_kept;
			}

		public:
			explicit Wanderer(const std::string& p_name) :
					Agent(p_name, true),
					m_random(static_cast<std::uint32_t>(std::hash<std::string>{}(p_name))),
					m_x(std::uniform_real_distribution<double>(0.1, 0.9)(m_random)),
					m_y(std::uniform_real_distribution<double>(0.1, 0.9)(m_random)),
					m_heading(std::uniform_real_distribution<double>(0.0, 2.0 * std::numbers::pi)(m_random)) {}

			void setup() override {
				publish();
			}

			void default_action() override {
				m_heading += std::uniform_real_distribution<double>(-TURN, TURN)(m_random);
				m_x += STEP * std::cos(m_heading);
				m_y += STEP * std::sin(m_heading);
				// A side sends it back, as a ball off a wall
				if (m_x < 0.0 || m_x > 1.0) {
					m_x = std::clamp(m_x < 0.0 ? -m_x : 2.0 - m_x, 0.0, 1.0);
					m_heading = std::numbers::pi - m_heading;
				}
				if (m_y < 0.0 || m_y > 1.0) {
					m_y = std::clamp(m_y < 0.0 ? -m_y : 2.0 - m_y, 0.0, 1.0);
					m_heading = -m_heading;
				}
				publish();
			}

			// Its place sent by the toy, where it was dropped: {"place": {"x": 0.8, "y": 0.25}}; any other message is let go
			void action(const cam::MessagePointer& p_message) override {
				const json& l_content = p_message->as_json();
				const auto l_place = l_content.find("place");
				if (l_place == l_content.end() || !l_place->is_object()) {
					return;
				}
				m_x = unit_at(*l_place, "x", m_x);
				m_y = unit_at(*l_place, "y", m_y);
				publish();
			}

			[[nodiscard]] json save_state() const override {
				return {{"x", m_x}, {"y", m_y}, {"heading", m_heading}};
			}

			// A state given by the toy may lack a field: what it lacks keeps the value drawn at construction
			void load_state(const json& p_state) override {
				m_x = std::clamp(p_state.value("x", m_x), 0.0, 1.0);
				m_y = std::clamp(p_state.value("y", m_y), 0.0, 1.0);
				m_heading = p_state.value("heading", m_heading);
			}
	};

	// Runs until the standard input closes.
	void wait_for_the_end_of_input() {
		for (std::string l_line; std::getline(std::cin, l_line);) {
		}
	}

} // namespace

int main(int argc, char** argv) {
	std::vector<std::string> l_arguments(argv + 1, argv + argc);
	int l_turns = 0;
	if (l_arguments.size() >= 2 && l_arguments[0] == "--turns") {
		l_turns = std::stoi(l_arguments[1]);
		l_arguments.erase(l_arguments.begin(), l_arguments.begin() + 2);
	}
	const bool l_zenoh = l_arguments.size() == 3 && l_arguments[1] == "zenoh";
	if (l_turns < 0 || (l_arguments.size() > 1 && !l_zenoh)) {
		std::cerr << "usage: Wanderers [--turns N] [namespace [zenoh <port>]]" << std::endl;
		return 2;
	}
	cam::NetworkConfig l_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = l_arguments.empty() ? "toy" : l_arguments[0]};
	if (l_zenoh) {
		l_network.m_protocol = cam::Protocol::Zenoh;
		l_network.m_port = static_cast<std::uint16_t>(std::stoi(l_arguments[2]));
	}

	// Four environments, three wanderers each; an environment emptied by the moves keeps running
	std::vector<std::unique_ptr<cam::Environment>> l_zones;
	std::vector<std::string> l_names;
	for (int i = 1; i <= 4; i++) {
		const std::string& l_name = l_names.emplace_back("zone-" + std::to_string(i));
		auto& l_zone = l_zones.emplace_back(std::make_unique<cam::Environment>(cam::EnvironmentConfig{
				.m_turns = l_turns, .m_mode = cam::EnvironmentMasMode::Parallel, .m_delay_after_turn = 50, .m_network = l_network,
				.m_endpoint = {.m_name = l_name}, .m_stop_if_empty = false}));
		l_zone->register_agent_type<Wanderer>("Wanderer");
		for (int j = 1; j <= 3; j++) {
			l_zone->add<Wanderer>("wanderer-" + std::to_string(3 * (i - 1) + j));
		}
	}
	// Connected before "ready": a tool that looks then finds the four of them
	for (const auto& l_zone: l_zones) {
		if (const auto l_connected = l_zone->connect(); !l_connected) {
			std::cerr << "cannot connect: " << l_connected.error().m_message << std::endl;
			return 1;
		}
	}
	std::vector<std::thread> l_simulations;
	for (const auto& l_zone: l_zones) {
		l_simulations.emplace_back(&cam::Environment::start, l_zone.get());
	}
	std::cout << "ready" << std::endl;
	if (l_turns == 0) {
		wait_for_the_end_of_input();
		for (const auto& l_zone: l_zones) {
			l_zone->stop();
		}
	}
	for (auto& l_simulation: l_simulations) {
		l_simulation.join();
	}
	// The wanderers of each zone, and the messages its transport refused or lost
	for (std::size_t i = 0; i < l_zones.size(); i++) {
		const auto l_statistics = l_zones[i]->statistics();
		std::cout << l_names[i] << ": " << l_zones[i]->agents_count() << " wanderers, rejected " << l_statistics.m_rejected << " lost "
				  << l_statistics.m_lost << std::endl;
	}
	return 0;
}
