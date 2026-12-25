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

#include <CPPActressMAS/detail/AgentCollection.h>

#include <algorithm>
#include <cassert>
#include <iterator>
#include <limits>
#include <random>
#include <thread>

#include <CPPActressMAS/EnvironmentConfig.h>

#include "ReadAhead.h"

namespace {

	// The agent read ahead during a turn: how many places before its own turn, and how much of it, with the start of what
	// its class adds to Agent
	constexpr std::size_t READ_AHEAD_AGENTS = 4;
	constexpr std::size_t READ_AHEAD_BYTES = sizeof(cam::Agent) + 64;

	// A search scans a part of the agents added and not inserted yet up to this length, and indexes a longer one
	constexpr std::size_t SCANNED_AGENTS = 32;

	// Worker threads of a Parallel environment: one per core but the calling thread, which works too
	std::size_t worker_count() {
		const unsigned int l_cores = std::thread::hardware_concurrency();
		return l_cores == 0 ? 7 : l_cores - 1;
	}

	// A search may give this agent: alive, and not passed over
	bool is_candidate(const cam::Agent& p_agent, const std::unordered_set<cam::AgentId>* p_skip) {
		return !p_agent.is_dead() && !(p_skip && p_skip->contains(p_agent.get_id()));
	}

} // namespace

cam::AgentCollection::AgentCollection(const EnvironmentMasMode& p_environment_mas_mode, const unsigned int p_seed,
									  const RandomEngine p_random_engine, const bool p_run_setup_separately) :
		m_turn_pool(p_environment_mas_mode == EnvironmentMasMode::Parallel ? std::make_unique<TurnPool>(worker_count())
																		   : nullptr),
		// The locks of the dictionary of the C# follow Environment.ProcessorCount, and the order follows them
		m_parallel_order(
			p_environment_mas_mode == EnvironmentMasMode::Parallel
				? std::make_unique<DotnetConcurrentOrder<AgentPointer>>(std::thread::hardware_concurrency())
				: nullptr),
		m_environment_mas_mode(p_environment_mas_mode),
		m_run_setup_separately(p_run_setup_separately),
		m_seed(p_seed),
		m_random_engine(p_random_engine),
		m_mt19937(p_seed),
		m_dotnet_random(static_cast<std::int32_t>(p_seed)) {}

size_t cam::AgentCollection::count() const {
	return m_agents.size() - m_retired.load(std::memory_order_relaxed) + pending_count();
}

cam::AgentCollection::PendingShard& cam::AgentCollection::pending_shard() const {
	// Each thread takes its part once, in turn: the threads of a Parallel turn rarely share one
	static std::atomic<std::size_t> s_next_shard{0};
	thread_local const std::size_t t_shard = s_next_shard.fetch_add(1, std::memory_order_relaxed) % PENDING_SHARDS;
	return m_pending_shards[t_shard];
}

std::size_t cam::AgentCollection::pending_count() const {
	std::size_t l_count = 0;
	for (const PendingShard& l_shard: m_pending_shards) {
		l_count += l_shard.m_size.load(std::memory_order_acquire);
	}
	return l_count;
}

template<typename F> std::vector<cam::AgentPointer> cam::AgentCollection::pending_where(F p_keep) const {
	std::vector<AgentPointer> l_agents;
	if (pending_count() == 0) {
		return l_agents;
	}
	for (const PendingShard& l_shard: m_pending_shards) {
		const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
		for (const AgentPointer& l_agent: l_shard.m_agents) {
			if (p_keep(*l_agent)) {
				l_agents.push_back(l_agent);
			}
		}
	}
	return l_agents;
}

void cam::AgentCollection::add(AgentPointer p_agent) {
	// What its constructor made observable is published before any other agent can see it
	p_agent->publish_observables();
	// Counted under the lock, after the push: a search that counts the agent finds it
	PendingShard& l_shard = pending_shard();
	const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
	l_shard.m_agents.push_back(std::move(p_agent));
	l_shard.m_size.store(l_shard.m_agents.size(), std::memory_order_release);
	enter_parallel_order(l_shard.m_agents.back());
}

