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

// An interaction protocol: the contract net. A manager calls for proposals (cfp) on a task; each contractor proposes
// a price or refuses; once every contractor answered, the manager accepts the cheapest proposal and rejects the others;
// the winner does the task and informs the manager. The performative of each message travels in its JSON content.
// The contractors answer in the same turn, from several threads: only the manager prints, once it has all the answers.

#include <cstddef>
#include <iostream>
#include <map>
#include <optional>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	constexpr std::size_t s_contractors = 3;

	//! [manager]
	class Manager final : public cam::Agent {
		private:
			std::map<std::string, std::optional<int>> m_answers;  // by name: a price, or nothing for a refusal
			std::map<std::string, cam::AgentId> m_ids;

			void decide() {
				std::optional<std::string> l_best;
				int l_best_price = 0;
				for (const auto& [l_name, l_price]: m_answers) {
					std::cout << l_name << (l_price ? " proposes " + std::to_string(*l_price) : " refuses")
							  << std::endl;
					if (l_price && (!l_best || *l_price < l_best_price)) {
						l_best = l_name;
						l_best_price = *l_price;
					}
				}
				for (const auto& [l_name, l_price]: m_answers) {
					if (!l_price) {
						continue;
					}
					const bool l_accepted = l_name == l_best;
					send(m_ids[l_name], json{{"performative", l_accepted ? "accept-proposal" : "reject-proposal"}});
					std::cout << (l_accepted ? "accept " : "reject ") << l_name << std::endl;
				}
			}

		public:
			explicit Manager(const std::string& p_name) : Agent(p_name) {}

			void setup() override {
				std::cout << "cfp: carry 12 t to the port" << std::endl;
				send_by_fragment_name("contractor-", json{{"performative", "cfp"}, {"task", "carry 12 t to the port"}},
									  false);
			}

			void action(const cam::MessagePointer& p_message) override {
				const json& l_content = p_message->as_json();
				const std::string l_performative = l_content["performative"].get<std::string>();
				if (l_performative == "inform") {
					std::cout << p_message->get_sender_name() << ": " << l_content["result"].get<std::string>()
							  << std::endl;
					stop();
					return;
				}
				m_ids[p_message->get_sender_name()] = p_message->get_sender();
				m_answers[p_message->get_sender_name()] =
					l_performative == "propose" ? std::optional<int>(l_content["price"].get<int>()) : std::nullopt;
				if (m_answers.size() == s_contractors) {
					decide();
				}
			}
	};
	//! [manager]

	//! [contractor]
	// Proposes its price, or refuses without one; does the task once its proposal is accepted
	class Contractor final : public cam::Agent {
		private:
			std::optional<int> m_price;

		public:
			Contractor(const std::string& p_name, const std::optional<int> p_price) : Agent(p_name), m_price(p_price) {}

			void action(const cam::MessagePointer& p_message) override {
				const std::string l_performative = p_message->as_json()["performative"].get<std::string>();
				if (l_performative == "cfp") {
					send(p_message->get_sender(), m_price ? json{{"performative", "propose"}, {"price", *m_price}}
														  : json{{"performative", "refuse"}});
					if (!m_price) {
						stop();  // nothing more is coming
					}
				} else if (l_performative == "accept-proposal") {
					send(p_message->get_sender(), json{{"performative", "inform"}, {"result", "done"}});
					stop();
				} else if (l_performative == "reject-proposal") {
					stop();
				}
			}
	};
	//! [contractor]

}  // namespace

int main() {
	cam::Environment l_environment({.m_mode = cam::EnvironmentMasMode::Parallel});
	l_environment.add<Manager>("manager");
	l_environment.add<Contractor>("contractor-a", 120);
	l_environment.add<Contractor>("contractor-b", std::nullopt);
	l_environment.add<Contractor>("contractor-c", 95);
	l_environment.start();
	return 0;
}
