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
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <tsl/ordered_map.h>

#include <CPPActressMAS/Agent.h>
#include <CPPActressMAS/util/DotnetRandom.h>
#include <CPPActressMAS/detail/DotnetConcurrentOrder.h>
#include <CPPActressMAS/detail/RecyclingAllocator.hpp>
#include <CPPActressMAS/detail/TurnPool.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	enum class EnvironmentMasMode : std::uint8_t;

	enum class RandomEngine : std::uint8_t;

	/**
	 * The agents of one environment, in the order of their addition, and the turns that run them. During a turn its
	 * collections never change: a stopped or removed agent is only marked, no longer counted, and leaves at the turn
	 * boundary, where the agents added meanwhile come in. A Parallel environment also keeps the order of the C#
	 * (DotnetConcurrentOrder), for its turns and its listings. An agent on the move is kept apart with its mailbox
	 * (freeze), out of the turns, the counts and the searches, until its destination proves that it started
	 * (drop_frozen) or releases it (thaw).
	 **/
	class AgentCollection final {
		friend Environment;

	protected:
		/**
		 * Agents: id, content.
		 **/
		tsl::ordered_map<AgentId, AgentPointer> m_agents;

		/**
		 * Agents by name: name, id.
		 **/
		using NameIndex =
			std::unordered_multimap<std::string, AgentId, std::hash<std::string>, std::equal_to<std::string>,
									RecyclingAllocator<std::pair<const std::string, AgentId>>>;

		/**
		 * The index of the names, read by agents_by_name(): made at the first search by name, up to date from then on. A
		 * model that never searches by name does not pay for it.
		 **/
		mutable NameIndex m_agents_by_name;

		/**
		 * True once the index of the names is made.
		 **/
		mutable std::atomic<bool> m_names_indexed{false};

		/**
		 * Guards the making of the index of the names: several agents of a Parallel turn may ask for it at once.
		 **/
		mutable std::mutex m_names_mutex;

		/**
		 * Guards m_agents and m_agents_by_name against the calls of other threads: the simulation thread writes under the
		 * exclusive lock (turn boundary, removal outside a simulation, arrival of a migrated agent), the public functions of
		 * the environment read under the shared lock; the agents read without it, a turn never meeting a boundary.
		 **/
		mutable std::shared_mutex m_agents_mutex;

		/**
		 * A part of the agents added and not inserted yet, chosen by the thread that adds: its agents in the order of their
		 * addition (an addition costs a lock that no other thread takes but a search; a search scans every part, consulted
		 * only when the inserted agents do not answer), and their number, written under the lock.
		 **/
		struct PendingShard {
			/**
			 * Guards m_agents.
			 **/
			mutable std::mutex m_mutex;

			/**
			 * Agents of this part, in the order of their addition.
			 **/
			std::vector<AgentPointer> m_agents;

			/**
			 * The first m_indexed agents by id, for the searches of a long part (find()).
			 **/
			std::unordered_map<AgentId, AgentPointer> m_index;

			/**
			 * Number of agents in the index: a search adds those that came since the last one.
			 **/
			std::size_t m_indexed = 0;

			/**
			 * Their number, read without the lock.
			 **/
			std::atomic<std::size_t> m_size{0};

			/**
			 * An agent of this part (the caller holds the lock).
			 * @param p_id The agent id
			 * @return The agent, or nullptr
			 **/
			AgentPointer find(const AgentId& p_id);

			/**
			 * Take an agent out of this part (the caller holds the lock).
			 * @param p_id The agent id
			 * @return The agent, or nullptr
			 **/
			AgentPointer take(const AgentId& p_id);
		};

		/**
		 * Number of the parts of the agents added and not inserted yet.
		 **/
		static constexpr std::size_t PENDING_SHARDS = 16;

		/**
		 * Agents added and not inserted yet, in parts chosen by the thread that adds (agents of many threads add at once):
		 * visible at once to every send and search, as the immediate Add of the C#, inserted at the next turn boundary,
		 * part after part, each in the order of its thread (the order between two threads that add at once is not fixed,
		 * as in the C#).
		 **/
		mutable std::array<PendingShard, PENDING_SHARDS> m_pending_shards;

		/**
		 * An agent taken out of the agents and kept apart, with its mailbox, until it is given back or dropped: its
		 * neighbours in m_agents then, and its index.
		 **/
		struct FrozenAgent {
			/**
			 * The agent.
			 **/
			AgentPointer m_agent;

			/**
			 * Id of the agent before it, if any.
			 **/
			std::optional<AgentId> m_previous;

			/**
			 * Id of the agent after it, if any.
			 **/
			std::optional<AgentId> m_next;

			/**
			 * Its index in m_agents.
			 **/
			std::size_t m_index = 0;
		};

		/**
		 * Agents kept apart, by id: written under the exclusive lock of m_agents_mutex, at a turn boundary, read as
		 * m_agents.
		 **/
		std::unordered_map<AgentId, FrozenAgent> m_frozen;


		/**
		 * Threads of a Parallel environment (none otherwise).
		 **/
		std::unique_ptr<TurnPool> m_turn_pool;

		/**
		 * Agents of the current Parallel or SequentialRandom turn (capacity kept from turn to turn).
		 **/
		std::vector<Agent*> m_turn_agents;

		/**
		 * What the agents of the current Parallel turn observe: the observables published by each agent when the turn
		 * began, in the order of the turn; read without a lock by every thread. Filled only when an agent of the turn uses
		 * observables (m_is_observed).
		 **/
		std::vector<std::pair<const Agent*, ObservablesPointer>> m_observed;

		/**
		 * True during a Parallel turn whose agents observe m_observed.
		 **/
		bool m_is_observed = false;

		/**
		 * Order of the agents of a Parallel environment, the one of the ConcurrentDictionary of the C# (null in the
		 * Sequential modes): an agent enters it when it is added and leaves it when it stops or is removed, as the
		 * dictionary of the C#; both are recorded as ranked events and applied, in the order of their ranks, by the next
		 * reader.
		 **/
		std::unique_ptr<DotnetConcurrentOrder<AgentPointer>> m_parallel_order;

		/**
		 * An agent that entered or left the order, not applied to the table yet.
		 **/
		struct OrderEvent {
			/**
			 * Rank among all the events of the collection: the table replays them in this order.
			 **/
			std::uint64_t m_sequence = 0;

			/**
			 * dotnet_string_hash of the name of the agent, computed by the thread that records the event.
			 **/
			std::uint32_t m_hash = 0;

			/**
			 * The agent that enters, kept until the event is applied; null when it leaves.
			 **/
			AgentPointer m_entering;

			/**
			 * The agent that leaves (its identity only, never read).
			 **/
			const Agent* m_leaving = nullptr;

			/**
			 * Name of the agent, copied by the thread that records the event (the reader does not touch the agent).
			 **/
			std::string m_name;

			/**
			 * True if the agent leaves keeping its place, or comes back to the place it kept.
			 **/
			bool m_keep_place = false;
		};

		/**
		 * One part of the events of the order, filled by the threads that take it: adding or stopping agents from the
		 * threads of a turn does not wait on one lock.
		 **/
		struct OrderShard {
			/**
			 * Guards m_events.
			 **/
			std::mutex m_mutex;

			/**
			 * Events of this part, in the order of their thread.
			 **/
			std::vector<OrderEvent> m_events;

			/**
			 * Their number, read without the lock.
			 **/
			std::atomic<std::size_t> m_size{0};
		};

		/**
		 * Events of the order not applied yet, by part.
		 **/
		mutable std::array<OrderShard, PENDING_SHARDS> m_order_shards;

		/**
		 * Next rank of an event: every thread that adds or stops an agent takes one.
		 **/
		std::atomic<std::uint64_t> m_order_sequence{0};

		/**
		 * The events taken from the parts, kept with their capacity from one reading to the next.
		 **/
		mutable std::array<std::vector<OrderEvent>, PENDING_SHARDS> m_order_runs;

		/**
		 * The events of m_order_runs by rank, for one reading.
		 **/
		mutable std::vector<OrderEvent*> m_order_ranked;

		/**
		 * Guards m_parallel_order, m_order_runs and m_parallel_snapshot: the reader that applies the events and makes
		 * the copy.
		 **/
		mutable std::mutex m_parallel_order_mutex;

		/**
		 * The agents of m_parallel_order in its order, made again at the first read after a change (null until then).
		 **/
		mutable std::shared_ptr<const std::vector<AgentPointer>> m_parallel_snapshot;

		/**
		 * Places kept in m_parallel_order by the agents kept apart, guarded as it.
		 **/
		mutable std::unordered_map<const Agent*, DotnetConcurrentOrder<AgentPointer>::Place> m_parallel_places;

		/**
		 * Dead agents still in m_agents (stopped or removed during a turn, erased at the next boundary): not counted.
		 **/
		std::atomic<size_t> m_retired{0};

		/**
		 * True while a start() or a continue_simulation() runs, turn boundaries included: a removal is then deferred to
		 * the next boundary, whatever the thread.
		 **/
		std::atomic<bool> m_simulation_running{false};

		/**
		 * Environment mode.
		 **/
		EnvironmentMasMode m_environment_mas_mode;

		/**
		 * True if setup() runs alone at the first turn of an agent; false to run it in the same turn as see and action.
		 **/
		bool m_run_setup_separately;

		/**
		 * Seed of the random generator.
		 **/
		unsigned int m_seed;

		/**
		 * Random generator of this environment (random order, random_agent): mt19937 or DotnetRandom.
		 **/
		RandomEngine m_random_engine;

		/**
		 * The mt19937 generator (RandomEngine::Mt19937).
		 **/
		mutable std::mt19937 m_mt19937;

		/**
		 * The generator of .NET (RandomEngine::DotNet).
		 **/
		mutable DotnetRandom m_dotnet_random;

		/**
		 * Guards the generators: several threads of a Parallel turn may draw.
		 **/
		mutable std::mutex m_random_mutex;

	private:
		/**
		 * The index of the names, made by the first call (the caller holds the lock, or calls during a turn).
		 * @return The index
		 **/
		[[nodiscard]] const NameIndex& agents_by_name() const;

		/**
		 * Add the (name, id) entry of an agent to the name index, once it is made.
		 * @param p_name The agent name
		 * @param p_id The agent id
		 **/
		void add_name(const std::string& p_name, const AgentId& p_id);

		/**
		 * Remove the (name, id) entry of an agent from the name index.
		 * @param p_name The agent name
		 * @param p_id The agent id
		 **/
		void remove_name(const std::string& p_name, const AgentId& p_id);

		/**
		 * Mark an agent inserted in the collection; counted retired if it was stopped before.
		 * @param p_agent The agent
		 **/
		void mark_inserted(Agent& p_agent);

		/**
		 * Mark an agent out of the collection; no longer counted retired if it was.
		 * @param p_agent The agent
		 **/
		void mark_removed(Agent& p_agent);

		/**
		 * Take the observables of the agents of the Parallel turn that begins, if one of them uses observables.
		 **/
		void observe_turn();

		/**
		 * Put agents in a random order (Fisher-Yates shuffle).
		 * @param p_agents The agents
		 **/
		void shuffle(std::vector<Agent*>& p_agents) const;

		/**
		 * Uniform index in [0, p_bound) from the generator of this environment; the caller holds m_random_mutex.
		 * @param p_bound The exclusive bound, at least 1
		 * @return The index
		 **/
		size_t next_index(size_t p_bound) const;

		/**
		 * The part of the agents added and not inserted yet of the calling thread.
		 * @return The part
		 **/
		PendingShard& pending_shard() const;

		/**
		 * Number of agents added and not inserted yet, the sum of the parts (0 most of the time: no lock then).
		 * @return The number
		 **/
		[[nodiscard]] std::size_t pending_count() const;

		/**
		 * The agents added and not inserted yet that pass a test, in their order of addition.
		 * @param p_keep The test
		 * @return The agents
		 **/
		template<typename F> [[nodiscard]] std::vector<AgentPointer> pending_where(F p_keep) const;

	public:
		/**
		 * Create a collection of agents.
		 * @param p_environment_mas_mode Execution mode of the turns
		 * @param p_seed Seed of the random order
		 * @param p_random_engine Generator of the random order and of random_agent
		 * @param p_run_setup_separately True if setup() runs alone at the first turn of an agent
		 **/
		explicit AgentCollection(const EnvironmentMasMode& p_environment_mas_mode, unsigned int p_seed,
								 RandomEngine p_random_engine, bool p_run_setup_separately = true);

		/**
		 * Nothing to delete.
		 **/
		~AgentCollection() = default;

		/**
		 * Return number of agents, the stopped or removed ones excluded.
		 * @return Number of agents
		 **/
		[[nodiscard]] size_t count() const;

		/**
		 * Add an agent: visible at once to every send and search, inserted at the next turn boundary, run from the turn
		 * after it (any thread).
		 * @param p_agent Agent to add
		 **/
		void add(AgentPointer p_agent);

		/**
		 * An agent added and not inserted yet, shared: it stays alive while the caller uses it, even if removed meanwhile.
		 * @param p_id The agent id
		 * @return The agent, or nullptr
		 **/
		[[nodiscard]] AgentPointer get_pending(const AgentId& p_id) const;

		/**
		 * The agents added and not inserted yet, in their order of addition (none when there are none, without any lock).
		 * @return The agents
		 **/
		[[nodiscard]] std::vector<AgentPointer> pending_agents() const;

		/**
		 * The agents added and not inserted yet that bear a name, in their order of addition.
		 * @param p_name The name
		 * @return The agents
		 **/
		[[nodiscard]] std::vector<AgentPointer> pending_named(const std::string& p_name) const;

		/**
		 * The first living agent whose name contains a fragment, in the order of the inserted agents (the caller holds
		 * the lock, or calls during a turn).
		 * @param p_fragment The fragment
		 * @param p_skip Agents passed over, if given
		 * @return The agent, held by the collection, or null
		 **/
		[[nodiscard]] Agent* first_like(const std::string& p_fragment, const std::unordered_set<AgentId>* p_skip) const;

		/**
		 * The first living agent whose name contains a fragment, in the order of a parallel turn (has_parallel_order()),
		 * the agents added and not inserted yet included.
		 * @param p_fragment The fragment
		 * @param p_skip Agents passed over, if given
		 * @return The agent, or null
		 **/
		[[nodiscard]] AgentPointer first_in_parallel_order(const std::string& p_fragment,
														   const std::unordered_set<AgentId>* p_skip) const;

		/**
		 * The first living agent added and not inserted yet whose name matches, in the order of addition.
		 * @param p_name The name, or a fragment of it
		 * @param p_is_fragment If true, the names that contain p_name
		 * @param p_skip Agents passed over, if given
		 * @return The agent, or null
		 **/
		[[nodiscard]] AgentPointer first_pending(const std::string& p_name, bool p_is_fragment,
												 const std::unordered_set<AgentId>* p_skip) const;

		/**
		 * Take out at once an agent added and not inserted yet (any thread), as the immediate Remove of the C#
		 * @param p_id The agent id
		 * @return The agent if it was waiting for its insertion, else nullptr: its last holder destroys it, outside the locks
		 **/
		[[nodiscard]] AgentPointer take_pending(const AgentId& p_id);

		/**
		 * True while a start() or a continue_simulation() runs (removals are deferred to the next boundary).
		 * @return True during a simulation
		 **/
		[[nodiscard]] bool is_simulation_running() const {
			return m_simulation_running.load(std::memory_order_acquire);
		}

		/**
		 * Mark the start or the end of a simulation, under the exclusive lock: a removal from another thread then sees it
		 * before it erases anything (simulation thread only).
		 * @param p_running True at the start, false at the end
		 **/
		void set_simulation_running(bool p_running);

		/**
		 * Remove an inserted agent at once unless a simulation runs, under the exclusive lock (any thread); the caller
		 * marks it otherwise, and the next boundary erases it.
		 * @param p_id The agent id
		 * @return True if the agent was erased (or unknown), false if a simulation runs
		 **/
		bool remove_unless_running(const AgentId& p_id);

		/**
		 * Insert an agent at once, outside any turn (turn boundary only: arrival of a migrated agent).
		 * @param p_agent Agent to insert
		 **/
		void insert(const AgentPointer& p_agent);

		/**
		 * Returns a randomly selected agent: one draw in [0, number of agents) over the agents in their order, as
		 * RandomAgent of the C#, one draw all the same when no agent is left.
		 * @return Random agent id, or nothing when no agent is left
		 **/
		[[nodiscard]] std::optional<AgentId> random_agent() const;

		/**
		 * True for a Parallel environment, whose agents follow the order of the dictionary of the C#.
		 * @return True if Parallel
		 **/
		[[nodiscard]] bool has_parallel_order() const { return m_parallel_order != nullptr; }

		/**
		 * The agents of a Parallel environment in the order of the dictionary of the C# (any thread): the agents added and
		 * not inserted yet are among them, the stopped and removed ones are not (one may stop after the copy).
		 * @return An immutable copy, shared until the next change
		 **/
		[[nodiscard]] std::shared_ptr<const std::vector<AgentPointer>> parallel_order() const;

		/**
		 * An agent enters the order of a Parallel environment (added, or arrived by migration); nothing otherwise.
		 * @param p_agent The agent
		 **/
		void enter_parallel_order(const AgentPointer& p_agent);

		/**
		 * An agent leaves the order of a Parallel environment (stopped or removed); nothing if it is not in it.
		 * @param p_agent The agent
		 **/
		void leave_parallel_order(const Agent& p_agent);

		/**
		 * Applies to the table the events recorded so far, in the order of their ranks (m_parallel_order_mutex held).
		 * @param p_released Receives the agents that left the table, to release once the lock is left
		 * @return The copy of the order made stale by them, to release once the lock is left (null if none)
		 **/
		std::shared_ptr<const std::vector<AgentPointer>>
		apply_order_events(std::vector<AgentPointer>& p_released) const;

		/**
		 * The inserted and living agents of a Parallel environment in the order of the C#, for a turn: they stay in the
		 * collection until its end, so no copy of the order is made.
		 * @param p_agents Filled with them
		 **/
		void parallel_turn_agents(std::vector<Agent*>& p_agents) const;

		/**
		 * Records an event of the order in the part of this thread.
		 * @param p_event The event, its rank given here
		 **/
		void record_order_event(OrderEvent p_event);

		/**
		 * Return true if the agent exists.
		 * @param p_id The agent id
		 * @return True if exists
		 **/
		[[nodiscard]] bool contains(const AgentId& p_id) const;

		/**
		 * Return true if the agent is here in any state: inserted, kept apart, or added and not inserted yet.
		 * @param p_id The agent id
		 * @return True if here
		 **/
		[[nodiscard]] bool holds(const AgentId& p_id) const;

		/**
		 * Remove agent from the collection and from the name index at once, outside any turn; unknown ids are ignored.
		 * @param p_id The agent id
		 **/
		void remove(const AgentId& p_id);

		/**
		 * Get agent by id.
		 * @param p_id The agent id
		 * @return The agent
		 **/
		AgentPointer get(const AgentId& p_id) const;

		/**
		 * Agent by id, without sharing its ownership: valid until the next turn boundary, where agents are removed.
		 * @param p_id The agent id
		 * @return The agent, or nullptr
		 **/
		[[nodiscard]] Agent* find(const AgentId& p_id) const;

		/**
		 * Take an agent out of the agents and keep it apart, with its mailbox, at a turn boundary: neither counted, nor
		 * listed, nor found by name, nor run, until thaw() or drop_frozen().
		 * @param p_id The agent id
		 * @return True if the agent was there
		 **/
		bool freeze(const AgentId& p_id);

		/**
		 * An agent kept apart, read as find(): valid until the next turn boundary.
		 * @param p_id The agent id
		 * @return The agent, or nullptr
		 **/
		[[nodiscard]] Agent* get_frozen(const AgentId& p_id) const;

		/**
		 * Number of agents kept apart.
		 * @return The number
		 **/
		[[nodiscard]] std::size_t frozen_count() const { return m_frozen.size(); }

		/**
		 * Give an agent kept apart back to the agents, at its place: before the agent that followed it, else after the
		 * one that preceded it, else at its index; its setup does not run again.
		 * @param p_id The agent id
		 * @return The agent, or nullptr if it was not kept apart
		 **/
		AgentPointer thaw(const AgentId& p_id);

		/**
		 * Forget an agent kept apart.
		 * @param p_id The agent id
		 * @return The agent, its mailbox with it, or nullptr if it was not kept apart
		 **/
		AgentPointer drop_frozen(const AgentId& p_id);

		/**
		 * Run one turn.
		 **/
		void run_turn();

		/**
		 * What a turn boundary changed: (id, name) of the agents inserted and removed.
		 **/
		struct BufferChanges {
			/**
			 * (id, name) of the agents inserted.
			 **/
			std::vector<std::pair<AgentId, std::string>> m_added;

			/**
			 * (id, name) of the agents removed.
			 **/
			std::vector<std::pair<AgentId, std::string>> m_removed;
		};

		/**
		 * Add new agents, remove dead ones.
		 * @param p_track_changes If true, report the inserted and removed agents (directory events)
		 * @return The changes (empty unless tracked)
		 **/
		BufferChanges process_buffers(bool p_track_changes = false);

		// Delete copy constructor
		AgentCollection(const AgentCollection&) = delete;

		AgentCollection& operator=(const AgentCollection&) = delete;

	private:
		/**
		 * Insert the agents added since the previous boundary, in their order of addition; the caller holds the exclusive
		 * lock.
		 * @param p_changes Receives the inserted agents when tracked
		 * @param p_track_changes If true, report them
		 **/
		void insert_pending(BufferChanges& p_changes, bool p_track_changes);

		/**
		 * Remove an inserted agent from the collection and from the name index; the caller holds the exclusive lock;
		 * unknown ids are ignored.
		 * @param p_id The agent id
		 **/
		void remove_locked(const AgentId& p_id);
	};
} // namespace cam
