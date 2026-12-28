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
#include <CPPActressMAS/detail/RecyclingAllocator.hpp>
#include <CPPActressMAS/detail/TurnPool.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	enum class Mode : std::uint8_t;

	enum class RandomEngine : std::uint8_t;

	/**
	 * The agents of one environment, in the order of their addition, and the turns that run them. During a turn its
	 * collections never change: a stopped or removed agent is only marked, no longer counted, and leaves at the turn
	 * boundary, where the agents added meanwhile come in. An agent on the move is kept apart with its mailbox (freeze),
	 * out of the turns, the counts and the searches, until its destination proves that it started (drop_frozen) or
	 * releases it (thaw).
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
		 * The index of the names, read by agents_by_name(): made at the first search by name, up to date from then on.
		 * A model that never searches by name does not pay for it.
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
		 * Guards m_agents and m_agents_by_name against the calls of other threads: the simulation thread writes under
		 * the exclusive lock (turn boundary, removal outside a simulation, arrival of a migrated agent), the public
		 * functions of the environment read under the shared lock; the agents read without it, a turn never meeting a
		 * boundary.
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
			 * The first m_indexed agents by id, for the searches of a long part (find()); its memory serves again at the next
			 * turn.
			 **/
			std::unordered_map<AgentId, AgentPointer, std::hash<AgentId>, std::equal_to<AgentId>,
							   RecyclingAllocator<std::pair<const AgentId, AgentPointer>>>
				m_index;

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

			/**
			 * Its rank among the agents ever inserted.
			 **/
			std::uint64_t m_order = 0;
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
		 * True while m_turn_agents is still the list of a Parallel turn: no agent came in or left since it was made.
		 **/
		bool m_is_turn_kept = false;

		/**
		 * How many agents were ever inserted.
		 **/
		std::uint64_t m_inserted = 0;

		/**
		 * The agents removed during a simulation before their insertion: another agent may look at them until the end of
		 * the turn.
		 **/
		std::vector<AgentPointer> m_left;

		/**
		 * True while m_left holds an agent: a boundary with none to let go takes no lock.
		 **/
		std::atomic<bool> m_has_left{false};

		/**
		 * Guards m_left. Those who add to it hold m_agents_mutex too, shared: no simulation begins meanwhile.
		 **/
		std::mutex m_left_mutex;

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
		Mode m_environment_mas_mode;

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
		 * The mt19937 generator (RandomEngine::Mt19937), made at its first draw: most simulations draw nothing.
		 **/
		mutable std::optional<std::mt19937> m_mt19937;

		/**
		 * The generator of .NET (RandomEngine::DotNet), made at its first draw.
		 **/
		mutable std::optional<DotnetRandom> m_dotnet_random;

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
		 * @param p_order Its rank among the agents ever inserted
		 **/
		void mark_inserted(Agent& p_agent, std::uint64_t p_order);

		/**
		 * Mark an agent out of the collection; no longer counted retired if it was.
		 * @param p_agent The agent
		 **/
		void mark_removed(Agent& p_agent);

		/**
		 * Make the list of the living agents, in the order of their addition.
		 **/
		void list_turn_agents();

		/**
		 * Let go of the agents removed before their insertion (m_left).
		 **/
		void release_left();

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
		 * The mt19937 generator, seeded at its first draw; the caller holds m_random_mutex.
		 * @return The generator
		 **/
		std::mt19937& mt19937() const;

		/**
		 * The generator of .NET, seeded at its first draw; the caller holds m_random_mutex.
		 * @return The generator
		 **/
		DotnetRandom& dotnet_random() const;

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
		explicit AgentCollection(const Mode& p_environment_mas_mode, unsigned int p_seed, RandomEngine p_random_engine,
								 bool p_run_setup_separately);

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
		 * True if count() is 0: with one agent inserted, the agents that wait are not counted.
		 * @return True without agent
		 **/
		[[nodiscard]] bool is_empty() const;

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
		 * The first living agent added and not inserted yet whose name matches, in the order of addition.
		 * @param p_name The name, or a fragment of it
		 * @param p_is_fragment If true, the names that contain p_name
		 * @param p_skip Agents passed over, if given
		 * @return The agent, or null
		 **/
		[[nodiscard]] AgentPointer first_pending(const std::string& p_name, bool p_is_fragment,
												 const std::unordered_set<AgentId>* p_skip) const;

		/**
		 * Take out at once an agent added and not inserted yet (any thread), as the immediate Remove of the C#; the
		 * caller holds m_agents_mutex, shared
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
		 * Mark the start of a simulation, under the exclusive lock (a removal from another thread then sees it before it
		 * erases anything), or its end (simulation thread only).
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
		 * @param p_reads_around True when agents may stand in a space: what is around them is read ahead
		 **/
		void run_turn(bool p_reads_around = false);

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
