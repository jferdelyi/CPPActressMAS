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
#include <mutex>
#include <string>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <vector>

#include <nlohmann/json.hpp>

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/detail/Commons.h>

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
		 * Bit of the state of an agent: it is stopped or removed.
		 **/
		static constexpr std::uint8_t STOPPED = 1;

		/**
		 * The agent, as the others see it.
		 **/
		struct Owner {
			const AgentId& m_id;
			const std::string& m_name;
			const std::atomic<std::uint8_t>& m_state;
			const std::uint64_t& m_order;  // that of its addition
		};

		/**
		 * The agent that shows.
		 **/
		const Owner m_owner;

		/**
		 * The type of the view.
		 **/
		const std::type_index m_type;

		/**
		 * What the agent showed before, of another type.
		 **/
		ShownView* const m_next;

		/**
		 * Show something new.
		 * @param p_owner The agent
		 * @param p_type The type of the view
		 * @param p_next What the agent shows already
		 **/
		ShownView(const Owner& p_owner, const std::type_index p_type, ShownView* const p_next) :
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
		 * True if the agent is stopped or removed.
		 * @return True if it runs no more
		 **/
		[[nodiscard]] bool is_stopped() const {
			return (m_owner.m_state.load(std::memory_order_relaxed) & STOPPED) != 0;
		}
	};

	template<typename View> class Table;

	/**
	 * A view that an agent shows. In a Parallel turn the agent writes one of the two slots while the others read the
	 * other: they see what it showed before the turn.
	 **/
	template<typename View> class Shown final : public ShownView {
		friend Table<View>;

	private:
		/**
		 * The rank of a view that waits for the next turn.
		 **/
		static constexpr std::size_t NOWHERE = static_cast<std::size_t>(-1);

		/**
		 * The last view shown and the one before.
		 **/
		std::array<View, 2> m_views;

		/**
		 * The number of turns begun when a Parallel turn last changed the slot, then the slot of the last view (1 bit).
		 **/
		std::atomic<std::uint64_t> m_stamp{0};

		/**
		 * Where the others find it, null outside an environment.
		 **/
		Table<View>* m_table = nullptr;

		/**
		 * Its rank there.
		 **/
		std::size_t m_rank = NOWHERE;

	public:
		/**
		 * Show a first view.
		 * @param p_owner The agent
		 * @param p_view The view
		 * @param p_next What the agent shows already
		 **/
		Shown(const Owner& p_owner, const View& p_view, ShownView* const p_next) :
				ShownView(p_owner, typeid(View), p_next),
				m_views{p_view, p_view} {}

		/**
		 * Show another view, in the turn of the agent or while it does not run.
		 * @param p_view The view
		 * @param p_commons What the agents have in common, null outside an environment
		 **/
		void show(View p_view, const Commons* const p_commons) {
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
		 * @param p_commons What the agents have in common
		 * @return The last view, or in a Parallel turn the last one before that turn
		 **/
		[[nodiscard]] const View& seen(const Commons& p_commons) const {
			const std::uint64_t l_stamp = m_stamp.load(std::memory_order_acquire);
			const bool l_is_new = p_commons.is_parallel_turn() && (l_stamp >> 1) == p_commons.begun();
			return m_views[(l_stamp & 1) ^ (l_is_new ? 1 : 0)];
		}

		/**
		 * True if the others may see it now.
		 * @param p_commons What the agents have in common
		 * @return False for an agent stopped, or that shows it since this Parallel turn only
		 **/
		[[nodiscard]] bool is_visible(const Commons& p_commons) const {
			return p_commons.is_parallel_turn() ? m_rank != NOWHERE : m_table && !is_stopped();
		}

		void enrol(Commons& p_commons) override {
			if (!m_table) {
				m_stamp.store(m_stamp.load(std::memory_order_relaxed) & 1, std::memory_order_relaxed);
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
				if (const nlohmann::json l_view = m_views[m_stamp.load(std::memory_order_acquire) & 1];
					l_view.is_object()) {
					p_fields.update(l_view);
				}
			}
		}
	};

	/**
	 * The agents of an environment that show a type of view, in the order of their addition; those that began to during a
	 * sequential turn come last until it ends.
	 **/
	template<typename View> class Table final : public Space {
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
		 * True if some came into m_all or left it since the turn began.
		 **/
		bool m_has_changed = false;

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
				l_shown->m_rank = m_all.size();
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
			settle();
			for (Shown<View>* const l_shown: m_all) {
				if (l_shown) {
					l_shown->m_rank = Shown<View>::NOWHERE;
					l_shown->m_table = nullptr;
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
				m_has_changed = true;
			}
			p_shown.m_rank = Shown<View>::NOWHERE;
			p_shown.m_table = nullptr;
		}

		void begin_turn() override {
			settle();
			const std::lock_guard l_lock(m_mutex);
			if (!m_has_changed) {
				return;
			}
			std::erase(m_all, nullptr);
			// The threads of a Parallel turn show in any order: that of the agents makes each run the same
			const auto l_order = [](const Shown<View>* p_shown) { return p_shown->m_owner.m_order; };
			if (!std::ranges::is_sorted(m_all, {}, l_order)) {
				std::ranges::stable_sort(m_all, {}, l_order);
			}
			for (std::size_t i = 0; i < m_all.size(); i++) {
				m_all[i]->m_rank = i;
			}
			m_has_changed = false;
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
			return m_all;
		}
	};

} // namespace cam::detail
