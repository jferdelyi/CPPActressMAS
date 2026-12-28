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
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <mutex>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <vector>

#include <nlohmann/json.hpp>

#include <CPPActressMAS/detail/Commons.h>

namespace cam {
	class Agent;
} // namespace cam

/**
 * CPPActressMAS, what a program does not call.
 **/
namespace cam::detail {

	/**
	 * What an agent shows, whatever its type (Agent::show). An agent keeps one per type of view, in a list that only
	 * grows.
	 **/
	class ShownView {
	public:
		/**
		 * The agent that shows.
		 **/
		const Agent& m_owner;

		/**
		 * The type of the view.
		 **/
		const std::type_index m_type;

		/**
		 * What the agent showed before, of another type.
		 **/
		ShownView* m_next;

	private:
		/**
		 * True once the agent is stopped or removed. Beside the view: whoever looks at many agents reads nothing else of
		 * them.
		 **/
		std::atomic<bool> m_is_stopped{false};

	protected:
		/**
		 * The rank of a view that waits for the next turn.
		 **/
		static constexpr std::uint32_t NOWHERE = static_cast<std::uint32_t>(-1);

		/**
		 * True once the others may see it in a Parallel turn.
		 **/
		bool m_is_listed = false;

		/**
		 * Its rank among those that show the same type of view. In 4 bytes, beside the two above: the smaller the agents,
		 * the more of them in the cache.
		 **/
		std::uint32_t m_rank = NOWHERE;

	public:
		/**
		 * Show something new.
		 * @param p_owner The agent
		 * @param p_type The type of the view
		 * @param p_next What the agent shows already
		 **/
		ShownView(const Agent& p_owner, const std::type_index p_type, ShownView* const p_next) :
				m_owner(p_owner),
				m_type(p_type),
				m_next(p_next) {}

		/**
		 * Default destructor.
		 **/
		virtual ~ShownView() = default;

		/**
		 * The agent is in an environment: the others may see it.
		 * @param p_commons What the agents of the environment have in common
		 **/
		virtual void enrol(Commons& p_commons) = 0;

		/**
		 * The agent leaves its environment, never while the agents run.
		 **/
		virtual void withdraw() = 0;

		/**
		 * Write the fields of the view in a JSON object, if it can be one (to_json).
		 * @param p_fields The object
		 **/
		virtual void describe(nlohmann::json& p_fields) const = 0;

		/**
		 * Where an agent stands in the memory of a space.
		 **/
		struct Place {
			const void* m_cell = nullptr;  // null when it stands nowhere
			std::size_t m_row_bytes = 0;  // from a cell to the same one in the next row
		};

		/**
		 * Where the agent stands: a turn reads ahead what is around, for the agent will look there.
		 * @return Its place
		 **/
		[[nodiscard]] virtual Place place() const { return {}; }

		/**
		 * True if the agent is stopped or removed.
		 * @return True if it runs no more
		 **/
		[[nodiscard]] bool is_stopped() const { return m_is_stopped.load(std::memory_order_relaxed); }

		/**
		 * The agent stops, or runs again (any thread).
		 * @param p_is_stopped True if it is stopped or removed
		 **/
		void set_stopped(const bool p_is_stopped) { m_is_stopped.store(p_is_stopped, std::memory_order_relaxed); }

		/**
		 * The agent stops while its thread is the only one to look at the spaces (Commons::is_acting_alone): it leaves its
		 * place now, so that no look has to ask whether it is still alive.
		 * @return False if it stays there until the end of the turn
		 **/
		virtual bool leave_at_once() { return true; }

		/**
		 * True once the agent is inserted in its environment, at the end of the turn in which it is added.
		 * @return False while it has no rank among the others
		 **/
		[[nodiscard]] bool is_inserted() const;

	protected:
		/**
		 * The rank of the agent among those ever inserted in its environment, the greatest number before it is.
		 * @return Its rank
		 **/
		[[nodiscard]] std::uint64_t order() const;

		/**
		 * Write a value in a JSON object: its fields if it has some, otherwise the value under a name, if it is given one.
		 * @param p_fields The object
		 * @param p_value The value
		 * @param p_name The name
		 **/
		static void add_fields(nlohmann::json& p_fields, const nlohmann::json& p_value, const char* p_name = nullptr) {
			// Not update(): gcc 13 at -O3 warns that it may read a text as an object
			if (const auto* const l_fields = p_value.get_ptr<const nlohmann::json::object_t*>()) {
				for (const auto& [l_name, l_value]: *l_fields) {
					p_fields[l_name] = l_value;
				}
			} else if (p_name) {
				p_fields[p_name] = p_value;
			}
		}
	};

