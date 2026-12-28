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
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <stdexcept>
#include <thread>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>
#include <utility>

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
	 * Something that the agents of an environment share, and that follows its turns.
	 **/
	class Follower {
	public:
		/**
		 * Default destructor.
		 **/
		virtual ~Follower() = default;

		/**
		 * A simulation begins, before it changes anything.
		 **/
		virtual void begin_run() {}

		/**
		 * A turn begins: what waited for it is applied, before any agent runs.
		 * @param p_is_parallel True if its agents run at once
		 **/
		virtual void begin_turn(bool p_is_parallel) = 0;

		/**
		 * The turn ended: what its agents changed in Parallel mode takes effect.
		 **/
		virtual void end_turn() = 0;

		/**
		 * The simulation is on hold: no agent runs until the next turn.
		 **/
		virtual void rest() {}

		/**
		 * An agent stopped and stays in its place for now (any thread); or those that did are about to leave.
		 * @param p_has_stopped True when an agent stops
		 **/
		virtual void set_stopped([[maybe_unused]] bool p_has_stopped) {}
	};

	/**
	 * What the agents of an environment have in common: the turn, the spaces they share, and the questions that wait for
	 * replies. The environment declares it before its agents, so it outlives them; an agent kept longer than its
	 * environment is detached from it.
	 **/
	class Commons final {
	public:
		/**
		 * What the turns are: one value, for a flock asks it at each agent it sees.
		 **/
		enum class Turns : std::uint8_t {
			OneByOne,  // never at once so far: a view has one state only
			Between,  // at once before, not now
			AtOnce  // a Parallel turn runs
		};

		/**
		 * The turn. Whoever goes through many agents keeps a copy: a loop reads it faster than what the agents share.
		 **/
		struct Now {
			std::uint64_t m_begun = 0;  // the number of turns begun
			Turns m_turns = Turns::OneByOne;

			/**
			 * How many turns began, the current one included.
			 * @return 0 before the first turn
			 **/
			[[nodiscard]] std::uint64_t begun() const { return m_begun; }

			/**
			 * True while the agents of a Parallel turn run.
			 * @return True during such a turn
			 **/
			[[nodiscard]] bool is_parallel_turn() const { return m_turns == Turns::AtOnce; }

			/**
			 * Whether a Parallel turn ever began.
			 * @return True from the first Parallel turn on
			 **/
			[[nodiscard]] bool had_parallel_turn() const { return m_turns != Turns::OneByOne; }
		};

	private:
		/**
		 * Guards m_questions: opened and closed by the agents of the turn, read by whoever sends.
		 **/
		mutable std::shared_mutex m_questions_mutex;

		/**
		 * Who waits at each reply address.
		 **/
		std::unordered_map<AgentId, Asker*> m_questions;

		/**
		 * The size of m_questions, read without the lock.
		 **/
		std::atomic<std::size_t> m_open{0};

		/**
		 * The turn.
		 **/
		Now m_now;

		/**
		 * True once a space gives places to the agents (ShownView::place).
		 **/
		bool m_has_places = false;

		/**
		 * True while a simulation runs.
		 **/
		std::atomic<bool> m_is_running{false};

		/**
		 * The thread of the simulation while it is between two turns; no thread otherwise.
		 **/
		std::atomic<std::thread::id> m_between{};

		/**
		 * The thread that runs the agents one after the other, during such a turn; no thread otherwise.
		 **/
		std::atomic<std::thread::id> m_acting{};

		/**
		 * A space and the next one: the list only grows, so it is read without a lock.
		 **/
		struct Node {
			std::type_index m_type;
			std::unique_ptr<Follower> m_space;
			Node* m_next;
		};

		/**
		 * The last space made.
		 **/
		std::atomic<Node*> m_spaces{nullptr};

		/**
		 * Held to make a space.
		 **/
		std::mutex m_spaces_mutex;

		/**
		 * No agent runs any more.
		 **/
		void leave_turn() {
			m_acting.store(std::thread::id(), std::memory_order_relaxed);
			if (m_now.m_turns == Turns::AtOnce) {
				m_now.m_turns = Turns::Between;
			}
		}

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
		 * Detach the agents that still wait, and drop the spaces.
		 **/
		~Commons();

		/**
		 * A simulation begins or ends (environment only). At its end, what waited for a turn is applied.
		 * @param p_is_running True when it begins
		 **/
		void set_running(bool p_is_running);

		/**
		 * A turn begins (environment only).
		 * @param p_is_parallel True if its agents run at once
		 **/
		void begin_turn(bool p_is_parallel);

		/**
		 * The agents of the turn have run (environment only).
		 **/
		void end_turn();

		/**
		 * The simulation is on hold (environment only).
		 **/
		void rest();

		/**
		 * The simulation thread enters or leaves what runs between two turns (environment only).
		 * @param p_is_between True when it enters
		 **/
		void set_between(const bool p_is_between) {
			m_between.store(p_is_between ? std::this_thread::get_id() : std::thread::id(),
							std::memory_order_relaxed);  // each thread only looks for itself in it
		}

		/**
		 * An agent stops, once its views say so (any thread); or those that stopped are about to leave (environment only).
		 * @param p_has_stopped True when an agent stops
		 **/
		void set_stopped(const bool p_has_stopped) {
			for (const Node* l_node = m_spaces.load(); l_node; l_node = l_node->m_next) {
				l_node->m_space->set_stopped(p_has_stopped);
			}
		}

		/**
		 * True if this thread runs the agents one after the other: nobody else looks at a space, which may change at once.
		 * @return False on another thread, between two turns and during a Parallel turn
		 **/
		[[nodiscard]] bool is_acting_alone() const {
			return m_acting.load(std::memory_order_relaxed) == std::this_thread::get_id();
		}

		/**
		 * How many turns began in this environment, the current one included.
		 * @return 0 before the first turn
		 **/
		[[nodiscard]] std::uint64_t begun() const { return m_now.begun(); }

		/**
		 * True while the agents of a Parallel turn run: what one changes, the others read at the next turn.
		 * @return True during such a turn
		 **/
		[[nodiscard]] bool is_parallel_turn() const { return m_now.is_parallel_turn(); }

		/**
		 * Whether a Parallel turn ever began: without one, what the agents show is in its first place.
		 * @return True from the first Parallel turn on
		 **/
		[[nodiscard]] bool had_parallel_turn() const { return m_now.had_parallel_turn(); }

		/**
		 * The turn, to copy.
		 * @return It
		 **/
		[[nodiscard]] const Now& now() const { return m_now; }

		/**
		 * Whether agents may stand in a space: a turn then reads ahead what is around them.
		 * @return True once there is a space
		 **/
		[[nodiscard]] bool has_places() const { return m_has_places; }

		/**
		 * True if this thread, which runs no agent, may change what the agents share at once: no simulation runs, or it
		 * is the one of the simulation, between two turns.
		 * @return False if the change waits for the next turn
		 **/
		[[nodiscard]] bool is_free() const {
			return !m_is_running.load(std::memory_order_acquire) ||
				   m_between.load(std::memory_order_relaxed) == std::this_thread::get_id();
		}

		/**
		 * Refuse what only the program does, between two turns.
		 * @throw std::logic_error if is_free() is false
		 **/
		void refuse_during_turn() const {
			if (!is_free()) {
				throw std::logic_error("the agents run: call this between two turns");
			}
		}

		/**
		 * Find a space.
		 * @return The space of that type, or null
		 **/
		template<typename S> [[nodiscard]] S* find() const {
			const std::type_index l_type(typeid(S));
			for (const Node* l_node = m_spaces.load(std::memory_order_acquire); l_node; l_node = l_node->m_next) {
				if (l_node->m_type == l_type) {
					return static_cast<S*>(l_node->m_space.get());
				}
			}
			return nullptr;
		}

		/**
		 * Find a space that the program made.
		 * @param p_error What to say if it did not
		 * @return The space
		 * @throw std::logic_error if there is none of that type
		 **/
		template<typename S> [[nodiscard]] S& get(const char* const p_error) const {
			if (S* const l_space = find<S>()) {
				return *l_space;
			}
			throw std::logic_error(p_error);
		}

		/**
		 * Find a space, made at the first call.
		 * @param p_arguments What makes it
		 * @return The space, and true if this call made it
		 **/
		template<typename S, typename... Arguments> std::pair<S&, bool> obtain(Arguments&&... p_arguments) {
			if (S* const l_space = find<S>()) {
				return {*l_space, false};
			}
			const std::lock_guard l_lock(m_spaces_mutex);
			if (S* const l_space = find<S>()) {
				return {*l_space, false};
			}
			auto l_made = std::make_unique<S>(std::forward<Arguments>(p_arguments)...);
			S& l_space = *l_made;
			if constexpr (requires { S::HAS_PLACES; }) {
				m_has_places = true;
			}
			m_spaces.store(new Node{typeid(S), std::move(l_made), m_spaces.load(std::memory_order_relaxed)},
						   std::memory_order_release);
			return {l_space, true};
		}

		/**
		 * The turn that runs, or the last one between two turns: 0 for the first.
		 * @return Its number
		 **/
		[[nodiscard]] std::uint64_t turn() const { return m_now.m_begun == 0 ? 0 : m_now.m_begun - 1; }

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
		 * True if an agent waits for replies at that address.
		 * @param p_address The reply address
		 * @return True if one waits there
		 **/
		[[nodiscard]] bool is_question(const AgentId& p_address) const;

		/**
		 * Deliver a reply.
		 * @param p_address The reply address
		 * @param p_reply Makes the message, called only if an agent waits there
		 * @return False if nobody waits there
		 **/
		[[nodiscard]] bool answer(const AgentId& p_address, const std::function<MessagePointer()>& p_reply);
	};

} // namespace cam::detail
