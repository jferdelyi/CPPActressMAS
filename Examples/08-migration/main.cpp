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

// An agent leaves for another environment and takes its state with it. Two environments of one process, "home" and
// "island", see each other without any configuration (the loopback of the process). The traveller waits until it may
// move to the island, moves there with its souvenirs, gets a shell from the keeper, then sends a postcard home.

#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [move]
	class Traveller final : public cam::Agent {
		private:
			json m_souvenirs = json::array({"a map"});
			bool m_away = false;

		public:
			explicit Traveller(const std::string& p_name) : Agent(p_name) {}

			// What it carries: the destination builds it again and gives it this state before its setup
			[[nodiscard]] json save_state() const override { return {{"souvenirs", m_souvenirs}, {"away", m_away}}; }

			void load_state(const json& p_state) override {
				m_souvenirs = p_state.at("souvenirs");
				m_away = p_state.at("away").get<bool>();
			}

			// Run at home, then again on the island once it has arrived
			void setup() override {
				if (m_away) {
					cam::print(get_name(), ": arrived on the island with ", m_souvenirs.dump());
					send_by_name("keeper", "hello");
				}
			}

			// At home: leave as soon as the island is known
			void default_action() override {
				if (m_away) {
					return;
				}
				if (const auto l_island = find_environment("island")) {
					cam::print(get_name(), ": leaving home");
					m_away = move(*l_island).has_value();
				}
			}

			// The island refused it, or did not answer
			void move_failed(const cam::transport::Error& p_error) override {
				cam::print(get_name(), ": cannot leave, ", p_error.m_message);
				stop();
			}

			// On the island: the keeper's gift, then a postcard to the friend left at home
			void action(const cam::MessagePointer& p_message) override {
				m_souvenirs.push_back(p_message->as_text());
				cam::print(get_name(), ": now carries ", m_souvenirs.dump());
				// The other environments too
				send_by_name("friend", "greetings from the island", true, {.m_scope = cam::transport::Scope::Network});
				stop();
			}
	};
	//! [move]

	// Gives a shell to whoever says hello, then stops
	class Keeper final : public cam::Agent {
		public:
			explicit Keeper(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				cam::print(get_name(), ": ", p_message->as_text(), " from ", p_message->get_sender_name());
				send(p_message->get_sender(), "a shell");
				stop();
			}
	};

	// Waits at home for the postcard
	class Friend final : public cam::Agent {
		public:
			explicit Friend(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				cam::print(get_name(), ": postcard \"", p_message->as_text(), "\"");
				stop();
			}
	};

} // namespace

//! [name]
// The name under which the traveller travels: the destination builds it from that name. A type declared in an
// anonymous namespace has no name of its own; one declared elsewhere gets its qualified name from add<T>().
CAM_AGENT_TYPE(Traveller);
//! [name]

int main() {
	//! [environments]
	// Each environment announces its name to the others; neither is connected to a network
	cam::Environment l_home({.m_endpoint = {.m_name = "home"}});
	cam::Environment l_island({.m_endpoint = {.m_name = "island"}});
	l_home.add<Traveller>("traveller");
	l_home.add<Friend>("friend");
	l_island.add<Keeper>("keeper");

	// Both at once: an environment runs its turns until it has no agent left
	cam::Run l_run = l_island.start_in_background();
	l_home.start();
	l_run.wait();
	//! [environments]
	return 0;
}
