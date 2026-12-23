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

// How to join an environment to others and to the outside (Environment.h), for what no example shows: each passage is
// quoted by the reference.

#include <doctest/doctest.h>

#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Facade.h>

namespace {

	using namespace std::chrono_literals;

	// The loopback of the process, in a namespace of its own: the simplest network, for every protocol the same calls
	cam::NetworkConfig loopback(const std::string& p_namespace) {
		return {.m_protocol = cam::Protocol::Loopback, .m_namespace = p_namespace};
	}

	//! [handlers]
	// Told, between two turns, of what happens on its network
	class Observatory final : public cam::Environment {
		public:
			std::vector<std::string> m_log;

			using Environment::Environment;

		protected:
			void on_environment_joined(const cam::transport::EnvironmentInfo& p_environment) override {
				m_log.push_back(p_environment.m_name + " joined");
			}

			void on_environment_left(const cam::transport::EnvironmentInfo& p_environment) override {
				m_log.push_back(p_environment.m_name + " left");
			}

			// The connection itself: connected, lost, found again
			void on_transport_event(const cam::transport::TransportEvent p_event) override {
				m_log.push_back(std::string("network ") + cam::transport::to_string(p_event));
			}

			// What could not leave: a message the network refused, an agent whose move failed
			void on_delivery_failure(const cam::transport::Error& p_error) override {
				m_log.push_back("failure: " + p_error.m_message);
			}
	};
	//! [handlers]

	class Rover final : public cam::Agent {
		public:
			explicit Rover(const std::string& p_name) : Agent(p_name) {}
	};

	// An adapter to a bus that needs nothing: see adapter.cpp for one that does something
	class Quiet final : public cam::Adapter {
		private:
			std::string m_name = "quiet";

		public:
			[[nodiscard]] const std::string& name() const override { return m_name; }
			cam::transport::Result<void> open(cam::AdapterContext&) override { return {}; }
			void close() override {}
			void receive(const cam::MessagePointer&) override {}
	};

} // namespace

TEST_CASE("the network of an environment, changed while it is offline") {
	//! [network]
	cam::Environment l_environment({.m_network = loopback("usages-first")});
	CHECK_FALSE(l_environment.is_connected());  // start() connects it, or connect() before

	cam::NetworkConfig l_network = l_environment.get_network();
	l_network.m_namespace = "usages-second";
	REQUIRE(l_environment.set_network(l_network));

	REQUIRE(l_environment.connect());
	CHECK(l_environment.is_connected());
	CHECK_FALSE(l_environment.set_network(loopback("usages-third")));  // connected: disconnect() first
	//! [network]
	REQUIRE(l_environment.disconnect());
}

TEST_CASE("an environment is told who joins and who leaves") {
	Observatory l_observatory({.m_turns = 2, .m_network = loopback("usages-handlers"), .m_stop_if_empty = true});
	REQUIRE(l_observatory.connect());
	{
		cam::Environment l_site({.m_network = loopback("usages-handlers"), .m_endpoint = {.m_name = "site"}});
		REQUIRE(l_site.connect());
		l_observatory.add<Rover>("rover");
		l_observatory.start();
	}
	l_observatory.continue_simulation(2);
	CHECK(l_observatory.m_log == std::vector<std::string>{"site joined", "site left"});
}

TEST_CASE("one environment reads another") {
	cam::Environment l_site({.m_network = loopback("usages-admin"), .m_stop_if_empty = false});
	l_site.add<Rover>("rover");
	REQUIRE(l_site.connect());
	std::thread l_site_thread(&cam::Environment::start, &l_site);

	cam::Environment l_office({.m_network = loopback("usages-admin"), .m_stop_if_empty = false});
	REQUIRE(l_office.connect());
	std::thread l_office_thread(&cam::Environment::start, &l_office);
	const auto l_until = std::chrono::steady_clock::now() + 10s;
	while (l_office.environments().empty() && std::chrono::steady_clock::now() < l_until) {
		std::this_thread::sleep_for(5ms);
	}

	//! [admin]
	// The id of the other one: here its own, in a real program one of environments()
	const std::string l_id = l_site.get_id();
	const auto l_answer = l_office.ask_environment(l_id, {{"cam-admin", 1}, {"op", "agents"}}, 5s).get();
	if (l_answer) {
		std::cout << l_answer.value()->as_json().dump(2) << std::endl;
	} else {
		std::cout << "no answer: " << l_answer.error().m_message << std::endl;
	}
	//! [admin]
	l_office.stop();
	l_office_thread.join();
	l_site.stop();
	l_site_thread.join();
	REQUIRE(l_answer);
	CHECK(l_answer.value()->as_json().dump().find("rover") != std::string::npos);
}

TEST_CASE("a transport of one's own, chosen by a factory") {
	std::vector<std::string> l_opened;
	//! [factory]
	cam::Environment l_environment({.m_network = loopback("usages-factory")});
	l_environment.set_transport_factory([&l_opened](const std::string& p_url, cam::transport::TransportConfig p_config)
											-> cam::transport::Result<std::shared_ptr<cam::transport::Transport>> {
		l_opened.push_back(p_url);
		// Return a transport of your own for the URL you handle, and leave the others to the library
		return cam::transport::open(p_url, std::move(p_config));
	});
	REQUIRE(l_environment.connect());
	//! [factory]
	CHECK(l_opened.size() == 1);
	REQUIRE(l_environment.disconnect());
}

TEST_CASE("the types that may arrive") {
	//! [accepted]
	// Only rovers may move here; without the list, every type of the catalogue may
	cam::Environment l_environment({.m_accepted_agent_types = std::vector<std::string>{}});
	CHECK_FALSE(l_environment.is_agent_type_registered("rover"));
	l_environment.register_agent_type<Rover>("rover");
	CHECK(l_environment.is_agent_type_registered("rover"));
	//! [accepted]
}

TEST_CASE("an adapter taken away") {
	//! [detach]
	cam::Environment l_environment;
	REQUIRE(l_environment.attach(std::make_shared<Quiet>()));
	REQUIRE(l_environment.detach("quiet"));        // by its name: it is closed
	CHECK_FALSE(l_environment.detach("quiet"));  // NotAttached
	//! [detach]
}
