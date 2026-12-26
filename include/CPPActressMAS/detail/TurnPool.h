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

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

/**
 * CPPActressMAS.
 **/
namespace cam {

	class Agent;

	/**
	 * Persistent threads that run the agents of a Parallel turn. They and the calling thread each have a share of the
	 * agents, and one that has finished takes half of what another has left; no task, future or allocation is made per
	 * agent. The threads are called in a chain: the calling thread calls two, and each one calls two more while agents
	 * are left, so a short turn wakes few threads; at its end the calls that no thread has answered yet are taken back,
	 * and the turn waits only for the threads at work. After a short turn the next one calls a few threads only, for
	 * calling them all would take longer than the agents; if that turn lasts, the calling thread calls the others. Between
	 * turns a thread spins briefly, turns being close to each
	 * other, then sleeps on an atomic wait. The exceptions thrown by the agents are kept, and leave run() together once
	 * every agent of the turn has run (AggregateException), as Parallel.Invoke in the C#.
	 **/
	class TurnPool final {
	private:
		/**
		 * The worker threads (the calling thread of run() works too).
		 **/
		std::vector<std::thread> m_threads;

		/**
		 * Agents of the current turn, valid while run() is running.
		 **/
		const std::vector<Agent*>* m_agents = nullptr;

		/**
		 * True if setup() runs alone at the first turn of an agent, for the current turn.
		 **/
		bool m_run_setup_separately = true;

		/**
		 * Worker threads that the current turn calls at first: all of them, or a few when a short turn is expected.
		 **/
		std::size_t m_expected = 0;

		/**
		 * When the current turn began.
		 **/
		std::chrono::steady_clock::time_point m_start;

		/**
		 * True if the last turn was short.
		 **/
		bool m_was_short = false;

		/**
		 * The agents a thread has still to run in the current turn: the index of the first one and the index after the
		 * last one, in one atomic value. Its thread takes them one by one from the front; a thread that has none left
		 * takes half of them from the back. Padded: two threads never write to the same cache line.
		 **/
		struct Share {
			/**
			 * First index in the high 32 bits, index after the last one in the low 32 bits.
			 **/
			std::atomic<std::uint64_t> m_range{0};

			/**
			 * Up to the size of a pair of cache lines.
			 **/
			std::array<std::byte, 120> m_padding{};
		};

		/**
		 * The shares of the current turn, one per thread, the calling thread last.
		 **/
		std::vector<Share> m_shares;

		/**
		 * What a worker thread is doing, in the four bytes that Linux waits on directly.
		 **/
		using Activity = std::uint32_t;

		/**
		 * It waits for a call.
		 **/
		static constexpr Activity WAITING = 0;

		/**
		 * It is called, and has not answered yet.
		 **/
		static constexpr Activity CALLED = 1;

		/**
		 * It runs agents.
		 **/
		static constexpr Activity WORKING = 2;

		/**
		 * The activity of a worker thread, on which it waits. Padded, as a share.
		 **/
		struct Worker {
			/**
			 * CALLED by another thread, WORKING and WAITING by its own; back from CALLED to WAITING by the calling thread
			 * of run(), for a call that came too late.
			 **/
			std::atomic<Activity> m_activity{WAITING};

			/**
			 * Up to the size of a pair of cache lines.
			 **/
			std::array<std::byte, 124> m_padding{};
		};

		/**
		 * The worker threads, in the order of m_threads.
		 **/
		std::vector<Worker> m_workers;

		/**
		 * Worker threads called and not done with the current turn.
		 **/
		std::atomic<std::size_t> m_busy{0};

		/**
		 * True once the threads must end.
		 **/
		std::atomic<bool> m_stop{false};

		/**
		 * Guards m_exceptions.
		 **/
		std::mutex m_exceptions_mutex;

		/**
		 * Exceptions thrown by the agents of the current turn, with the index of their agent.
		 **/
		std::vector<std::pair<std::size_t, std::exception_ptr>> m_exceptions;

		/**
		 * Loop of a worker thread.
		 * @param p_thread Index of the thread
		 **/
		void work(std::size_t p_thread);

		/**
		 * Call two worker threads to the current turn, those that exist, while it has agents left to take.
		 * @param p_first Index of the first of the two
		 **/
		void call_two(std::size_t p_first);

		/**
		 * Call a worker thread to the current turn.
		 * @param p_thread Index of the thread
		 **/
		void call(std::size_t p_thread);

		/**
		 * True if the current turn has lasted longer than a short one.
		 * @return True if it has
		 **/
		[[nodiscard]] bool has_lasted() const;

		/**
		 * Take back the calls that no worker thread has answered: every agent of the turn is taken.
		 **/
		void take_back_calls();

		/**
		 * True if a share of the current turn has an agent left.
		 * @return True if one has
		 **/
		[[nodiscard]] bool has_agents() const;

		/**
		 * Run agents of the current turn until none is left.
		 * @param p_thread Index of the thread
		 **/
		void run_agents(std::size_t p_thread);

		/**
		 * The same on the calling thread, in a turn that called a few threads only: call the others if it lasts.
		 **/
		void run_agents_of_short_turn();

		/**
		 * Run one agent of the current turn, and keep its exception.
		 * @param p_index Index of the agent
		 **/
		void run_agent(std::size_t p_index);

		/**
		 * Take the next agent of the share of a thread.
		 * @param p_share The share
		 * @return Its index, or nothing when the share is empty
		 **/
		static std::optional<std::size_t> take_one(Share& p_share);

		/**
		 * Give a thread that has no agent left half of the agents left to another one.
		 * @param p_thread Index of the thread
		 * @return False if no thread has any left
		 **/
		bool take_half(std::size_t p_thread);

	public:
		/**
		 * Start the worker threads.
		 * @param p_threads Number of worker threads, besides the calling thread
		 **/
		explicit TurnPool(std::size_t p_threads);

		/**
		 * Stop and join the worker threads.
		 **/
		~TurnPool();

		/**
		 * The threads refer to this pool: no copy.
		 **/
		TurnPool(const TurnPool&) = delete;

		/**
		 * The threads refer to this pool: no copy.
		 **/
		TurnPool& operator=(const TurnPool&) = delete;

		/**
		 * Run one turn of every agent and return when all are done; then throw the exceptions of the agents, if any, in
		 * an AggregateException, in the order of the agents.
		 * @param p_agents The agents of the turn
		 * @param p_run_setup_separately True if setup() runs alone at the first turn of an agent
		 **/
		void run(const std::vector<Agent*>& p_agents, bool p_run_setup_separately);
	};

} // namespace cam
