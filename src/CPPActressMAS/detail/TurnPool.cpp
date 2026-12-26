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

#include <CPPActressMAS/detail/TurnPool.h>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#include <algorithm>
#include <chrono>

#include <CPPActressMAS/Agent.h>
#include <CPPActressMAS/AggregateException.h>

namespace {

	// Iterations of the short busy wait before sleeping: turns follow each other within microseconds
	constexpr int SPIN_COUNT = 1 << 12;

	// A shorter turn is not worth calling every thread: those of a processor that has several groups of cores exchange
	// their cache lines slowly, longer than light agents run
	constexpr std::chrono::microseconds SHORT_TURN{32};

	// The threads called for a short turn, besides the calling one: together, a group of four cores
	constexpr std::size_t SHORT_TURN_THREADS = 3;

	// The two indexes of a share in one value
	constexpr std::uint64_t range_of(const std::uint64_t p_first, const std::uint64_t p_end) {
		return p_first << 32U | p_end;
	}
	constexpr std::uint64_t first_of(const std::uint64_t p_range) {
		return p_range >> 32U;
	}
	constexpr std::uint64_t end_of(const std::uint64_t p_range) {
		return p_range & 0xFFFFFFFFU;
	}

	// Tell the processor this is a busy wait (cheaper for the sibling hyper-thread, less power)
	void relax() {
#if defined(__x86_64__) || defined(_M_X64)
		_mm_pause();
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
		asm volatile("yield");
#endif
	}

	// Wait until the atomic leaves the given value: spin first, then sleep
	template<typename T> T wait_change(const std::atomic<T>& p_atomic, const T p_old) {
		T l_value = p_atomic.load(std::memory_order_acquire);
		for (int i = 0; l_value == p_old && i < SPIN_COUNT; i++) {
			relax();
			l_value = p_atomic.load(std::memory_order_acquire);
		}
		while (l_value == p_old) {
			p_atomic.wait(p_old, std::memory_order_acquire);
			l_value = p_atomic.load(std::memory_order_acquire);
		}
		return l_value;
	}

} // namespace

cam::TurnPool::TurnPool(const std::size_t p_threads) : m_shares(p_threads + 1), m_workers(p_threads) {
	m_threads.reserve(p_threads);
	for (std::size_t i = 0; i < p_threads; i++) {
		m_threads.emplace_back([this, i] { work(i); });
	}
}

cam::TurnPool::~TurnPool() {
	m_stop.store(true, std::memory_order_release);
	for (Worker& l_worker: m_workers) {
		l_worker.m_activity.store(CALLED, std::memory_order_release);
		l_worker.m_activity.notify_one();
	}
	for (auto& l_thread: m_threads) {
		l_thread.join();
	}
}

void cam::TurnPool::run(const std::vector<Agent*>& p_agents, const bool p_run_setup_separately) {
	// Published to the workers by the release of their call
	m_agents = &p_agents;
	m_run_setup_separately = p_run_setup_separately;
	// The clock is not read on a machine that has no more threads than a short turn takes
	const bool l_is_timed = m_workers.size() > SHORT_TURN_THREADS;
	if (l_is_timed) {
		m_start = std::chrono::steady_clock::now();
	}
	m_expected = m_was_short ? SHORT_TURN_THREADS : m_workers.size();
	// Among the threads expected, the calling one last; the shares of the others are empty since the last turn
	const std::size_t l_parts = m_expected + 1;
	for (std::size_t i = 0; i < l_parts; i++) {
		m_shares[i < m_expected ? i : m_workers.size()].m_range.store(
			range_of(p_agents.size() * i / l_parts, p_agents.size() * (i + 1) / l_parts), std::memory_order_relaxed);
	}
	// The calling thread runs the only agent of a turn
	if (p_agents.size() > 1) {
		call_two(0);
	}
	if (m_expected < m_workers.size()) {
		run_agents_of_short_turn();
	}
	run_agents(m_threads.size());
	take_back_calls();
	for (std::size_t l_busy = m_busy.load(std::memory_order_acquire); l_busy != 0;) {
		l_busy = wait_change(m_busy, l_busy);
	}
	m_agents = nullptr;
	m_was_short = l_is_timed && !has_lasted();

	// Every agent of the turn has run: their exceptions leave together, in the order of the agents, as Parallel.Invoke
	std::vector<std::pair<std::size_t, std::exception_ptr>> l_thrown;
	{
		const std::lock_guard<std::mutex> l_lock(m_exceptions_mutex);
		l_thrown.swap(m_exceptions);
	}
	if (!l_thrown.empty()) {
		std::sort(l_thrown.begin(), l_thrown.end(),
				  [](const auto& p_left, const auto& p_right) { return p_left.first < p_right.first; });
		std::vector<std::exception_ptr> l_exceptions;
		l_exceptions.reserve(l_thrown.size());
		for (auto& l_entry: l_thrown) {
			l_exceptions.push_back(std::move(l_entry.second));
		}
		throw AggregateException(std::move(l_exceptions));
	}
}

