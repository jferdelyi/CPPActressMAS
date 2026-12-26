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
#include <cstddef>
#include <cstdint>
#include <functional>
#include <shared_mutex>
#include <unordered_map>

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/Message.h>

/**
 * CPPActressMAS, what a program does not call.
 **/
namespace cam::detail {

	/**
	 * Who waits for replies: an agent, which the commons know only through this.
	 **/
	class Asker {
	public:
		/**
		 * Default destructor.
		 **/
		virtual ~Asker() = default;

		/**
		 * A reply came (any thread).
		 * @param p_reply The reply
		 **/
		virtual void hear(MessagePointer&& p_reply) = 0;

		/**
		 * The commons are destroyed first: they are not to be called any more.
		 **/
		virtual void detach() = 0;
	};

	/**
	 * What the agents of an environment have in common: the turn, and the questions that wait for replies. The
	 * environment declares it before its agents, so it outlives them; an agent kept longer than its environment is
	 * detached from it.
	 **/
	class Commons final {
	private:
		/**
		 * Guards m_questions: opened and closed by the agents of the turn, read by whoever sends.
		 **/
		std::shared_mutex m_questions_mutex;

		/**
		 * Who waits at each reply address.
		 **/
		std::unordered_map<AgentId, Asker*> m_questions;

		/**
		 * The size of m_questions, read without the lock.
		 **/
		std::atomic<std::size_t> m_open{0};

		/**
		 * The number of turns begun.
		 **/
		std::uint64_t m_begun = 0;

	public:
		/**
		 * Nothing in common yet.
		 **/
		Commons() = default;

		/**
		 * Not copied.
		 **/
		Commons(const Commons&) = delete;

		/**
		 * Not copied.
		 **/
		Commons& operator=(const Commons&) = delete;

		/**
		 * Detach the agents that still wait.
		 **/
		~Commons();

		/**
		 * A turn begins (environment only).
		 **/
		void begin_turn() { m_begun++; }

		/**
		 * The turn that runs, or the last one between two turns: 0 for the first.
		 * @return Its number
		 **/
		[[nodiscard]] std::uint64_t turn() const { return m_begun == 0 ? 0 : m_begun - 1; }

		/**
		 * Give the replies sent to an address to an agent, until close(): it closes its questions before its destruction.
		 * @param p_address The reply address
		 * @param p_asker The agent
		 **/
		void open(const AgentId& p_address, Asker& p_asker);

		/**
		 * The replies sent to an address reach nobody any more.
		 * @param p_address The reply address
		 **/
		void close(const AgentId& p_address);

		/**
		 * True if any agent waits for replies: what a send to an unknown id asks first.
		 * @return True if one waits
		 **/
		[[nodiscard]] bool is_asked() const { return m_open.load(std::memory_order_acquire) != 0; }

		/**
		 * Deliver a reply.
		 * @param p_address The reply address
		 * @param p_reply Makes the message, called only if an agent waits there
		 * @return False if nobody waits there
		 **/
		[[nodiscard]] bool answer(const AgentId& p_address, const std::function<MessagePointer()>& p_reply);
	};

} // namespace cam::detail
