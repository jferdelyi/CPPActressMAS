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
#include <iterator>
#include <random>
#include <thread>

#include <CPPActressMAS/EnvironmentConfig.h>

#include "ReadAhead.h"

namespace {

	// The agent read ahead during a turn: how many places before its own turn, and how much of it, with the start of what
	// its class adds to Agent: for an agent of a grid, what it shows and where it stands
	constexpr std::size_t READ_AHEAD_AGENTS = 4;
	constexpr std::size_t READ_AHEAD_BYTES = sizeof(cam::Agent) + 256;

	// Then, once the agent itself has come, what is around it on its grid: it will look there
	constexpr std::size_t READ_AROUND_AGENTS = 2;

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
		m_environment_mas_mode(p_environment_mas_mode),
		m_run_setup_separately(p_run_setup_separately),
		m_seed(p_seed),
		m_random_engine(p_random_engine) {}

bool cam::AgentCollection::is_empty() const {
	return m_agents.size() == m_retired.load(std::memory_order_relaxed) && pending_count() == 0;
}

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
	p_agent->order() = Agent::NOT_INSERTED;
	p_agent->enrol();  // the others see what its constructor showed as soon as they may find it
	// Counted under the lock, after the push: a search that counts the agent finds it
	PendingShard& l_shard = pending_shard();
	const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
	l_shard.m_agents.push_back(std::move(p_agent));
	l_shard.m_size.store(l_shard.m_agents.size(), std::memory_order_release);
}