	template<typename View> class Table;

	/**
	 * A view that an agent shows. In a Parallel turn the agent writes one of the two slots while the others read the
	 * other: they see what it showed before the turn.
	 **/
	template<typename View> class Shown : public ShownView {
		friend Table<View>;

	private:
		/**
		 * Where the others find it, null outside an environment.
		 **/
		Table<View>* m_table = nullptr;

		/**
		 * The number of turns begun when a Parallel turn last changed the slot, then the slot of the last view (1 bit). At
		 * the end with the views: whoever looks at many agents reads them together, from the memory of each one.
		 **/
		std::atomic<std::uint64_t> m_stamp{0};

		/**
		 * The last view shown and the one before.
		 **/
		std::array<View, 2> m_views;

	public:
		/**
		 * Show a first view.
		 * @param p_owner The agent
		 * @param p_view The view
		 * @param p_next What the agent shows already
		 **/
		Shown(const Agent& p_owner, const View& p_view, ShownView* const p_next) :
				ShownView(p_owner, typeid(View), p_next),
				m_views{p_view, p_view} {}

		/**
		 * Show another view, in the turn of the agent or while it does not run.
		 * @param p_view The view
		 * @param p_commons What the agents have in common, null outside an environment
		 **/
		void show(View p_view, const Commons* const p_commons) {
			if (p_commons && !p_commons->had_parallel_turn()) {
				m_views[0] = std::move(p_view);
				return;
			}
			const std::uint64_t l_stamp = m_stamp.load(std::memory_order_relaxed);
			std::uint64_t l_slot = l_stamp & 1;
			if (p_commons && p_commons->is_parallel_turn() && (l_stamp >> 1) != p_commons->begun()) {
				l_slot ^= 1;
				m_views[l_slot] = std::move(p_view);
				m_stamp.store(p_commons->begun() << 1 | l_slot, std::memory_order_release);
				return;
			}
			m_views[l_slot] = std::move(p_view);
		}

		/**
		 * What the others see now.
		 * @param p_commons What the agents have in common, or only its turn (Commons::Now)
		 * @return The last view, or in a Parallel turn the last one before that turn
		 **/
		[[nodiscard]] const View& seen(const auto& p_commons) const {
			if (!p_commons.is_parallel_turn()) {
				// The first one without reading the stamp when there never was another: a flock looks at many agents
				return m_views[p_commons.had_parallel_turn() ? m_stamp.load(std::memory_order_relaxed) & 1U : 0U];
			}
			const std::uint64_t l_stamp = m_stamp.load(std::memory_order_acquire);
			const bool l_is_new = (l_stamp >> 1) == p_commons.begun();
			return m_views[(l_stamp & 1U) ^ (l_is_new ? 1U : 0U)];
		}

		/**
		 * True if the others may see it now.
		 * @param p_commons What the agents have in common, or only its turn (Commons::Now)
		 * @return False for an agent stopped, or that shows it since this Parallel turn only
		 **/
		[[nodiscard]] bool is_visible(const auto& p_commons) const {
			return p_commons.is_parallel_turn() ? m_is_listed : m_table && !is_stopped();
		}

		void enrol(Commons& p_commons) override {
			if (!m_table) {
				std::uint64_t l_slot = m_stamp.load(std::memory_order_relaxed) & 1;
				if (l_slot == 1 && !p_commons.had_parallel_turn()) {
					m_views[0] = std::move(m_views[1]);  // it comes from an environment that had Parallel turns
					l_slot = 0;
				}
				m_stamp.store(l_slot, std::memory_order_relaxed);
				p_commons.obtain<Table<View>>().first.add(*this);
			}
		}

		void withdraw() override {
			if (m_table) {
				m_table->drop(*this);
			}
		}

		void describe([[maybe_unused]] nlohmann::json& p_fields) const override {
			if constexpr (std::is_constructible_v<nlohmann::json, const View&>) {
				add_fields(p_fields, m_views[m_stamp.load(std::memory_order_acquire) & 1]);
			}
		}
	};

