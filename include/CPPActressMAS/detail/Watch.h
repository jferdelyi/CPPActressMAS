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

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/Look.h>
#include <CPPActressMAS/detail/Commons.h>
#include <CPPActressMAS/detail/Shown.h>

/**
 * CPPActressMAS, what a program does not call.
 **/
namespace cam::detail {

	/**
	 * What an agent watches (Agent::watch), whatever its type.
	 **/
	class Watch {
	public:
		/**
		 * The agent that watches.
		 **/
		const Agent& m_watcher;

		/**
		 * The type of the views.
		 **/
		const std::type_index m_type;

	protected:
		/**
		 * Where the loop that tells ends. The end of the watch brings it to 0: the loop asks nothing else at each agent.
		 **/
		std::size_t m_limit = 0;

		/**
		 * True once the agent hears no more.
		 **/
		bool m_is_over = false;

	public:
		/**
		 * Watch from now on.
		 * @param p_watcher The agent that watches
		 * @param p_type The type of the views
		 **/
		Watch(const Agent& p_watcher, const std::type_index p_type) : m_watcher(p_watcher), m_type(p_type) {}

		/**
		 * Not copied.
		 **/
		Watch(const Watch&) = delete;

		/**
		 * Not copied.
		 **/
		Watch& operator=(const Watch&) = delete;

		/**
		 * Default destructor.
		 **/
		virtual ~Watch() = default;

		/**
		 * Tell the agent what changed since the last call, in a turn of this agent.
		 **/
		virtual void tell() = 0;

		/**
		 * The agent may miss turns: keep for it who leaves, until tell().
		 **/
		virtual void wait() = 0;

		/**
		 * The agent hears no more, even in the middle of tell().
		 **/
		void end() {
			m_is_over = true;
			m_limit = 0;
		}

		/**
		 * True once the agent hears no more.
		 * @return True after end()
		 **/
		[[nodiscard]] bool is_over() const { return m_is_over; }
	};

	/**
	 * A function held by a loop that calls it, then given back: the compiler reads what it captured once, not at each
	 * call. One that cannot be moved for sure stays where it is.
	 **/
	template<typename Then> class AtHand {
	private:
		static constexpr bool IS_MOVED = std::is_nothrow_move_constructible_v<Then>;

		/**
		 * Where it comes from.
		 **/
		Then& m_home;

	public:
		/**
		 * The function.
		 **/
		std::conditional_t<IS_MOVED, Then, Then&> m_then;

		/**
		 * Take it.
		 * @param p_home Where it is
		 **/
		explicit AtHand(Then& p_home) :
				m_home(p_home),
				m_then(static_cast<std::conditional_t<IS_MOVED, Then&&, Then&>>(p_home)) {}

		/**
		 * Not copied.
		 **/
		AtHand(const AtHand&) = delete;

		/**
		 * Not copied.
		 **/
		AtHand& operator=(const AtHand&) = delete;

		/**
		 * Give it back.
		 **/
		~AtHand() {
			if constexpr (IS_MOVED) {
				std::destroy_at(&m_home);
				std::construct_at(&m_home, std::move(m_then));
			}
		}
	};

	/**
	 * What the watches of a type of view share.
	 **/
	template<typename View> class WatchOf : public Watch {
	private:
		/**
		 * Counts the watches; kept, for the agent may outlive its environment.
		 **/
		std::shared_ptr<Watchers> m_watchers;

		/**
		 * True while who leaves is kept for this one.
		 **/
		bool m_is_waiting = false;

		/**
		 * The last turn heard to its end, 0 for none.
		 **/
		std::uint64_t m_turn = 0;

	protected:
		/**
		 * What the agents have in common.
		 **/
		const Commons& m_commons;

		/**
		 * The agents that show the view.
		 **/
		Table<View>& m_table;

		/**
		 * The number of the first change not read yet.
		 **/
		std::uint64_t m_read = 0;

		/**
		 * Begin to hear of a turn.
		 * @return True if this one does not follow the last one heard to its end
		 **/
		bool begin() {
			if (std::exchange(m_is_waiting, false)) {
				m_watchers->m_waiting.fetch_sub(1, std::memory_order_relaxed);
			}
			return std::exchange(m_turn, 0) + 1 != m_commons.begun();
		}

		/**
		 * The turn is heard to its end; without this call, all is told again at the next one.
		 **/
		void finish() { m_turn = m_commons.begun(); }

		/**
		 * Whether a view changed since the last turn heard.
		 * @param p_shown The view
		 * @param p_from The first change not read
		 * @return True if it did
		 **/
		[[nodiscard]] bool has_changed(const Shown<View>& p_shown, const std::uint64_t p_from) const {
			return m_table.noted(p_shown) >= p_from ||
				   (m_table.is_dense() && p_shown.seen_if_changed(m_commons.begun()) != nullptr);
		}

	public:
		/**
		 * Watch from now on.
		 * @param p_watcher The agent that watches
		 * @param p_commons What the agents have in common
		 **/
		WatchOf(const Agent& p_watcher, Commons& p_commons) :
				Watch(p_watcher, typeid(View)),
				m_commons(p_commons),
				m_table(p_commons.template obtain<Table<View>>(p_commons).first) {
			m_watchers = m_table.watchers();
			m_watchers->m_count.fetch_add(1, std::memory_order_relaxed);
		}

		/**
		 * Watch no more.
		 **/
		~WatchOf() override {
			m_watchers->m_count.fetch_sub(1, std::memory_order_relaxed);
			if (m_is_waiting) {
				m_watchers->m_waiting.fetch_sub(1, std::memory_order_relaxed);
			}
		}

		void wait() override {
			if (!std::exchange(m_is_waiting, true)) {
				m_watchers->m_waiting.fetch_add(1, std::memory_order_relaxed);
			}
		}
	};