cam::AgentPointer cam::AgentCollection::PendingShard::find(const AgentId& p_id) {
	if (m_agents.size() <= SCANNED_AGENTS) {
		const auto l_it = std::find_if(m_agents.begin(), m_agents.end(),
									   [&p_id](const AgentPointer& p_agent) { return p_agent->get_id() == p_id; });
		return l_it == m_agents.end() ? nullptr : *l_it;
	}
	for (; m_indexed < m_agents.size(); m_indexed++) {
		m_index.emplace(m_agents[m_indexed]->get_id(), m_agents[m_indexed]);
	}
	const auto l_it = m_index.find(p_id);
	return l_it == m_index.end() ? nullptr : l_it->second;
}

cam::AgentPointer cam::AgentCollection::PendingShard::take(const AgentId& p_id) {
	AgentPointer l_agent = find(p_id);
	if (!l_agent) {
		return nullptr;
	}
	const auto l_it = std::find(m_agents.begin(), m_agents.end(), l_agent);
	if (static_cast<std::size_t>(l_it - m_agents.begin()) < m_indexed) {
		m_index.erase(p_id);
		m_indexed--;
	}
	m_agents.erase(l_it);
	m_size.store(m_agents.size(), std::memory_order_release);
	return l_agent;
}

cam::AgentPointer cam::AgentCollection::get_pending(const AgentId& p_id) const {
	if (pending_count() == 0) {
		return nullptr;
	}
	for (PendingShard& l_shard: m_pending_shards) {
		const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
		if (AgentPointer l_agent = l_shard.find(p_id)) {
			return l_agent;
		}
	}
	return nullptr;
}

std::vector<cam::AgentPointer> cam::AgentCollection::pending_agents() const {
	return pending_where([](const Agent&) { return true; });
}

std::vector<cam::AgentPointer> cam::AgentCollection::pending_named(const std::string& p_name) const {
	return pending_where([&p_name](const Agent& p_agent) { return p_agent.get_name() == p_name; });
}

cam::Agent* cam::AgentCollection::first_like(const std::string& p_fragment,
											 const std::unordered_set<AgentId>* p_skip) const {
	for (const auto& [l_id, l_agent]: m_agents) {
		if (is_candidate(*l_agent, p_skip) && l_agent->get_name().find(p_fragment) != std::string::npos) {
			return l_agent.get();
		}
	}
	return nullptr;
}

cam::AgentPointer cam::AgentCollection::first_in_parallel_order(const std::string& p_fragment,
																const std::unordered_set<AgentId>* p_skip) const {
	const auto l_order = parallel_order();  // kept: another thread may replace the cached copy
	for (const auto& l_agent: *l_order) {
		if (is_candidate(*l_agent, p_skip) && l_agent->get_name().find(p_fragment) != std::string::npos) {
			return l_agent;
		}
	}
	return nullptr;
}

cam::AgentPointer cam::AgentCollection::first_pending(const std::string& p_name, const bool p_is_fragment,
													  const std::unordered_set<AgentId>* p_skip) const {
	for (const auto& l_agent: p_is_fragment ? pending_agents() : pending_named(p_name)) {
		if (is_candidate(*l_agent, p_skip) &&
			(!p_is_fragment || l_agent->get_name().find(p_name) != std::string::npos)) {
			return l_agent;
		}
	}
	return nullptr;
}

cam::AgentPointer cam::AgentCollection::take_pending(const AgentId& p_id) {
	if (pending_count() == 0) {
		return nullptr;
	}
	AgentPointer l_removed;  // returned, destroyed outside the locks by its last holder
	for (PendingShard& l_shard: m_pending_shards) {
		const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
		l_removed = l_shard.take(p_id);
		if (l_removed) {
			break;
		}
	}
	if (!l_removed) {
		return nullptr;
	}
	// A send that found it a moment ago skips it from now on
	l_removed->m_state.fetch_or(Agent::DEAD, std::memory_order_relaxed);
	leave_parallel_order(*l_removed);
	return l_removed;
}

void cam::AgentCollection::set_simulation_running(const bool p_running) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	m_simulation_running.store(p_running, std::memory_order_release);
}

bool cam::AgentCollection::remove_unless_running(const AgentId& p_id) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	if (m_simulation_running.load(std::memory_order_acquire)) {
		return false;
	}
	remove_locked(p_id);
	return true;
}

void cam::AgentCollection::insert(const AgentPointer& p_agent) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	m_agents.insert(std::make_pair(p_agent->get_id(), p_agent));
	add_name(p_agent->get_name(), p_agent->get_id());
	mark_inserted(*p_agent);
	p_agent->publish_observables();  // an agent arrived by migration brings its observables
	enter_parallel_order(p_agent);
}