	/**
	 * The agents of an environment that show a type of view, in the order of their addition; those that began to during a
	 * sequential turn come last until it ends.
	 **/
	template<typename View> class Table final : public Follower {
	private:
		/**
		 * Those the others see; null where one left. Nothing changes it during a Parallel turn.
		 **/
		std::vector<Shown<View>*> m_all;

		/**
		 * Those that came since.
		 **/
		std::vector<Shown<View>*> m_new;

		/**
		 * True if m_new has something, read before taking the lock.
		 **/
		std::atomic<bool> m_has_new{false};

		/**
		 * How many left m_all since it was last put in order.
		 **/
		std::size_t m_holes = 0;

		/**
		 * True if some came into m_all or left it since it was last put in order.
		 **/
		bool m_has_changed = false;

		/**
		 * False until the first look of a turn puts m_all in order, if it needs it.
		 **/
		std::atomic<bool> m_is_ordered{true};

		/**
		 * Held to change the lists.
		 **/
		std::mutex m_mutex;

		/**
		 * Move those that came into the list that the others read.
		 **/
		void settle() {
			if (!m_has_new.load(std::memory_order_acquire)) {
				return;
			}
			const std::lock_guard l_lock(m_mutex);
			for (Shown<View>* const l_shown: m_new) {
				l_shown->m_rank = static_cast<std::uint32_t>(m_all.size());
				l_shown->m_is_listed = true;
				m_all.push_back(l_shown);
			}
			m_new.clear();
			m_has_changed = true;
			m_has_new.store(false, std::memory_order_relaxed);
		}

	public:
		/**
		 * Default constructor.
		 **/
		Table() = default;

		/**
		 * The agents that outlive their environment show themselves nowhere.
		 **/
		~Table() override {
			for (const auto* const l_list: {&m_all, &m_new}) {
				for (Shown<View>* const l_shown: *l_list) {
					if (l_shown) {
						l_shown->m_rank = Shown<View>::NOWHERE;
						l_shown->m_is_listed = false;
						l_shown->m_table = nullptr;
					}
				}
			}
		}

		/**
		 * An agent shows itself, from any thread.
		 * @param p_shown What it shows
		 **/
		void add(Shown<View>& p_shown) {
			const std::lock_guard l_lock(m_mutex);
			p_shown.m_table = this;
			m_new.push_back(&p_shown);
			m_has_new.store(true, std::memory_order_release);
		}

		/**
		 * An agent leaves, never while the agents run.
		 * @param p_shown What it shows
		 **/
		void drop(Shown<View>& p_shown) {
			const std::lock_guard l_lock(m_mutex);
			if (p_shown.m_rank == Shown<View>::NOWHERE) {
				std::erase(m_new, &p_shown);
			} else {
				m_all[p_shown.m_rank] = nullptr;
				m_holes++;
				m_has_changed = true;
			}
			p_shown.m_rank = Shown<View>::NOWHERE;
			p_shown.m_is_listed = false;
			p_shown.m_table = nullptr;
		}

		void begin_turn(bool) override {
			settle();
			const std::lock_guard l_lock(m_mutex);
			if (m_holes > m_all.size() / 2) {
				fill_holes();
			}
			if (m_has_changed) {
				m_is_ordered.store(false, std::memory_order_relaxed);
			}
		}

		void end_turn() override {}

		/**
		 * The agents that show the view.
		 * @param p_commons What the agents have in common
		 * @return The same list until the next turn: outside a Parallel one it may grow
		 **/
		[[nodiscard]] const std::vector<Shown<View>*>& all(const Commons& p_commons) {
			if (!p_commons.is_parallel_turn()) {
				settle();
			}
			if (!m_is_ordered.load(std::memory_order_acquire)) {
				put_in_order();
			}
			return m_all;
		}

	private:
		/**
		 * Forget those that left, m_mutex held.
		 **/
		void fill_holes() {
			if (m_holes != 0) {
				std::erase(m_all, nullptr);
				m_holes = 0;
				rank_all();
			}
		}

		/**
		 * Tell each one its rank.
		 **/
		void rank_all() {
			for (std::size_t i = 0; i < m_all.size(); i++) {
				m_all[i]->m_rank = static_cast<std::uint32_t>(i);
			}
		}

		/**
		 * Put them in the order of their addition, once per turn and only if somebody looks: a space does without.
		 **/
		void put_in_order() {
			const std::lock_guard l_lock(m_mutex);
			if (m_is_ordered.load(std::memory_order_relaxed)) {
				return;
			}
			fill_holes();
			// The threads of a Parallel turn show in any order: that of the agents makes each run the same
			const auto l_order = [](const Shown<View>* p_shown) { return p_shown->m_owner.order(); };
			if (!std::ranges::is_sorted(m_all, {}, l_order)) {
				std::ranges::stable_sort(m_all, {}, l_order);
				rank_all();
			}
			// Those added in the turn that ends have no rank yet: they are put in order again once they do
			m_has_changed = !m_all.empty() && !m_all.back()->is_inserted();
			m_is_ordered.store(true, std::memory_order_release);
		}
	};

} // namespace cam::detail