void cam::TurnPool::call_two(const std::size_t p_first) {
	for (std::size_t i = p_first; i < std::min(p_first + 2, m_expected) && has_agents(); i++) {
		call(i);
	}
}

void cam::TurnPool::call(const std::size_t p_thread) {
	// Counted before the call: the turn cannot end between the two
	m_busy.fetch_add(1, std::memory_order_relaxed);
	m_workers[p_thread].m_activity.store(CALLED, std::memory_order_release);
	m_workers[p_thread].m_activity.notify_one();
}

bool cam::TurnPool::has_lasted() const {
	return std::chrono::steady_clock::now() - m_start >= SHORT_TURN;
}

void cam::TurnPool::take_back_calls() {
	for (Worker& l_worker: m_workers) {
		Activity l_called = CALLED;
		if (l_worker.m_activity.compare_exchange_strong(l_called, WAITING, std::memory_order_acq_rel)) {
			m_busy.fetch_sub(1, std::memory_order_acq_rel);
		}
	}
}

bool cam::TurnPool::has_agents() const {
	return std::any_of(m_shares.begin(), m_shares.end(), [](const Share& p_share) {
		const std::uint64_t l_range = p_share.m_range.load(std::memory_order_relaxed);
		return first_of(l_range) < end_of(l_range);
	});
}

void cam::TurnPool::work(const std::size_t p_thread) {
	std::atomic<Activity>& l_activity = m_workers[p_thread].m_activity;
	while (true) {
		wait_change(l_activity, WAITING);
		Activity l_called = CALLED;
		if (!l_activity.compare_exchange_strong(l_called, WORKING, std::memory_order_acq_rel)) {
			continue;  // the call was taken back
		}
		// Read once the call is accepted: the one of a turn may have been taken back, and followed by the one of the end
		if (m_stop.load(std::memory_order_acquire)) {
			return;
		}
		call_two(2 * p_thread + 2);
		run_agents(p_thread);
		// Before it is no longer counted: the next turn may call it at once
		l_activity.store(WAITING, std::memory_order_release);
		if (m_busy.fetch_sub(1, std::memory_order_acq_rel) == 1) {
			m_busy.notify_one();
		}
	}
}

void cam::TurnPool::run_agents(const std::size_t p_thread) {
	do {
		while (const auto l_index = take_one(m_shares[p_thread])) {
			run_agent(*l_index);
		}
	} while (take_half(p_thread));
}

void cam::TurnPool::run_agents_of_short_turn() {
	const std::size_t l_thread = m_workers.size();
	// The clock is read after 1, 2, 4... agents: it costs more than a light one
	std::size_t l_next_look = 1;
	std::size_t l_count = 0;
	do {
		while (const auto l_index = take_one(m_shares[l_thread])) {
			run_agent(*l_index);
			if (++l_count < l_next_look) {
				continue;
			}
			if (has_lasted()) {
				for (std::size_t i = m_expected; i < m_workers.size() && has_agents(); i++) {
					call(i);
				}
				return;
			}
			l_next_look *= 2;
		}
	} while (take_half(l_thread));
}

void cam::TurnPool::run_agent(const std::size_t p_index) {
	try {
		// Even if removed since the turn began, as in the C#
		(*m_agents)[p_index]->run_parallel_turn(m_run_setup_separately);
	} catch (...) {
		// Kept: the exceptions of the turn leave run() together once every agent has run
		const std::lock_guard<std::mutex> l_lock(m_exceptions_mutex);
		m_exceptions.emplace_back(p_index, std::current_exception());
	}
}

std::optional<std::size_t> cam::TurnPool::take_one(Share& p_share) {
	std::uint64_t l_range = p_share.m_range.load(std::memory_order_relaxed);
	while (first_of(l_range) < end_of(l_range)) {
		if (p_share.m_range.compare_exchange_weak(l_range, range_of(first_of(l_range) + 1, end_of(l_range)),
												  std::memory_order_relaxed)) {
			return static_cast<std::size_t>(first_of(l_range));
		}
	}
	return std::nullopt;
}

bool cam::TurnPool::take_half(const std::size_t p_thread) {
	for (std::size_t i = 1; i < m_shares.size(); i++) {
		Share& l_other = m_shares[(p_thread + i) % m_shares.size()];
		std::uint64_t l_range = l_other.m_range.load(std::memory_order_relaxed);
		while (first_of(l_range) < end_of(l_range)) {
			// The larger half: a single agent left is taken too, its thread may be busy with a slow one
			const std::uint64_t l_middle = first_of(l_range) + (end_of(l_range) - first_of(l_range)) / 2;
			if (l_other.m_range.compare_exchange_weak(l_range, range_of(first_of(l_range), l_middle),
													  std::memory_order_relaxed)) {
				m_shares[p_thread].m_range.store(range_of(l_middle, end_of(l_range)), std::memory_order_relaxed);
				return true;
			}
		}
	}
	return false;
}
