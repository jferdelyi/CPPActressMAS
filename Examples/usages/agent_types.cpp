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

// How to fill and read the catalogue of the agent types (AgentTypes.h): each passage is quoted by the reference.

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

// At global scope: their C++ names are stable from one program to another
class UsageWalker final : public cam::Agent {
	public:
		explicit UsageWalker(const std::string& p_name) : Agent(p_name) {}
};

class UsageDriver final : public cam::Agent {
	private:
		std::string m_car;

	public:
		UsageDriver(const std::string& p_name, std::string p_car) : Agent(p_name), m_car(std::move(p_car)) {}
		[[nodiscard]] const std::string& car() const { return m_car; }
};

class UsagePilot final : public cam::Agent {
	private:
		int m_licence;

	public:
		UsagePilot(const std::string& p_name, const int p_licence) : Agent(p_name), m_licence(p_licence) {}
		[[nodiscard]] int licence() const { return m_licence; }
};

TEST_CASE("a type that arrives here without ever being added") {
	//! [catalogue]
	// This program hosts no walker of its own, but walkers move to it
	cam::AgentTypes::catalogue<UsageWalker>();
	CHECK(cam::AgentTypes::name_of(typeid(UsageWalker)) == "UsageWalker");

	const auto l_names = cam::AgentTypes::names();  // every type this program can receive
	CHECK(std::find(l_names.begin(), l_names.end(), "UsageWalker") != l_names.end());
	//! [catalogue]
}

TEST_CASE("a type built from more than its name") {
	//! [add]
	// What an arriving driver is built with; load_state() then gives it its own fields back
	cam::AgentTypes::add(
		typeid(UsageDriver), "driver",
		[](const std::string& p_name) { return std::make_shared<UsageDriver>(p_name, "no car yet"); }, true);

	const cam::AgentTypes::Factory l_factory = cam::AgentTypes::factory_of("driver");
	REQUIRE(l_factory);  // empty for a name nobody gave
	const cam::AgentPointer l_driver = l_factory("ada");
	CHECK(l_driver->get_name() == "ada");
	//! [add]
	CHECK(std::dynamic_pointer_cast<UsageDriver>(l_driver)->car() == "no car yet");
}

TEST_CASE("the same, under the C++ name of the type") {
	//! [add_automatic]
	cam::AgentTypes::add_automatic(typeid(UsagePilot),
								   [](const std::string& p_name) { return std::make_shared<UsagePilot>(p_name, 0); });
	CHECK(cam::AgentTypes::name_of(typeid(UsagePilot)) == "UsagePilot");
	//! [add_automatic]
	const auto l_pilot = std::dynamic_pointer_cast<UsagePilot>(cam::AgentTypes::factory_of("UsagePilot")("eve"));
	REQUIRE(l_pilot);
	CHECK(l_pilot->licence() == 0);
}