cam::AgentPointer cam::AgentCollection::PendingShard::find(const AgentId& p_id) {
	// The last ones first, before any index: an agent often writes to the one it just added
	const auto l_last = m_agents.rbegin() + static_cast<std::ptrdiff_t>(std::min(m_agents.size(), SCANNED_AGENTS));
	const auto l_found = std::find_if(m_agents.rbegin(), l_last,
									  [&p_id](const AgentPointer& p_agent) { return p_agent->get_id() == p_id; });
	if (l_found != l_last) {
		return *l_found;
	}
	if (m_agents.size() <= SCANNED_AGENTS) {
		return nullptr;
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
		if (l_shard.m_size.load(std::memory_order_acquire) == 0) {
			continue;
		}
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
	l_removed->mark_dead();
	if (!m_simulation_running.load(std::memory_order_acquire)) {
		l_removed->withdraw();
		return l_removed;
	}
	{
		const std::lock_guard<std::mutex> l_lock(m_left_mutex);
		m_left.push_back(l_removed);  // an agent may be looking at it: the boundary lets it go
	}
	m_has_left = true;
	// The simulation ended meanwhile: either its end sees m_has_left, or it is seen here, and the agent is taken back.
	// None begins under the shared lock of the caller
	if (!m_simulation_running) {
		const std::lock_guard<std::mutex> l_lock(m_left_mutex);
		if (std::erase(m_left, l_removed) != 0) {
			l_removed->withdraw();
		}
	}
	return l_removed;
}

void cam::AgentCollection::set_simulation_running(const bool p_running) {
	if (p_running) {
		// Under the exclusive lock: whoever removes an agent under it, or under the shared one, sees no simulation begin
		const std::unique_lock<std::shared_mutex> l_lock(m_agents_mutex);
		m_simulation_running = true;
		m_is_turn_kept = false;  // an agent may have been changed between two simulations
		return;
	}
	m_simulation_running = false;  // before m_has_left is read (take_pending)
	release_left();
}

void cam::AgentCollection::release_left() {
	if (!m_has_left) {
		return;
	}
	std::vector<AgentPointer> l_left;  // destroyed after the lock, by their last holder
	const std::lock_guard<std::mutex> l_lock(m_left_mutex);
	l_left.swap(m_left);
	m_has_left = false;
	for (const AgentPointer& l_agent: l_left) {
		l_agent->withdraw();
	}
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
}

std::optional<cam::AgentId> cam::AgentCollection::random_agent() const {
	const auto l_draw = [this](const std::size_t p_count) {
		const std::lock_guard<std::mutex> l_lock(m_random_mutex);
		return next_index(p_count);
	};
	// No agent stopped since the last boundary: the draw is the place of the agent, nothing is copied
	if (m_retired.load(std::memory_order_relaxed) == 0 && !m_agents.empty() && pending_count() == 0) {
		return m_agents.nth(l_draw(m_agents.size()))->first;
	}
	// The living agents are copied first: a Parallel turn may stop one between the count and the pick; the agents added
	// and not inserted yet come last, as in the order of addition of the C#
	std::vector<AgentId> l_alive;
	l_alive.reserve(m_agents.size());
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
	if (l_alive.empty()) {
		const std::lock_guard<std::mutex> l_lock(m_random_mutex);
		// The C# draws Next(0) then throws: the draw is kept, the exception is not
		if (m_random_engine == RandomEngine::DotNet) {
			dotnet_random().next(0);
		} else {
			(void) mt19937()();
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
	FrozenAgent l_frozen{l_it->second, std::nullopt, std::nullopt, l_index, l_it->second->order()};
	if (l_index > 0) {
		l_frozen.m_previous = std::prev(l_it)->first;
	}
	if (std::next(l_it) != m_agents.end()) {
		l_frozen.m_next = std::next(l_it)->first;
	}
	Agent& l_agent = *l_it->second;
	remove_name(l_agent.get_name(), p_id);
	mark_removed(l_agent);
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
	l_agent->order() = l_frozen.m_order;  // it comes back to its place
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
	return l_agent;
}

void cam::AgentCollection::mark_inserted(Agent& p_agent) {
	m_is_turn_kept = false;
	// Stopped before its insertion: counted now, the stop did not see it inserted
	if (const std::uint8_t l_old = p_agent.m_state.fetch_or(Agent::INSERTED, std::memory_order_relaxed);
		(l_old & Agent::DEAD) != 0 && (l_old & Agent::INSERTED) == 0) {
		p_agent.m_commons->set_stopped(true);  // it leaves at the next boundary only
		m_retired.fetch_add(1, std::memory_order_relaxed);
	}
	p_agent.order() = m_inserted++;
	p_agent.enrol();
}

void cam::AgentCollection::mark_removed(Agent& p_agent) {
	m_is_turn_kept = false;
	// A dead agent in the collection was counted, by its stop or by its insertion
	constexpr auto l_keep = static_cast<std::uint8_t>(~Agent::INSERTED);
	if (const std::uint8_t l_old = p_agent.m_state.fetch_and(l_keep, std::memory_order_relaxed);
		(l_old & Agent::DEAD) != 0 && (l_old & Agent::INSERTED) != 0) {
		m_retired.fetch_sub(1, std::memory_order_relaxed);
	}
	p_agent.withdraw();
}

void cam::AgentCollection::list_turn_agents() {
	m_turn_agents.clear();
	for (const auto& [l_id, l_agent]: m_agents) {
		if (!l_agent->is_dead()) {
			m_turn_agents.push_back(l_agent.get());
		}
	}
}

void cam::AgentCollection::run_turn(const bool p_reads_around) {
	// The collections do not change during the turn: a removal marks the agent and the boundary erases it

	// Sequential: an agent removed earlier in the turn is skipped by run_turn(), as the C# (ContainsKey)
	if (m_environment_mas_mode == EnvironmentMasMode::Sequential) {
		for (auto& [l_agent_id, l_agent]: m_agents) {
			l_agent->run_turn(m_run_setup_separately);
		}

		// Parallel: every agent alive at the start of the turn at once, as Parallel.Invoke of the C#, which guarantees no
		// order; an agent added and not inserted yet runs from the next turn; an agent of this snapshot runs even if it is
		// removed meanwhile, as in the C#
	} else if (m_environment_mas_mode == EnvironmentMasMode::Parallel) {
		// The list is kept while no agent comes in, leaves or stops: making it reads every agent, one after the other
		if (!m_is_turn_kept || m_retired.load(std::memory_order_relaxed) != 0) {
			list_turn_agents();
			m_is_turn_kept = true;
		}
		m_turn_pool->run(m_turn_agents, m_run_setup_separately);

		// Sequential, in a random order drawn each turn
	} else {
		// Agents kept in a member: no large allocation per turn. The collection keeps every agent until the turn
		// boundary; an agent removed during the turn is skipped by run_turn(), as the C# (ContainsKey).
		list_turn_agents();
		shuffle(m_turn_agents);
		const auto l_count = m_turn_agents.size();
		for (size_t l_index = 0; l_index < l_count; l_index++) {
			if (l_index + READ_AHEAD_AGENTS < l_count) {
				read_ahead(m_turn_agents[l_index + READ_AHEAD_AGENTS], READ_AHEAD_BYTES);
			}
			if (p_reads_around && l_index + READ_AROUND_AGENTS < l_count) {
				const auto* const l_shown =
					m_turn_agents[l_index + READ_AROUND_AGENTS]->m_shown.load(std::memory_order_acquire);
				if (const auto l_place = l_shown ? l_shown->place() : detail::ShownView::Place{}; l_place.m_cell) {
					read_ahead_around(l_place.m_cell, l_place.m_row_bytes);
				}
			}
			m_turn_agents[l_index]->run_turn(m_run_setup_separately);
		}
	}
}

cam::AgentCollection::BufferChanges cam::AgentCollection::process_buffers(const bool p_track_changes) {
	BufferChanges l_changes;
	release_left();
	// Most turns change nothing: no lock for them; an agent that arrives meanwhile waits for the next boundary
	if (m_retired.load(std::memory_order_relaxed) == 0 && pending_count() == 0) {
		return l_changes;
	}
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
	l_added.reserve(pending_count());
	for (PendingShard& l_shard: m_pending_shards) {
		if (l_shard.m_size.load(std::memory_order_acquire) == 0) {
			continue;
		}
		const std::lock_guard<std::mutex> l_lock(l_shard.m_mutex);
		std::move(l_shard.m_agents.begin(), l_shard.m_agents.end(), std::back_inserter(l_added));
		l_shard.m_agents.clear();
		l_shard.m_index.clear();
		l_shard.m_indexed = 0;
		l_shard.m_size.store(0, std::memory_order_release);
	}
	// Room at once for a crowd; a few agents more grow the index as it goes
	if (l_added.size() > m_agents.size()) {
		m_agents.reserve(m_agents.size() + l_added.size());
	}
	for (AgentPointer& l_added_agent: l_added) {
		Agent& l_agent = *l_added_agent;
		m_agents.emplace(l_agent.get_id(), std::move(l_added_agent));
		add_name(l_agent.get_name(), l_agent.get_id());
		mark_inserted(l_agent);
		if (p_track_changes) {
			p_changes.m_added.emplace_back(l_agent.get_id(), l_agent.get_name());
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
	// Fisher-Yates of the C# (EnvironmentMas.RandomPermutation): a draw in [0, n) for n from the count down to 2, then
	// a swap with the last of the n; no draw with fewer than two elements
	const std::lock_guard<std::mutex> l_lock(m_random_mutex);
	for (size_t l_count = p_agents.size(); l_count > 1;) {
		const size_t l_k = next_index(l_count);
		--l_count;
		std::swap(p_agents[l_count], p_agents[l_k]);
	}
}

std::mt19937& cam::AgentCollection::mt19937() const {
	return m_mt19937 ? *m_mt19937 : m_mt19937.emplace(m_seed);
}

cam::DotnetRandom& cam::AgentCollection::dotnet_random() const {
	return m_dotnet_random ? *m_dotnet_random : m_dotnet_random.emplace(static_cast<std::int32_t>(m_seed));
}

size_t cam::AgentCollection::next_index(const size_t p_bound) const {
	if (m_random_engine == RandomEngine::DotNet) {
		return static_cast<size_t>(dotnet_random().next(static_cast<std::int32_t>(p_bound)));
	}
	// Bounded draw of Lemire with rejection: the same numbers with every standard library, unlike
	// uniform_int_distribution
	const auto l_bound = static_cast<std::uint32_t>(p_bound);
	std::uint64_t l_product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(mt19937()())) * l_bound;
	auto l_low = static_cast<std::uint32_t>(l_product);
	if (l_low < l_bound) {
		const std::uint32_t l_threshold = static_cast<std::uint32_t>(0U - l_bound) % l_bound;
		while (l_low < l_threshold) {
			l_product = static_cast<std::uint64_t>(static_cast<std::uint32_t>(mt19937()())) * l_bound;
			l_low = static_cast<std::uint32_t>(l_product);
		}
	}
	return static_cast<size_t>(l_product >> 32);
}