std::optional<cam::AgentId> cam::AgentCollection::random_agent() const {
	const auto l_draw = [this](const std::size_t p_count) {
		const std::lock_guard<std::mutex> l_lock(m_random_mutex);
		return next_index(p_count);
	};
	// No agent stopped since the last boundary: the draw is the place of the agent, nothing is copied
	if (m_retired.load(std::memory_order_relaxed) == 0) {
		if (has_parallel_order()) {
			const auto l_order = parallel_order();
			if (!l_order->empty()) {
				return (*l_order)[l_draw(l_order->size())]->get_id();
			}
		} else if (!m_agents.empty() && pending_count() == 0) {
			return m_agents.nth(l_draw(m_agents.size()))->first;
		}
	}
	// The living agents are copied first: a Parallel turn may stop one between the count and the pick; the agents added
	// and not inserted yet come last, as in the order of addition of the C#
	// In Parallel mode, ElementAt of the dictionary of the C#: its order, the agents added included
	std::vector<AgentId> l_alive;
	l_alive.reserve(m_agents.size());
	if (has_parallel_order()) {
		const auto l_order = parallel_order();  // kept: another thread may replace the cached copy
		for (const auto& l_agent: *l_order) {
			if (!l_agent->is_dead()) {
				l_alive.push_back(l_agent->get_id());
			}
		}
	} else {
		for (const auto& [l_id, l_agent]: m_agents) {
			if (!l_agent->is_dead()) {
				l_alive.push_back(l_id);
			}
		}
		for (const auto& l_agent: pending_agents()) {
			if (!l_agent->is_dead()) {
				l_alive.push_back(l_agent->get_id());
			}
		}
	}
	if (l_alive.empty()) {
		const std::lock_guard<std::mutex> l_lock(m_random_mutex);
		// The C# draws Next(0) then throws: the draw is kept, the exception is not
		if (m_random_engine == RandomEngine::DotNet) {
			m_dotnet_random.next(0);
		} else {
			(void) m_mt19937();
		}
		return {};
	}
	return l_alive[l_draw(l_alive.size())];
}

bool cam::AgentCollection::contains(const AgentId& p_id) const {
	return m_agents.contains(p_id);
}

bool cam::AgentCollection::holds(const AgentId& p_id) const {
	return contains(p_id) || get_frozen(p_id) || get_pending(p_id);
}

void cam::AgentCollection::remove(const AgentId& p_id) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	remove_locked(p_id);
}

void cam::AgentCollection::remove_locked(const AgentId& p_id) {
	const auto l_it = m_agents.find(p_id);
	if (l_it == m_agents.end()) {
		return;
	}
	// Drop the (name, id) entry of the name index as well, otherwise a later send_by_name()
	// dereferences a null pointer.
	remove_name(l_it->second->get_name(), p_id);
	mark_removed(*l_it->second);
	leave_parallel_order(*l_it->second);
	m_agents.erase(l_it);
}

const cam::AgentCollection::NameIndex& cam::AgentCollection::agents_by_name() const {
	if (!m_names_indexed.load(std::memory_order_acquire)) {
		const std::lock_guard<std::mutex> l_lock(m_names_mutex);
		if (!m_names_indexed.load(std::memory_order_relaxed)) {
			m_agents_by_name.reserve(m_agents.size());
			for (const auto& [l_id, l_agent]: m_agents) {
				m_agents_by_name.emplace(l_agent->get_name(), l_id);
			}
			m_names_indexed.store(true, std::memory_order_release);
		}
	}
	return m_agents_by_name;
}

void cam::AgentCollection::add_name(const std::string& p_name, const AgentId& p_id) {
	if (m_names_indexed.load(std::memory_order_relaxed)) {
		m_agents_by_name.emplace(p_name, p_id);
	}
}

void cam::AgentCollection::remove_name(const std::string& p_name, const AgentId& p_id) {
	if (!m_names_indexed.load(std::memory_order_relaxed)) {
		return;
	}
	const auto [l_start, l_end] = m_agents_by_name.equal_range(p_name);
	for (auto l_name_it = l_start; l_name_it != l_end; ++l_name_it) {
		if (l_name_it->second == p_id) {
			m_agents_by_name.erase(l_name_it);
			return;
		}
	}
}

