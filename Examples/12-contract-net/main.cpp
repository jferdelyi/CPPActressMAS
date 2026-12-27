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

#include <algorithm>
#include <map>
#include <optional>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [manager]
	class Manager final : public cam::Agent {
		private:
			// Once every contractor has answered, or after five turns: the cheapest proposal does the task
			void decide(const Replies& p_replies) {
				std::map<std::string, cam::MessagePointer> l_answers;  // by name: they come in any order
				for (const auto& l_reply: p_replies) {
					l_answers[l_reply->sender_name()] = l_reply;
				}
				std::map<std::string, int> l_prices;
				for (const auto& [l_name, l_answer]: l_answers) {
					if (const cam::json& l_content = l_answer->as_json(); l_content["performative"] == "propose") {
						l_prices[l_name] = l_content["price"].get<int>();
						cam::print(l_name, " proposes ", l_prices[l_name]);
					} else {
						cam::print(l_name, " refuses");
					}
				}
				if (l_prices.empty()) {
					cam::print("nobody carries it");
					stop();
					return;
				}
				const auto l_best =
					std::ranges::min_element(l_prices, {}, [](const auto& p_proposal) { return p_proposal.second; });
				for (const auto& [l_name, l_price]: l_prices) {
					const cam::AgentId& l_contractor = l_answers[l_name]->sender();
					if (l_name != l_best->first) {
						cam::print("reject ", l_name);
						send(l_contractor, cam::json{{"performative", "reject-proposal"}});
						continue;
					}
					cam::print("accept ", l_name);
					ask(l_contractor, cam::json{{"performative", "accept-proposal"}}, 5,
						[this](const Replies& p_reports) {
							for (const auto& l_report: p_reports) {
								cam::print(l_report->sender_name(), ": ",
										   l_report->as_json()["result"].get<std::string>());
							}
							stop();
						});
				}
			}

		public:
			explicit Manager(const std::string& p_name) : Agent(p_name) {}

			// One question to every contractor; the replies come together
			void setup() override {
				cam::print("cfp: carry 12 t to the port");
				ask(agents_by_fragment("contractor-"),
					cam::json{{"performative", "cfp"}, {"task", "carry 12 t to the port"}}, 5,
					[this](const Replies& p_replies) { decide(p_replies); });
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
					send(p_message->sender(), m_price ? cam::json{{"performative", "propose"}, {"price", *m_price}}
													  : cam::json{{"performative", "refuse"}});
					if (!m_price) {
						stop();  // nothing more is coming
					}
				} else if (l_performative == "accept-proposal") {
					send(p_message->sender(), cam::json{{"performative", "inform"}, {"result", "done"}});
					stop();
				} else if (l_performative == "reject-proposal") {
					stop();
				}
			}
	};
	//! [contractor]

}  // namespace

int main() {
	cam::Environment l_environment({.m_mode = cam::Mode::Parallel});
	l_environment.add<Manager>("manager");
	l_environment.add<Contractor>("contractor-a", 120);
	l_environment.add<Contractor>("contractor-b", std::nullopt);
	l_environment.add<Contractor>("contractor-c", 95);
	l_environment.start();
	return 0;
}
