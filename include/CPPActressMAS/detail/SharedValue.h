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

#include <functional>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <utility>
#include <vector>

#include <CPPActressMAS/detail/Commons.h>

/**
 * CPPActressMAS, what a program does not call.
 **/
namespace cam::detail {

	/**
	 * A value that the agents of an environment share (Environment::share). In the Sequential modes a change is seen at
	 * once; in a Parallel turn every agent reads the value of its beginning, and the changes add up in the next one. A
	 * change from outside the agents waits for the beginning of a turn.
	 **/
	template<typename T> class SharedValue final : public Follower {
	private:
		/**
		 * The value the agents read: nothing writes it during a Parallel turn.
		 **/
		T m_now;

		/**
		 * The value of the next turn, once an agent of this Parallel turn has changed it.
		 **/
		std::optional<T> m_next;

		/**
		 * The changes from outside the agents, in their order.
		 **/
		std::vector<std::function<void(T&)>> m_waiting;

		/**
		 * Guards all of it, but the reading of m_now by the agents.
		 **/
		mutable std::shared_mutex m_mutex;

	public:
		/**
		 * Share a value.
		 * @param p_value The value
		 **/
		explicit SharedValue(T p_value) : m_now(std::move(p_value)) {}

		/**
		 * The value, for an agent in its turn.
		 * @return The value
		 **/
		[[nodiscard]] const T& now() const { return m_now; }

		/**
		 * The value, from any thread.
		 * @return A copy
		 **/
		[[nodiscard]] T copy() const {
			const std::shared_lock l_lock(m_mutex);
			return m_now;
		}

		/**
		 * Change the value, for an agent in its turn.
		 * @param p_change What changes it
		 * @param p_is_parallel_turn True during a Parallel turn
		 * @return What p_change returns
		 **/
		template<typename Change> auto change(Change&& p_change, const bool p_is_parallel_turn) {
			const std::unique_lock l_lock(m_mutex);
			if (!p_is_parallel_turn) {
				return std::forward<Change>(p_change)(m_now);
			}
			if (!m_next) {
				m_next = m_now;
			}
			return std::forward<Change>(p_change)(*m_next);
		}

		/**
		 * Change the value from outside the agents, from any thread.
		 * @param p_change What changes it
		 * @param p_commons What tells whether it may be done at once
		 **/
		void change_from_outside(std::function<void(T&)> p_change, const Commons& p_commons) {
			const std::unique_lock l_lock(m_mutex);
			// Read under the lock: a simulation that ends meanwhile takes it after, and applies what waits
			if (p_commons.is_free()) {
				p_change(m_now);
			} else {
				m_waiting.push_back(std::move(p_change));
			}
		}

		void begin_turn(bool) override {
			std::vector<std::function<void(T&)>> l_waiting;
			const std::unique_lock l_lock(m_mutex);
			l_waiting.swap(m_waiting);
			for (const auto& l_change: l_waiting) {
				l_change(m_now);
			}
		}

		void end_turn() override {
			const std::unique_lock l_lock(m_mutex);
			if (m_next) {
				m_now = std::move(*m_next);
				m_next.reset();
			}
		}
	};

} // namespace cam::detail