bool cam::AgentCollection::freeze(const AgentId& p_id) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	const auto l_it = m_agents.find(p_id);
	if (l_it == m_agents.end()) {
		return false;
	}
	const auto l_index = static_cast<std::size_t>(l_it - m_agents.begin());
	FrozenAgent l_frozen{l_it->second, std::nullopt, std::nullopt, l_index};
	if (l_index > 0) {
		l_frozen.m_previous = std::prev(l_it)->first;
	}
	if (std::next(l_it) != m_agents.end()) {
		l_frozen.m_next = std::next(l_it)->first;
	}
	Agent& l_agent = *l_it->second;
	remove_name(l_agent.get_name(), p_id);
	mark_removed(l_agent);
	if (has_parallel_order()) {
		record_order_event({0, dotnet_string_hash(l_agent.get_name()), nullptr, &l_agent, l_agent.get_name(), true});
	}
	m_agents.erase(l_it);
	m_frozen.insert_or_assign(p_id, std::move(l_frozen));
	return true;
}

cam::Agent* cam::AgentCollection::get_frozen(const AgentId& p_id) const {
	if (m_frozen.empty()) {
		return nullptr;
	}
	const auto l_it = m_frozen.find(p_id);
	return l_it == m_frozen.end() ? nullptr : l_it->second.m_agent.get();
}

cam::AgentPointer cam::AgentCollection::thaw(const AgentId& p_id) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	const auto l_it = m_frozen.find(p_id);
	if (l_it == m_frozen.end()) {
		return nullptr;
	}
	FrozenAgent l_frozen = std::move(l_it->second);
	m_frozen.erase(l_it);
	// Before the agent that followed it, else after the one that preceded it, else at its index
	const auto l_next = l_frozen.m_next ? m_agents.find(*l_frozen.m_next) : m_agents.end();
	const auto l_previous = l_frozen.m_previous ? m_agents.find(*l_frozen.m_previous) : m_agents.end();
	auto l_position = m_agents.cbegin() + static_cast<std::ptrdiff_t>(std::min(l_frozen.m_index, m_agents.size()));
	if (l_next != m_agents.end()) {
		l_position = l_next;
	} else if (l_previous != m_agents.end()) {
		l_position = std::next(l_previous);
	}
	const AgentPointer& l_agent = l_frozen.m_agent;
	m_agents.insert_at_position(l_position, std::make_pair(p_id, l_agent));
	add_name(l_agent->get_name(), p_id);
	mark_inserted(*l_agent);
	l_agent->publish_observables();
	if (has_parallel_order()) {
		record_order_event({0, dotnet_string_hash(l_agent->get_name()), l_agent, nullptr, l_agent->get_name(), true});
	}
	return std::move(l_frozen.m_agent);
}

cam::AgentPointer cam::AgentCollection::drop_frozen(const AgentId& p_id) {
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
	const auto l_it = m_frozen.find(p_id);
	if (l_it == m_frozen.end()) {
		return nullptr;
	}
	AgentPointer l_agent = std::move(l_it->second.m_agent);
	m_frozen.erase(l_it);
	// Out of the order already: the place it kept there is forgotten
	leave_parallel_order(*l_agent);
	return l_agent;
}