	/**
	 * All the agents that show a type of view, watched by one.
	 **/
	template<typename View, typename Then> class WatchAll final : public WatchOf<View> {
	private:
		using WatchOf<View>::m_commons;
		using WatchOf<View>::m_table;
		using WatchOf<View>::m_read;
		using WatchOf<View>::m_limit;
		using WatchOf<View>::m_is_over;

		/**
		 * What to do of a change.
		 **/
		Then m_then;

		/**
		 * The number of the first departure not told yet, 0 before the first call.
		 **/
		std::uint64_t m_read_gone = 0;

		/**
		 * Tell one change.
		 * @param p_then The function
		 * @param p_shown Whose view it is
		 * @param p_view The view
		 **/
		static void say(Then& p_then, const Shown<View>& p_shown, const View& p_view) {
			p_then(Change<View>{&p_view, p_shown.m_owner.id(), p_shown.m_owner.name()});
		}

		/**
		 * Tell what is shown already.
		 **/
		void tell_all() {
			const Look<View> l_look(m_commons, &this->m_watcher.id());
			m_read = m_table.journal().changes().end();
			const std::uint64_t l_gone = m_table.journal().departures().end();
			for (const auto& l_seen: l_look) {
				m_then(Change<View>{&l_seen.m_view, l_seen.m_id, l_seen.m_name});
				if (m_is_over) {
					return;
				}
			}
			m_read_gone = l_gone;
		}

		/**
		 * Tell who left.
		 **/
		void tell_gone() {
			const std::uint64_t l_end = m_table.journal().departures().end();
			while (m_read_gone < l_end && !m_is_over) {
				const auto& l_gone = *m_table.journal().departures().at(m_read_gone++);
				if (l_gone.m_id != this->m_watcher.id()) {
					m_then(Change<View>{nullptr, l_gone.m_id, l_gone.m_name});
				}
			}
		}

		/**
		 * Tell the changes of the journal, in a loop that asks nothing twice: it runs for each agent and each change.
		 * @param p_from The number of the first one
		 * @param p_end The number after the last one
		 * @param p_view_of Gives what is seen of a view, null for nothing
		 **/
		void tell_changes(const std::uint64_t p_from, const std::uint64_t p_end, const auto& p_view_of) {
			const Agent* const l_watcher = &this->m_watcher;
			AtHand<Then> l_hand(m_then);
			std::array<const Shown<View>*, 64>
				l_batch;  // copied: the agent may show in its turn, which moves the notes
			for (std::uint64_t i = p_from; i < p_end && !m_is_over; i += l_batch.size()) {
				const std::size_t l_size = std::min<std::size_t>(l_batch.size(), p_end - i);
				std::copy_n(&m_table.journal().changes().at(i), l_size, l_batch.begin());
				m_limit = l_size;
				for (std::size_t j = 0; j < m_limit; j++) {
					const Shown<View>* const l_shown = l_batch[j];
					if (!l_shown || &l_shown->m_owner == l_watcher) {
						continue;
					}
					if (const View* const l_view = p_view_of(*l_shown)) {
						say(l_hand.m_then, *l_shown, *l_view);
					}
				}
			}
		}

		/**
		 * The same when most views changed: go through them all, as a look does. In a Parallel turn: the list stays as it is.
		 * @param p_all The views
		 **/
		void tell_dense(const std::vector<Shown<View>*>& p_all) {
			const std::uint64_t l_begun = m_commons.begun();
			const Agent* const l_watcher = &this->m_watcher;
			const Shown<View>* const* const l_all = p_all.data();
			AtHand<Then> l_hand(m_then);
			m_limit = p_all.size();
			for (std::size_t i = 0; i < m_limit; i++) {
				const Shown<View>* const l_shown = l_all[i];
				if (l_shown && &l_shown->m_owner != l_watcher) {
					if (const View* const l_view = l_shown->seen_if_changed(l_begun)) {
						say(l_hand.m_then, *l_shown, *l_view);
					}
				}
			}
		}

		/**
		 * The same when some changes are in the journal and others are not, or when turns were missed: all is told then.
		 * @param p_all The views, more of them if the agent makes some appear
		 * @param p_from The number of the first change not read
		 * @param p_has_missed True if turns were missed
		 **/
		void tell_mixed(const std::vector<Shown<View>*>& p_all, const std::uint64_t p_from, const bool p_has_missed) {
			const auto l_now = m_commons.now();
			m_limit = p_all.size();
			for (std::size_t i = 0; i < m_limit; i++) {
				const Shown<View>* const l_shown = p_all[i];
				if (l_shown && &l_shown->m_owner != &this->m_watcher && l_shown->is_visible(l_now) &&
					(p_has_missed || this->has_changed(*l_shown, p_from))) {
					say(m_then, *l_shown, l_shown->seen(l_now));
				}
			}
		}

	public:
		/**
		 * Watch from now on.
		 * @param p_watcher The agent that watches
		 * @param p_commons What the agents have in common
		 * @param p_then What to do of a change
		 **/
		WatchAll(const Agent& p_watcher, Commons& p_commons, Then p_then) :
				WatchOf<View>(p_watcher, p_commons),
				m_then(std::move(p_then)) {}

		void tell() override {
			const bool l_has_missed = this->begin();
			const Journal<Shown<View>>& l_journal = m_table.journal();
			// The first call; or the agent was out of its environment meanwhile, and who left is forgotten
			if (m_read_gone < l_journal.departures().begin()) {
				tell_all();
				this->finish();
				return;
			}
			const std::vector<Shown<View>*>& l_all = m_table.all(m_commons);
			const std::uint64_t l_from = std::exchange(m_read, l_journal.changes().end());
			tell_gone();
			if (m_is_over) {
				return;
			}
			using One = Shown<View>;
			const auto l_now = m_commons.now();
			if (l_has_missed || (m_table.is_dense() && m_read != l_from)) {
				tell_mixed(l_all, l_from, l_has_missed);
			} else if (m_table.is_dense()) {
				tell_dense(l_all);
			} else if (l_now.is_parallel_turn()) {
				tell_changes(l_from, m_read,
							 [&](const One& p_one) { return p_one.is_visible(l_now) ? &p_one.seen(l_now) : nullptr; });
			} else if (l_now.had_parallel_turn()) {
				tell_changes(l_from, m_read,
							 [](const One& p_one) { return p_one.is_stopped() ? nullptr : &p_one.last(); });
			} else {
				tell_changes(l_from, m_read,
							 [](const One& p_one) { return p_one.is_stopped() ? nullptr : &p_one.only(); });
			}
			this->finish();
		}
	};

