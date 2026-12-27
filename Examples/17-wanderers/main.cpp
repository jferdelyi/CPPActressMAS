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

// The host of the wanderers (no C# original): wandering agents (Wanderer.hpp) in environments of one program
// (Zones.hpp), that the window beside this file (cam-wanderers) draws and moves from one environment to another by drag
// and drop, through the administration channel (docs/ADMIN.md).
//   Wanderers [--turns N] [--scenario <file>] [namespace [zenoh <port>]]
// The namespace wanderers on the loopback of the machine by default, or the Zenoh peer that listens on
// 127.0.0.1:<port>; with a scenario file (the window saves one), its environments and their wanderers, each from its
// saved state, instead of the four zones; "ready" once the environments are connected; until the standard input closes,
// or for N turns; then the wanderers of each zone and the counters of its transport. A file that cannot be read, or
// that is not a scenario of wanderers, is said on the error output, with the exit code 2, before any environment opens.

#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <transport/all/Transports.h>

#include "Wanderer.hpp"
#include "Zones.hpp"

namespace {

	using namespace wanderers;

	struct Options {
			int m_turns = 0;
			std::optional<std::string> m_scenario;
			cam::NetworkConfig m_network{.m_protocol = cam::Protocol::Loopback, .m_namespace = "wanderers"};
	};

	// Nothing when the command line is badly written
	std::optional<Options> read(std::vector<std::string> p_arguments) {
		Options l_options;
		while (!p_arguments.empty() && p_arguments[0].starts_with("--")) {
			if (p_arguments.size() >= 2 && p_arguments[0] == "--turns") {
				l_options.m_turns = std::stoi(p_arguments[1]);
			} else if (p_arguments.size() >= 2 && p_arguments[0] == "--scenario") {
				l_options.m_scenario = p_arguments[1];
			} else {
				return std::nullopt;
			}
			p_arguments.erase(p_arguments.begin(), p_arguments.begin() + 2);
		}
		const bool l_zenoh = p_arguments.size() == 3 && p_arguments[1] == "zenoh";
		if (l_options.m_turns < 0 || (p_arguments.size() > 1 && !l_zenoh)) {
			return std::nullopt;
		}
		if (!p_arguments.empty()) {
			l_options.m_network.m_namespace = p_arguments[0];
		}
		if (l_zenoh) {
			l_options.m_network.m_protocol = cam::Protocol::Zenoh;
			l_options.m_network.m_port = static_cast<std::uint16_t>(std::stoi(p_arguments[2]));
		}
		return l_options;
	}

	// A zone and its wanderers
	void open(Zones& p_zones, const ZonePlan& p_plan) {
		cam::Environment& l_zone = p_zones.open(p_plan.m_name);
		for (const auto& [l_name, l_state]: p_plan.m_wanderers) {
			const auto l_wanderer = std::make_shared<Wanderer>(l_name);
			// Its saved state before it is added, as a wanderer that arrives: it starts where the file put it
			if (l_state) {
				l_wanderer->load_state(*l_state);
			}
			l_zone.add(l_wanderer);
		}
	}

	int refuse(const std::string& p_reason) {
		std::cerr << "Wanderers: " << p_reason << std::endl;
		return 2;
	}

}  // namespace

int main(int argc, char** argv) {
	cam::transports::enable_all();  // the network transports of this build
	const std::optional<Options> l_options = read({argv + 1, argv + argc});
	if (!l_options) {
		std::cerr << "usage: Wanderers [--turns N] [--scenario <file>] [namespace [zenoh <port>]]" << std::endl;
		return 2;
	}
	std::vector<ZonePlan> l_plans;
	try {
		l_plans = l_options->m_scenario ? zones_of(*l_options->m_scenario) : four_zones();
	} catch (const std::runtime_error& p_error) {
		return refuse(p_error.what());
	} catch (const cam::json::exception& p_error) {
		return refuse(*l_options->m_scenario + " is not a scenario: " + p_error.what());
	}

	Zones l_zones(l_options->m_network, l_options->m_turns);
	try {
		for (const ZonePlan& l_plan: l_plans) {
			open(l_zones, l_plan);
		}
	} catch (const std::invalid_argument& p_error) {
		return refuse(p_error.what());
	} catch (const cam::json::exception& p_error) {
		// A saved state is read when its wanderer takes it: only a scenario file gives one
		return refuse(*l_options->m_scenario + " is not a scenario: " + p_error.what());
	}
	if (!l_zones.start()) {
		return 1;
	}
	std::cout << "ready" << std::endl;
	l_zones.finish();
	return 0;
}