std::shared_ptr<const std::vector<cam::AgentPointer>>
cam::AgentCollection::apply_order_events(std::vector<AgentPointer>& p_released) const {
	if (std::none_of(m_order_shards.begin(), m_order_shards.end(),
					 [](const OrderShard& p_shard) { return p_shard.m_size.load(std::memory_order_acquire) != 0; })) {
		return nullptr;
	}
	// The events of every part, all parts held at once (a rank is taken under the lock of its part, so every rank given
	// so far is there), replayed in the order of their ranks: an agent stopped by another thread after its addition
	// leaves after it entered
	{
		std::array<std::unique_lock<std::mutex>, PENDING_SHARDS> l_shard_locks;
		for (std::size_t i = 0; i < PENDING_SHARDS; i++) {
			l_shard_locks[i] = std::unique_lock<std::mutex>(m_order_shards[i].m_mutex);
		}
		for (std::size_t i = 0; i < PENDING_SHARDS; i++) {
			m_order_runs[i].swap(m_order_shards[i].m_events);  // the part takes back the emptied run and its capacity
			m_order_shards[i].m_size.store(0, std::memory_order_relaxed);
		}
	}
	// Every rank given since the last reading is there and no other: they follow each other from the lowest, and each
	// event takes the place of its rank
	std::size_t l_count = 0;
	std::uint64_t l_base = std::numeric_limits<std::uint64_t>::max();
	for (const auto& l_run: m_order_runs) {
		l_count += l_run.size();
		if (!l_run.empty()) {
			l_base = std::min(l_base, l_run.front().m_sequence);
		}
	}
	m_order_ranked.assign(l_count, nullptr);
	for (auto& l_run: m_order_runs) {
		for (OrderEvent& l_event: l_run) {
			const auto l_place = static_cast<std::size_t>(l_event.m_sequence - l_base);
			assert(l_place < l_count && m_order_ranked[l_place] == nullptr);
			m_order_ranked[l_place] = &l_event;
		}
	}
	bool l_changed = false;
	for (OrderEvent* l_event: m_order_ranked) {
		if (l_event->m_entering) {
			// Back at the place it kept, if any
			const Agent* l_entering = l_event->m_entering.get();
			const auto l_place = l_event->m_keep_place ? m_parallel_places.find(l_entering) : m_parallel_places.end();
			if (l_place != m_parallel_places.end()) {
				const auto l_kept = l_place->second;
				m_parallel_places.erase(l_place);
				m_parallel_order->restore(std::move(l_event->m_name), l_event->m_hash, std::move(l_event->m_entering),
										  l_kept);
			} else {
				m_parallel_order->add(std::move(l_event->m_name), l_event->m_hash, std::move(l_event->m_entering));
			}
			l_changed = true;
		} else {
			const Agent* l_leaving = l_event->m_leaving;
			AgentPointer l_removed;
			DotnetConcurrentOrder<AgentPointer>::Place l_place;
			const auto l_is_leaving = [l_leaving](const AgentPointer& p_entry) { return p_entry.get() == l_leaving; };
			const bool l_removed_now =
				m_parallel_order->remove(l_event->m_name, l_event->m_hash, l_is_leaving, &l_removed, &l_place);
			if (l_removed_now) {
				p_released.push_back(std::move(l_removed));
				l_changed = true;
			}
			// A place kept by this agent before is forgotten, a new one kept
			if (!m_parallel_places.empty()) {
				m_parallel_places.erase(l_leaving);
			}
			if (l_removed_now && l_event->m_keep_place) {
				m_parallel_places.insert_or_assign(l_leaving, l_place);
			}
		}
	}
	for (auto& l_run: m_order_runs) {
		l_run.clear();  // nothing left to release: the entering agents moved into the table
	}
	return l_changed ? std::move(m_parallel_snapshot) : nullptr;
}

std::shared_ptr<const std::vector<cam::AgentPointer>> cam::AgentCollection::parallel_order() const {
	std::vector<AgentPointer> l_released;  // released after the lock: it may hold the last owner of an agent
	std::shared_ptr<const std::vector<AgentPointer>> l_stale;  // as l_released
	const std::lock_guard<std::mutex> l_lock(m_parallel_order_mutex);
	l_stale = apply_order_events(l_released);
	if (!m_parallel_snapshot) {
		auto l_snapshot = std::make_shared<std::vector<AgentPointer>>();
		l_snapshot->reserve(m_parallel_order->size());
		m_parallel_order->for_each(
			[&l_snapshot](const std::string&, const AgentPointer& p_agent) { l_snapshot->push_back(p_agent); });
		m_parallel_snapshot = std::move(l_snapshot);
	}
	return m_parallel_snapshot;
}

void cam::AgentCollection::parallel_turn_agents(std::vector<Agent*>& p_agents) const {
	std::vector<AgentPointer> l_released;  // released after the lock: it may hold the last owner of an agent
	std::shared_ptr<const std::vector<AgentPointer>> l_stale;  // as l_released
	const std::lock_guard<std::mutex> l_lock(m_parallel_order_mutex);
	l_stale = apply_order_events(l_released);
	m_parallel_order->for_each([&p_agents](const std::string&, const AgentPointer& p_agent) {
		if ((p_agent->m_state.load(std::memory_order_relaxed) & Agent::INSERTED) != 0 && !p_agent->is_dead()) {
			p_agents.push_back(p_agent.get());
		}
	});
}

