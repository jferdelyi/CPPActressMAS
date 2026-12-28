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
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/AgentId.h>

/**
 * CPPActressMAS, what a program does not call.
 **/
namespace cam::detail {

	/**
	 * Notes numbered from 1, those of the turn and of the one before: whoever reads at each turn misses none.
	 **/
	template<typename Note> class Log {
	private:
		/**
		 * The notes kept.
		 **/
		std::vector<Note> m_notes;

		/**
		 * The number of the first note kept.
		 **/
		std::uint64_t m_first = 1;

		/**
		 * The first number of this turn.
		 **/
		std::uint64_t m_current = 1;

	public:
		/**
		 * The number of the first note kept.
		 * @return It
		 **/
		[[nodiscard]] std::uint64_t begin() const { return m_first; }

		/**
		 * The number of the next note.
		 * @return It
		 **/
		[[nodiscard]] std::uint64_t end() const { return m_first + m_notes.size(); }

		/**
		 * A note, until the next one is added.
		 * @param p_number Its number
		 * @return The note
		 **/
		[[nodiscard]] Note& at(const std::uint64_t p_number) { return m_notes[p_number - m_first]; }

		/**
		 * The same, to read.
		 * @param p_number Its number
		 * @return The note
		 **/
		[[nodiscard]] const Note& at(const std::uint64_t p_number) const { return m_notes[p_number - m_first]; }

		/**
		 * Add a note.
		 * @param p_note The note
		 **/
		void add(Note p_note) { m_notes.push_back(std::move(p_note)); }

		/**
		 * A turn begins: forget what came before the turn that ended.
		 * @param p_keeps_all True to forget nothing yet
		 **/
		void begin_turn(const bool p_keeps_all) {
			if (!p_keeps_all) {
				m_notes.erase(m_notes.begin(), m_notes.begin() + static_cast<std::ptrdiff_t>(m_current - m_first));
				m_first = m_current;
			}
			m_current = end();
		}
	};

	/**
	 * What changed of a type of view, kept only while an agent watches it (Agent::watch): the last change of each view,
	 * in order, and who left. Only the thread of the simulation writes it, never during a Parallel turn.
	 **/
	template<typename Item> class Journal {
	public:
		/**
		 * An agent that shows the view no more; what is left of it once it is destroyed.
		 **/
		struct Gone {
			AgentId m_id;
			std::string m_name;
		};

	private:
		/**
		 * What changed; null when it changed again later, or left.
		 **/
		Log<const Item*> m_changes;

		/**
		 * Who left. Each one in its own memory: a reader keeps it while others leave.
		 **/
		Log<std::unique_ptr<const Gone>> m_departures;

		/**
		 * The number of the last change of each view, by its rank. Not in the views: whoever looks at many wants them small.
		 **/
		std::vector<std::uint64_t> m_numbers;

		/**
		 * The last turn that began.
		 **/
		std::uint64_t m_begun = 0;

	public:
		/**
		 * What changed.
		 * @return The notes
		 **/
		[[nodiscard]] const Log<const Item*>& changes() const { return m_changes; }

		/**
		 * Who left.
		 * @return The notes
		 **/
		[[nodiscard]] const Log<std::unique_ptr<const Gone>>& departures() const { return m_departures; }

		/**
		 * The number of the last change of a view.
		 * @param p_rank Its rank
		 * @return The number, 0 without any
		 **/
		[[nodiscard]] std::uint64_t noted(const std::size_t p_rank) const {
			return p_rank < m_numbers.size() ? m_numbers[p_rank] : 0;
		}

		/**
		 * A view changed: its change before is forgotten.
		 * @param p_item The view
		 * @param p_rank Its rank
		 **/
		void note(const Item& p_item, const std::size_t p_rank) {
			forget(p_rank);
			if (p_rank >= m_numbers.size()) {
				m_numbers.resize(p_rank + 1);
			}
			m_numbers[p_rank] = m_changes.end();
			m_changes.add(&p_item);
		}

		/**
		 * Forget the change of a view.
		 * @param p_rank Its rank
		 **/
		void forget(const std::size_t p_rank) {
			if (p_rank < m_numbers.size()) {
				if (const std::uint64_t l_number = std::exchange(m_numbers[p_rank], 0); l_number >= m_changes.begin()) {
					m_changes.at(l_number) = nullptr;
				}
			}
		}

		/**
		 * An agent shows the view no more.
		 * @param p_id Its id
		 * @param p_name Its name
		 **/
		void note_gone(const AgentId& p_id, const std::string& p_name) {
			m_departures.add(std::unique_ptr<const Gone>(new Gone{p_id, p_name}));
		}

		/**
		 * The views have other ranks.
		 * @param p_rank_of Gives the rank of a view
		 **/
		void number_again(const auto& p_rank_of) {
			std::ranges::fill(m_numbers, 0);
			for (std::uint64_t i = m_changes.begin(); i < m_changes.end(); i++) {
				if (const Item* const l_item = m_changes.at(i)) {
					const std::size_t l_rank = p_rank_of(*l_item);
					if (l_rank >= m_numbers.size()) {
						m_numbers.resize(l_rank + 1);
					}
					m_numbers[l_rank] = i;
				}
			}
		}

		/**
		 * A turn begins. Nothing for the same one again: a simulation that ends says so too.
		 * @param p_begun How many turns began
		 * @param p_is_awaited True if an agent that does not run for now will want to know who left
		 **/
		void begin_turn(const std::uint64_t p_begun, const bool p_is_awaited) {
			if (std::exchange(m_begun, p_begun) != p_begun) {
				m_changes.begin_turn(false);
				m_departures.begin_turn(p_is_awaited);
			}
		}
	};

} // namespace cam::detail