	/**
	 * One agent that shows a type of view, watched by another.
	 **/
	template<typename View, typename Find, typename Then> class WatchOne final : public WatchOf<View> {
	private:
		using WatchOf<View>::m_commons;
		using WatchOf<View>::m_table;
		using WatchOf<View>::m_read;

		/**
		 * The id of the agent watched.
		 **/
		AgentId m_id;

		/**
		 * Its name, once it was seen.
		 **/
		std::string m_name;

		/**
		 * True if it showed the view at the last call.
		 **/
		bool m_was_there = false;

		/**
		 * Finds what an agent shows, by its id.
		 **/
		Find m_find;

		/**
		 * What to do of a change.
		 **/
		Then m_then;

	public:
		/**
		 * Watch from now on.
		 * @param p_watcher The agent that watches
		 * @param p_commons What the agents have in common
		 * @param p_id The id of the agent watched
		 * @param p_find Finds what an agent shows, by its id
		 * @param p_then What to do of a change
		 **/
		WatchOne(const Agent& p_watcher, Commons& p_commons, const AgentId& p_id, Find p_find, Then p_then) :
				WatchOf<View>(p_watcher, p_commons),
				m_id(p_id),
				m_find(std::move(p_find)),
				m_then(std::move(p_then)) {}

		void tell() override {
			const bool l_has_missed = this->begin();
			(void) m_table.all(m_commons);  // those that came since have their rank
			const std::uint64_t l_from = std::exchange(m_read, m_table.journal().changes().end());
			const Shown<View>* const l_shown = m_id == this->m_watcher.id() ? nullptr : m_find(m_id);
			const bool l_is_there = l_shown && l_shown->is_visible(m_commons);
			if (l_is_there) {
				if (!m_was_there || l_has_missed || this->has_changed(*l_shown, l_from)) {
					m_name = l_shown->m_owner.name();
					m_then(Change<View>{&l_shown->seen(m_commons), m_id, m_name});
				}
			} else if (m_was_there) {
				m_then(Change<View>{nullptr, m_id, m_name});
			}
			m_was_there = l_is_there;
			this->finish();
		}
	};

} // namespace cam::detail