void cam::AgentCollection::record_order_event(OrderEvent p_event) {
	// The rank is taken under the lock of the part: two events of one thread keep their order in its part
	OrderShard& l_shard = m_order_shards[static_cast<std::size_t>(&pending_shard() - m_pending_shards.data())];
	const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
	p_event.m_sequence = m_order_sequence.fetch_add(1, std::memory_order_relaxed);
	l_shard.m_events.push_back(std::move(p_event));
	l_shard.m_size.store(l_shard.m_events.size(), std::memory_order_release);
}

void cam::AgentCollection::enter_parallel_order(const AgentPointer& p_agent) {
	if (has_parallel_order()) {
		record_order_event({0, dotnet_string_hash(p_agent->get_name()), p_agent, nullptr, p_agent->get_name()});
	}
}

void cam::AgentCollection::leave_parallel_order(const Agent& p_agent) {
	if (has_parallel_order()) {
		record_order_event({0, dotnet_string_hash(p_agent.get_name()), nullptr, &p_agent, p_agent.get_name()});
	}
}

void cam::AgentCollection::mark_inserted(Agent& p_agent) {
	// Stopped before its insertion: counted now, the stop did not see it inserted
	if (const std::uint8_t l_old = p_agent.m_state.fetch_or(Agent::INSERTED, std::memory_order_relaxed);
		(l_old & Agent::DEAD) != 0 && (l_old & Agent::INSERTED) == 0) {
		m_retired.fetch_add(1, std::memory_order_relaxed);
	}
}

void cam::AgentCollection::mark_removed(Agent& p_agent) {
	// A dead agent in the collection was counted, by its stop or by its insertion
	constexpr auto l_keep = static_cast<std::uint8_t>(~Agent::INSERTED);
	if (const std::uint8_t l_old = p_agent.m_state.fetch_and(l_keep, std::memory_order_relaxed);
		(l_old & Agent::DEAD) != 0 && (l_old & Agent::INSERTED) != 0) {
		m_retired.fetch_sub(1, std::memory_order_relaxed);
	}
}

void cam::AgentCollection::observe_turn() {
	m_observed.clear();
	m_is_observed = std::any_of(m_turn_agents.begin(), m_turn_agents.end(),
								[](const Agent* p_agent) { return p_agent->is_using_observables(); });
	if (!m_is_observed) {
		return;
	}
	for (const Agent* const l_agent: m_turn_agents) {
		if (ObservablesPointer l_observables = l_agent->published_observables()) {
			m_observed.emplace_back(l_agent, std::move(l_observables));
		}
	}
}

void cam::AgentCollection::run_turn() {
	m_is_observed = false;
	// The collections do not change during the turn: a removal marks the agent and the boundary erases it

	// Sequential: an agent removed earlier in the turn is skipped by run_turn(), as the C# (ContainsKey)
	if (m_environment_mas_mode == EnvironmentMasMode::Sequential) {
		for (auto& [l_agent_id, l_agent]: m_agents) {
			l_agent->run_turn(m_run_setup_separately);
		}

		// Parallel: every agent alive at the start of the turn at once, in the order of the dictionary of the C#
		// (Parallel.Invoke on its Values: the first one on the calling thread); an agent added and not inserted yet runs
		// from the next turn; an agent of this snapshot runs even if it is removed meanwhile, as in the C#
	} else if (m_environment_mas_mode == EnvironmentMasMode::Parallel) {
		m_turn_agents.clear();
		parallel_turn_agents(m_turn_agents);
		observe_turn();
		m_turn_pool->run(m_turn_agents, m_run_setup_separately);

		// Sequential, in a random order drawn each turn
	} else {
		// Agents kept in a member: no large allocation per turn. The collection keeps every agent until the turn
		// boundary; an agent removed during the turn is skipped by run_turn(), as the C# (ContainsKey).
		m_turn_agents.clear();
		for (auto& [l_id, l_agent]: m_agents) {
			if (!l_agent->is_dead()) {
				m_turn_agents.push_back(l_agent.get());
			}
		}
		shuffle(m_turn_agents);
		const auto l_count = m_turn_agents.size();
		for (size_t l_index = 0; l_index < l_count; l_index++) {
			if (l_index + READ_AHEAD_AGENTS < l_count) {
				read_ahead(m_turn_agents[l_index + READ_AHEAD_AGENTS], READ_AHEAD_BYTES);
			}
			m_turn_agents[l_index]->run_turn(m_run_setup_separately);
		}
	}
}

