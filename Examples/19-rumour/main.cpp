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

// Agents that stand nowhere: what ties them is who knows whom. A rumour goes from friend to friend. Each person looks at
// its own friends only, and believes the rumour once enough of them do; a turn later, it tells them all.

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [person]
	// What a person shows to whoever knows it
	struct Opinion {
			bool m_believes = false;
	};

	class Person final : public cam::Agent {
		private:
			std::vector<std::string> m_names;
			std::vector<cam::AgentId> m_friends;
			std::ptrdiff_t m_needed;  // how many friends must believe it first; 0 for who starts the rumour
			bool m_believes = false;

			// Shows it at once, and tells every friend at the next turn
			void believe() {
				m_believes = true;
				show(Opinion{true});
				after(1, [this] {
					cam::print("turn ", turn(), ": ", name(), " tells ", m_friends.size(), " friends");
					send(m_friends, "have you heard?");
				});
			}

			// Looks at each friend, by its id: nobody else is read
			[[nodiscard]] std::ptrdiff_t friends_who_believe() const {
				return std::ranges::count_if(m_friends, [this](const cam::AgentId& p_friend) {
					const Opinion* const l_opinion = look<Opinion>(p_friend);  // null if that friend left
					return l_opinion && l_opinion->m_believes;
				});
			}

		public:
			Person(const std::string& p_name, std::vector<std::string> p_friends, const std::ptrdiff_t p_needed) :
					Agent(p_name),
					m_names(std::move(p_friends)),
					m_needed(p_needed) {}

			// Everyone is there at the first turn: the names become ids
			void setup() override {
				for (const std::string& l_name: m_names) {
					if (const std::optional<cam::AgentId> l_friend = agent_by_name(l_name)) {
						m_friends.push_back(*l_friend);
					}
				}
				show(Opinion{});
				if (m_needed == 0) {
					believe();
				}
			}

			void action(const cam::MessagePointer& p_message) override {
				if (m_believes) {
					return;
				}
				const std::ptrdiff_t l_count = friends_who_believe();
				const bool l_is_enough = l_count >= m_needed;
				cam::print("turn ", turn(), ": ", name(), " hears it from ", p_message->sender_name(), ", ", l_count,
						   " of ", m_friends.size(), " friends believe it: ", l_is_enough ? "true!" : "not sure");
				if (l_is_enough) {
					believe();
				}
			}
	};
	//! [person]

}  // namespace

int main() {
	cam::Environment l_environment({.m_turns = 10, .m_mode = cam::Mode::Sequential});
	using Names = std::vector<std::string>;
	l_environment.add<Person>("ana", Names{"bob", "cleo"}, 0);
	l_environment.add<Person>("cleo", Names{"ana", "bob", "eve"}, 2);
	l_environment.add<Person>("bob", Names{"ana", "cleo", "dan"}, 1);
	l_environment.add<Person>("dan", Names{"bob", "eve"}, 1);
	l_environment.add<Person>("eve", Names{"cleo", "dan", "finn"}, 2);
	l_environment.add<Person>("finn", Names{"eve"}, 2);
	l_environment.start();

	//! [outside]
	// The program looks too, once the turns are over
	for (const auto& l_seen: l_environment.look<Opinion>()) {
		cam::print(l_seen.m_name, l_seen.m_view.m_believes ? " believes it" : " does not");
	}
	//! [outside]
	return 0;
}
