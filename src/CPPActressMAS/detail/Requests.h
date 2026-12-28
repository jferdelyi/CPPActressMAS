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

#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <CPPActressMAS/Message.h>

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * The requests an environment answers (Environment::answer, Environment::answer_by), and those that wait for the turn
	 * boundary. Every function may be called from any thread.
	 **/
	class Requests final {
	public:
		/**
		 * Who answers a request: a function of the program, or an agent.
		 **/
		struct Answerer {
			/**
			 * The function; empty when an agent answers.
			 **/
			std::function<Content(const Message&)> m_handler;

			/**
			 * The name of the agent; empty when a function answers.
			 **/
			std::string m_agent;
		};

		/**
		 * A request that waits for the function that answers it.
		 **/
		struct Waiting {
			/**
			 * Its name.
			 **/
			std::string m_request;

			/**
			 * What came with it; its sender is the address of the answer.
			 **/
			MessagePointer m_message;

			/**
			 * False for a request told without waiting for an answer.
			 **/
			bool m_is_answered;
		};

		/**
		 * Declare who answers a request, in place of who did before.
		 * @param p_request Its name
		 * @param p_answerer Who answers
		 **/
		void declare(const std::string& p_request, Answerer p_answerer) {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			m_answerers.insert_or_assign(p_request, std::move(p_answerer));
		}

		/**
		 * Who answers a request.
		 * @param p_request Its name
		 * @return Who answers, or nothing for a request that was not declared
		 **/
		[[nodiscard]] std::optional<Answerer> find(const std::string& p_request) const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			const auto l_it = m_answerers.find(p_request);
			return l_it == m_answerers.end() ? std::nullopt : std::optional(l_it->second);
		}

		/**
		 * Keep a request until the turn boundary.
		 * @param p_waiting The request
		 **/
		void wait(Waiting p_waiting) {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			m_waiting.push_back(std::move(p_waiting));
			m_has_waiting = true;
		}

		/**
		 * Take the requests that wait, in the order they came; without a lock when there is none.
		 * @return The requests
		 **/
		[[nodiscard]] std::vector<Waiting> take() {
			std::vector<Waiting> l_waiting;
			if (m_has_waiting.load()) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				l_waiting.swap(m_waiting);
				m_has_waiting = false;
			}
			return l_waiting;
		}

	private:
		/**
		 * Guards what follows.
		 **/
		mutable std::mutex m_mutex;

		/**
		 * Who answers, by name of request.
		 **/
		std::unordered_map<std::string, Answerer> m_answerers;

		/**
		 * The requests that wait for the turn boundary.
		 **/
		std::vector<Waiting> m_waiting;

		/**
		 * True while m_waiting is not empty.
		 **/
		std::atomic<bool> m_has_waiting{false};
	};

} // namespace cam