cam::AgentCollection::BufferChanges cam::AgentCollection::process_buffers(const bool p_track_changes) {
	BufferChanges l_changes;
	const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);

	// Erase the dead agents in one pass that keeps the insertion order (an erase per agent would shift the rest each
	// time), and only when one died: each dead agent of the collection is counted, so a turn without a death costs no
	// pass. The predicate runs once per agent, in order: it decides and cleans up at once, even if another thread stops
	// an agent meanwhile.
	if (m_retired.load(std::memory_order_relaxed) != 0) {
		erase_if(m_agents, [this, &l_changes, p_track_changes](const std::pair<AgentId, AgentPointer>& p_entry) {
			Agent& l_agent = *p_entry.second;
			if (!l_agent.is_dead()) {
				return false;
			}
			mark_removed(l_agent);
			remove_name(l_agent.get_name(), p_entry.first);
			if (p_track_changes) {
				l_changes.m_removed.emplace_back(p_entry.first, l_agent.get_name());
			}
			return true;
		});
	}

	insert_pending(l_changes, p_track_changes);
	return l_changes;
}

void cam::AgentCollection::insert_pending(BufferChanges& p_changes, const bool p_track_changes) {
	if (pending_count() == 0) {
		return;
	}
	// Taken from every part, part after part, each in the order of its thread; an agent added meanwhile waits for the next
	// boundary
	std::vector<AgentPointer> l_added;
	for (PendingShard& l_shard: m_pending_shards) {
		const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
		std::move(l_shard.m_agents.begin(), l_shard.m_agents.end(), std::back_inserter(l_added));
		l_shard.m_agents.clear();
		l_shard.m_index.clear();
		l_shard.m_indexed = 0;
		l_shard.m_size.store(0, std::memory_order_release);
	}
	for (const AgentPointer& l_agent: l_added) {
		m_agents.insert(std::make_pair(l_agent->get_id(), l_agent));
		add_name(l_agent->get_name(), l_agent->get_id());
		mark_inserted(*l_agent);
		l_agent->publish_observables();  // what was written since its addition, before it runs
		if (p_track_changes) {
			p_changes.m_added.emplace_back(l_agent->get_id(), l_agent->get_name());
		}
	}
}

cam::AgentPointer cam::AgentCollection::get(const AgentId& p_id) const {
	const auto& l_it = m_agents.find(p_id);
	return l_it == m_agents.end() ? nullptr : l_it->second;
}

cam::Agent* cam::AgentCollection::find(const AgentId& p_id) const {
	const auto& l_it = m_agents.find(p_id);
	return l_it == m_agents.end() ? nullptr : l_it->second.get();
}

void cam::AgentCollection::shuffle(std::vector<Agent*>& p_agents) const {
	// Fisher-Yates of the C# (EnvironmentMas.RandomPermutation): a draw in [0, n) for n from the count down to 2, then a
	// swap with the last of the n; no draw with fewer than two elements
	const std::lock_guard<std::mutex> l_lock(m_random_mutex);
	for (size_t l_count = p_agents.size(); l_count > 1;) {
		const size_t l_k = next_index(l_count);
		--l_count;
		std::swap(p_agents[l_count], p_agents[l_k]);
	}
}

size_t cam::AgentCollection::next_index(const size_t p_bound) const {
	if (m_random_engine == RandomEngine::DotNet) {
		return static_cast<size_t>(m_dotnet_random.next(static_cast<std::int32_t>(p_bound)));
	}
	// Bounded draw of Lemire with rejection: the same numbers with every standard library, unlike
	// uniform_int_distribution
	const auto l_bound = static_cast<std::uint32_t>(p_bound);
	std::uint64_t l_product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(m_mt19937())) * l_bound;
	auto l_low = static_cast<std::uint32_t>(l_product);
	if (l_low < l_bound) {
		const std::uint32_t l_threshold = static_cast<std::uint32_t>(0U - l_bound) % l_bound;
		while (l_low < l_threshold) {
			l_product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(m_mt19937())) * l_bound;
			l_low = static_cast<std::uint32_t>(l_product);
		}
	}
	return static_cast<size_t>(l_product >> 32);
}
