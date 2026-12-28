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

#pragma once

#include <cassert>
#include <cstddef>
#include <iterator>
#include <string>
#include <vector>

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/detail/Shown.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * What an agent sees of another one (Agent::look). It refers to the view itself, which nothing changes until the end
	 * of a Parallel turn: copy what is kept longer.
	 * @snippet usages/agent.cpp look
	 **/
	template<typename View> struct Seen {
		/**
		 * What the other agent shows.
		 **/
		const View& m_view;

		/**
		 * Its id.
		 **/
		const AgentId& m_id;

		/**
		 * Its name.
		 **/
		const std::string& m_name;
	};

	/**
	 * What an agent hears of another one that it watches (Agent::watch). To read during the call: copy what is kept longer.
	 * @snippet 05-observables/main.cpp see
	 **/
	template<typename View> struct Change {
		/**
		 * What the other agent shows now; null if it left or stopped.
		 **/
		const View* m_view;

		/**
		 * Its id.
		 **/
		const AgentId& m_id;

		/**
		 * Its name.
		 **/
		const std::string& m_name;
	};

	/**
	 * The agents that show a type of view, to go through in a loop, without a copy.
	 * @snippet usages/agent.cpp look
	 **/
	template<typename View> class Look {
	private:
		/**
		 * The agents, null if none ever showed such a view.
		 **/
		const std::vector<detail::Shown<View>*>* m_all = nullptr;

		/**
		 * What the agents of the environment have in common.
		 **/
		const detail::Commons* m_commons = nullptr;

		/**
		 * The id of the agent that looks, which does not see itself.
		 **/
		const AgentId* m_viewer = nullptr;

	public:
		/**
		 * An agent of the loop.
		 **/
		class Iterator {
		private:
			/**
			 * The agents gone through.
			 **/
			const Look* m_look = nullptr;

			/**
			 * The rank of this one.
			 **/
			std::size_t m_rank = 0;

			/**
			 * The turn, read once: it does not change while an agent goes through the others.
			 **/
			detail::Commons::Now m_now{};

			/**
			 * This one, null after the last: read once from the list, which may grow meanwhile outside a Parallel turn.
			 **/
			const detail::Shown<View>* m_shown = nullptr;

			/**
			 * Go to the first agent seen from this rank on.
			 **/
			void skip() {
				const std::size_t l_size = m_look->m_all->size();
				const detail::Shown<View>* const* const l_all = m_look->m_all->data();
				for (; m_rank < l_size; m_rank++) {
					m_shown = l_all[m_rank];
					if (m_shown && &m_shown->m_owner.id() != m_look->m_viewer && m_shown->is_visible(m_now)) {
						return;
					}
				}
				m_shown = nullptr;
			}

		public:
			/**
			 * Goes through the agents once.
			 **/
			using iterator_concept = std::input_iterator_tag;

			/**
			 * Between two agents.
			 **/
			using difference_type = std::ptrdiff_t;

			/**
			 * What is seen of an agent.
			 **/
			using value_type = Seen<View>;

			/**
			 * Nowhere.
			 **/
			Iterator() = default;

			/**
			 * The first agent seen.
			 * @param p_look The agents
			 **/
			explicit Iterator(const Look& p_look) : m_look(&p_look) {
				if (p_look.m_all) {
					m_now = p_look.m_commons->now();
					skip();
				}
			}

			/**
			 * What is seen of the agent.
			 * @return The view, the id and the name
			 **/
			Seen<View> operator*() const {
				assert(m_shown && "read after the last agent");
				return {m_shown->seen(m_now), m_shown->m_owner.id(), m_shown->m_owner.name()};
			}

			/**
			 * Go to the next agent.
			 * @return This
			 **/
			Iterator& operator++() {
				m_rank++;
				skip();
				return *this;
			}

			/**
			 * Go to the next agent.
			 **/
			void operator++(int) { ++*this; }

			/**
			 * True after the last agent.
			 * @return True at the end
			 **/
			bool operator==(std::default_sentinel_t) const { return !m_shown; }
		};

		/**
		 * Nobody.
		 **/
		Look() = default;

		/**
		 * The agents of an environment (Agent::look, Environment::look).
		 * @param p_commons What they have in common
		 * @param p_viewer The id of the agent that looks, null for none
		 **/
		Look(const detail::Commons& p_commons, const AgentId* const p_viewer) :
				m_commons(&p_commons),
				m_viewer(p_viewer) {
			if (auto* const l_table = p_commons.template find<detail::Table<View>>()) {
				m_all = &l_table->all(p_commons);
			}
		}

		/**
		 * The first agent.
		 * @return Where the loop begins
		 * @snippet usages/agent.cpp look
		 **/
		[[nodiscard]] Iterator begin() const { return Iterator(*this); }

		/**
		 * After the last agent.
		 * @return Where the loop ends
		 * @snippet usages/agent.cpp look
		 **/
		[[nodiscard]] std::default_sentinel_t end() const { return {}; }

		/**
		 * True if no agent is seen.
		 * @return True if there is none
		 * @snippet usages/agent.cpp look
		 **/
		[[nodiscard]] bool empty() const { return begin() == end(); }
	};

} // namespace cam
