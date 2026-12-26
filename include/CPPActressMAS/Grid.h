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
#include <cassert>
#include <bit>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/detail/KeptApart.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * A cell of a grid: its column and its row, from 0.
	 * @snippet 13-game-of-life/GameOfLife.hpp grid
	 **/
	struct Cell {
		/**
		 * The column.
		 **/
		int m_x = 0;

		/**
		 * The row.
		 **/
		int m_y = 0;

		/**
		 * Compare two cells: by column, then by row.
		 **/
		auto operator<=>(const Cell&) const = default;

		/**
		 * True for the same cell. Both numbers at once: two cells near each other have the same column half of the time,
		 * which the processor cannot guess.
		 **/
		bool operator==(const Cell& p_other) const {
			return std::bit_cast<std::uint64_t>(*this) == std::bit_cast<std::uint64_t>(p_other);
		}
	};

	/**
	 * Some of the four cells beside another one: a list to go through, or to draw from (Random::pick).
	 * @snippet 14-predator-prey/PredatorPrey.hpp walk
	 **/
	class Cells {
	private:
		/**
		 * The cells, then unused ones.
		 **/
		std::array<Cell, 4> m_cells{};

		/**
		 * How many there are.
		 **/
		std::size_t m_size = 0;

	public:
		/**
		 * Add a cell, the fourth at most.
		 * @param p_cell The cell
		 * @snippet usages/grid.cpp cells
		 **/
		void push_back(const Cell p_cell) { m_cells.at(m_size++) = p_cell; }

		/**
		 * The first cell.
		 * @return Where the list begins
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] const Cell* begin() const { return m_cells.data(); }

		/**
		 * After the last cell.
		 * @return Where the list ends
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] const Cell* end() const { return m_cells.data() + m_size; }

		/**
		 * How many cells there are.
		 * @return 0 to 4
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] std::size_t size() const { return m_size; }

		/**
		 * True if there is none.
		 * @return True without a cell
		 * @snippet usages/grid.cpp cells
		 **/
		[[nodiscard]] bool empty() const { return m_size == 0; }
	};

	/**
	 * The ground of a grid that has none.
	 **/
	struct Nothing {};

	/**
	 * A grid of cells where agents stand (Situated), made by Environment::create_space. An agent stands in one cell, and a
	 * cell holds one agent, unless it is shared. Each cell may have a ground: a value of the program, such as the grass
	 * that grows there. No other agent needs a grid, and any agent may read one.
	 *
	 * In the Sequential modes, what an agent does is seen at once. In Parallel mode, every agent of a turn sees the grid as
	 * it was when the turn began; a cell taken is taken at once, by one agent only, and the cell left is free from the next
	 * turn on. The functions are for the agents, and for the program between two turns or while no simulation runs; a
	 * window reads picture(), at any time.
	 * @tparam View What the others see of an agent
	 * @tparam Ground What a cell is made of, Nothing by default
	 * @snippet 13-game-of-life/GameOfLife.hpp grid
	 **/
	template<typename View, typename Ground = Nothing> class Grid final : public detail::Space {
		friend Situated<Grid>;

	public:
		/**
		 * An agent seen in the grid. It refers to the view itself: copy what is kept longer than the loop.
		 **/
		struct Seen {
			/**
			 * The cell where it stands.
			 **/
			Cell m_cell;

			/**
			 * What it shows.
			 **/
			const View& m_view;

			/**
			 * Its id.
			 **/
			const AgentId& m_id;
		};

		class Picture;

		/**
		 * The agents of a grid stand somewhere (detail::Commons).
		 **/
		static constexpr bool HAS_PLACES = true;

	private:
		/**
		 * True if the cells have a ground.
		 **/
		static constexpr bool HAS_GROUND = !std::is_same_v<Ground, Nothing>;

		/**
		 * An agent of the grid: what it shows, and where it stands.
		 **/
		class Placed final : public detail::Shown<View> {
		public:
			/**
			 * The next agent of the same cell. First, beside the view: a look reads both.
			 **/
			Placed* m_beside = nullptr;

			/**
			 * The grid, null while the agent stands nowhere.
			 **/
			Grid* m_grid = nullptr;

			/**
			 * Its cell; the last one it had when it stands nowhere.
			 **/
			Cell m_cell;

			/**
			 * Its cell once the turn is over: another one if it moved during a Parallel turn.
			 **/
			Cell m_next_cell;

			/**
			 * The next agent that moved during the Parallel turn.
			 **/
			Placed* m_next_mover = nullptr;

			/**
			 * True once it moved during the Parallel turn.
			 **/
			bool m_is_moving = false;

			/**
			 * True if it stands in m_cell: false for an agent that comes during a Parallel turn, until its end.
			 **/
			bool m_is_there = false;

			/**
			 * Its cell in the memory of the grid.
			 * @return The cell, null when it stands nowhere
			 **/
			[[nodiscard]] detail::ShownView::Place place() const override {
				if (!m_is_there) {
					return {};
				}
				return {static_cast<const void*>(&m_grid->m_cells[m_grid->rank(m_cell)]),
						static_cast<std::size_t>(m_grid->m_width) * sizeof(Placed*)};
			}

			/**
			 * Leave its cell when it stops, unless agents share cells: a loop may be going through those of this one.
			 * @return False if it stays there
			 **/
			bool leave_at_once() override {
				if (m_is_there && m_grid->m_is_sharing) {
					return false;
				}
				if (m_is_there) {
					m_grid->leave(*this);
				}
				return true;
			}

			/**
			 * True once it had a cell.
			 **/
			bool m_had_cell = false;

			using detail::Shown<View>::Shown;

			void enrol(detail::Commons& p_commons) override {
				detail::Shown<View>::enrol(p_commons);
				// An agent that a migration did not take comes back to its cell, if nobody took it meanwhile
				if (m_had_cell && !m_grid) {
					if (Grid* const l_grid = p_commons.find<Grid>()) {
						(void) l_grid->move(*this, m_cell);
					}
				}
			}

			void withdraw() override {
				detail::Shown<View>::withdraw();
				if (m_grid) {
					m_grid->leave(*this);
					m_grid = nullptr;
				}
			}

			void describe(nlohmann::json& p_fields) const override {
				detail::Shown<View>::describe(p_fields);
				if (m_grid) {
					p_fields["x"] = m_next_cell.m_x;
					p_fields["y"] = m_next_cell.m_y;
				}
			}
		};

		/**
		 * The ground of a cell, in a type of its own: a vector of bool gives no reference to one.
		 **/
		struct Soil {
			Ground m_ground;
		};

		/**
		 * What guards the ground of some cells while a Parallel turn changes it, and which ones it changed.
		 **/
		struct Plot {
			std::mutex m_mutex;
			std::vector<std::size_t> m_changed;
		};

		/**
		 * The environment.
		 **/
		Environment& m_environment;

		/**
		 * What its agents have in common.
		 **/
		const detail::Commons& m_commons;

		/**
		 * Number of columns.
		 **/
		const int m_width;

		/**
		 * Number of rows.
		 **/
		const int m_height;

		/**
		 * The agents of each cell, row after row: the first one, or null. Nothing changes it during a Parallel turn.
		 **/
		std::vector<Placed*> m_cells;

		/**
		 * True if an agent of a cell may be stopped: false most of the time, which spares a look at each agent.
		 **/
		std::atomic<bool> m_has_stopped{false};

		/**
		 * How many agents m_cells holds, those that stopped and did not leave yet included.
		 **/
		int m_size = 0;

		/**
		 * The agent that took each cell during the Parallel turn, or null; empty until the first such turn.
		 **/
		std::vector<std::atomic<Placed*>> m_claims;

		/**
		 * The cells where several agents may stand; empty without any.
		 **/
		std::vector<bool> m_shared;

		/**
		 * True once a cell is shared.
		 **/
		bool m_is_sharing = false;

		/**
		 * The ground of each cell. Nothing changes it during a Parallel turn.
		 **/
		std::vector<Soil> m_soils;

		/**
		 * The same with the changes of the Parallel turn; empty until the first such turn.
		 **/
		std::vector<Soil> m_next_soils;

		/**
		 * The cells whose ground changed outside a Parallel turn since the last one began: to change in m_next_soils.
		 **/
		std::vector<std::size_t> m_changed;

		/**
		 * The locks of m_next_soils.
		 **/
		std::array<Plot, 64> m_plots;

		/**
		 * The agents that moved during the Parallel turn, the last one first.
		 **/
		std::atomic<Placed*> m_movers{nullptr};

		/**
		 * Held while an agent takes over the cell of another one in Parallel mode: two that take over each other are one
		 * winner and one loser.
		 **/
		std::mutex m_take_over_mutex;

		/**
		 * Guards the picture, and the grid while a thread that runs no agent makes one.
		 **/
		std::mutex m_picture_mutex;

		/**
		 * The last picture, null until the first one is asked.
		 **/
		std::shared_ptr<const Picture> m_picture;

		/**
		 * Rank of a cell of the grid.
		 **/
		[[nodiscard]] std::size_t rank(const Cell p_cell) const {
			return static_cast<std::size_t>(p_cell.m_y) * static_cast<std::size_t>(m_width) +
				   static_cast<std::size_t>(p_cell.m_x);
		}

		/**
		 * The same, for a cell given by the program.
		 **/
		[[nodiscard]] std::size_t checked_rank(const Cell p_cell) const {
			if (!holds(p_cell)) {
				throw std::out_of_range("the grid has no cell " + std::to_string(p_cell.m_x) + ", " +
										std::to_string(p_cell.m_y));
			}
			return rank(p_cell);
		}

		[[nodiscard]] bool is_shared(const std::size_t p_rank) const { return !m_shared.empty() && m_shared[p_rank]; }

		/**
		 * The first agent that the others see, from one of a cell on: in a Parallel turn, whoever was there at its
		 * beginning.
		 **/
		[[nodiscard]] Placed* first_seen(Placed* p_placed, const Placed* const p_viewer = nullptr) const {
			while (p_placed && (p_placed == p_viewer ||
								(has_stopped() && !m_commons.is_parallel_turn() && p_placed->is_stopped()))) {
				p_placed = p_placed->m_beside;
			}
			return p_placed;
		}

		/**
		 * True if an agent of a cell may be stopped.
		 * @return False if none is
		 **/
		[[nodiscard]] bool has_stopped() const { return m_has_stopped.load(std::memory_order_relaxed); }

		/**
		 * Put an agent in a cell, outside a Parallel turn.
		 **/
		void put(Placed& p_placed, const Cell p_cell) {
			Placed*& l_first = m_cells[rank(p_cell)];
			p_placed.m_beside = l_first;
			l_first = &p_placed;
			p_placed.m_cell = p_cell;
			p_placed.m_next_cell = p_cell;
			p_placed.m_is_there = true;
			p_placed.m_had_cell = true;
			p_placed.m_grid = this;
			m_size++;
		}

		/**
		 * Take an agent out of its cell, outside a Parallel turn.
		 **/
		void leave(Placed& p_placed) {
			if (!p_placed.m_is_there) {
				return;
			}
			Placed** l_link = &m_cells[rank(p_placed.m_cell)];
			while (*l_link != &p_placed) {
				l_link = &(*l_link)->m_beside;
			}
			*l_link = p_placed.m_beside;
			p_placed.m_beside = nullptr;
			p_placed.m_is_there = false;
			m_size--;
		}

		/**
		 * Take a cell for the end of the Parallel turn, among the agents that want it.
		 **/
		bool claim(Placed& p_placed, const std::size_t p_rank) {
			Placed* l_none = nullptr;
			return is_shared(p_rank) ||
				   m_claims[p_rank].compare_exchange_strong(l_none, &p_placed, std::memory_order_acq_rel);
		}

		/**
		 * Let go of the cell that an agent took during the Parallel turn.
		 **/
		void release(Placed& p_placed) {
			Placed* l_placed = &p_placed;
			m_claims[rank(p_placed.m_next_cell)].compare_exchange_strong(l_placed, nullptr, std::memory_order_acq_rel);
		}

		/**
		 * An agent goes to a cell it took, at the end of the Parallel turn.
		 **/
		void head_for(Placed& p_placed, const Cell p_cell) {
			if (p_placed.m_is_moving) {
				release(p_placed);
			} else {
				p_placed.m_is_moving = true;
				p_placed.m_grid = this;
				p_placed.m_next_mover = m_movers.load(std::memory_order_relaxed);
				while (!m_movers.compare_exchange_weak(p_placed.m_next_mover, &p_placed, std::memory_order_acq_rel,
													   std::memory_order_relaxed)) {}
			}
			p_placed.m_next_cell = p_cell;
		}

		/**
		 * Move an agent, or give it its first cell.
		 * @return False if the cell is taken, or not in the grid
		 **/
		bool move(Placed& p_placed, const Cell p_cell) {
			if (!holds(p_cell)) {
				return false;
			}
			// One question for most moves, for a flock asks many times a turn: when no cell is shared and nobody stopped, an
			// agent of the grid is alive and alone in its cell
			if (m_commons.is_parallel_turn() || has_stopped() || m_is_sharing || !p_placed.m_is_there) {
				return move_with_care(p_placed, p_cell);
			}
			Placed*& l_first = m_cells[rank(p_cell)];
			if (l_first) {
				return l_first == &p_placed;
			}
			Placed*& l_from = m_cells[rank(p_placed.m_cell)];
			assert(l_from == &p_placed && !p_placed.m_beside && !p_placed.is_stopped());
			l_from = nullptr;
			l_first = &p_placed;
			p_placed.m_cell = p_cell;
			p_placed.m_next_cell = p_cell;
			return true;
		}

		/**
		 * The same when the agent may be stopped, take its first cell or stand beside others, or in a Parallel turn.
		 **/
		CAM_KEPT_APART bool move_with_care(Placed& p_placed, const Cell p_cell) {
			if (p_placed.is_stopped()) {
				return false;
			}
			return m_commons.is_parallel_turn() ? move_in_parallel(p_placed, p_cell)
												: move_among_others(p_placed, p_cell);
		}

		/**
		 * The same outside a Parallel turn.
		 **/
		bool move_among_others(Placed& p_placed, const Cell p_cell) {
			if (p_placed.m_is_there && p_cell == p_placed.m_cell) {
				return true;
			}
			const std::size_t l_rank = rank(p_cell);
			if (!is_shared(l_rank) && first_seen(m_cells[l_rank])) {
				return false;
			}
			leave(p_placed);
			put(p_placed, p_cell);
			return true;
		}

		/**
		 * The same during a Parallel turn: the agent takes the cell at once, and goes there at the end of the turn.
		 **/
		bool move_in_parallel(Placed& p_placed, const Cell p_cell) {
			if (p_placed.m_grid && p_cell == p_placed.m_next_cell) {
				return true;
			}
			const std::size_t l_rank = rank(p_cell);
			const bool l_is_back = p_placed.m_is_there && p_cell == p_placed.m_cell;
			if (!l_is_back && ((m_cells[l_rank] && !is_shared(l_rank)) || !claim(p_placed, l_rank))) {
				return false;
			}
			head_for(p_placed, p_cell);
			return true;
		}

		/**
		 * Move an agent to the cell of another one, which leaves the environment.
		 * @return False if nobody is there, or if somebody else was faster
		 **/
		bool take_over(Placed& p_placed, const Cell p_cell) {
			if (!holds(p_cell) || is_shared(rank(p_cell))) {
				return false;
			}
			const std::size_t l_rank = rank(p_cell);
			Placed* const l_other = first_seen(m_cells[l_rank]);
			if (!l_other || l_other == &p_placed) {
				return false;
			}
			if (!m_commons.is_parallel_turn()) {
				m_environment.remove(l_other->m_owner.get_id());
				return move(p_placed, p_cell);
			}
			{
				const std::lock_guard l_lock(m_take_over_mutex);
				if (p_placed.is_stopped() || l_other->is_stopped() || !claim(p_placed, l_rank)) {
					return false;
				}
				m_environment.remove(l_other->m_owner.get_id());
			}
			head_for(p_placed, p_cell);
			return true;
		}

		/**
		 * Make the picture of the grid, m_picture_mutex held.
		 **/
		void paint();

		/**
		 * The agents around a cell, to go through in a loop.
		 **/
		class Around {
		private:
			const Grid* m_grid;
			const Placed* m_viewer;
			int m_left;
			int m_right;
			int m_top;
			int m_bottom;

		public:
			Around(const Grid& p_grid, const Cell p_cell, const int p_distance, const Placed* const p_viewer) :
					m_grid(&p_grid),
					m_viewer(p_viewer),
					m_left(std::max(0, p_cell.m_x - p_distance)),
					m_right(std::min(p_grid.m_width - 1, p_cell.m_x + p_distance)),
					m_top(std::max(0, p_cell.m_y - p_distance)),
					m_bottom(std::min(p_grid.m_height - 1, p_cell.m_y + p_distance)) {}

			/**
			 * An agent of the loop.
			 **/
			class Iterator {
			private:
				Around m_around;
				int m_x;
				int m_y;
				Placed* const* m_row = nullptr;
				Placed* m_placed = nullptr;

				// From m_placed on, the first agent seen; row after row
				void find() {
					while (!(m_placed = m_around.m_grid->first_seen(m_placed, m_around.m_viewer))) {
						do {
							if (++m_x > m_around.m_right) {
								if (++m_y > m_around.m_bottom) {
									return;
								}
								m_x = m_around.m_left;
								m_row += m_around.m_grid->m_width;
							}
							m_placed = m_row[m_x];
						} while (!m_placed);
					}
				}

			public:
				/**
				 * Goes through the agents once.
				 **/
				using iterator_concept = std::input_iterator_tag;
				/**
				 * Between two agents.
				 **/
				using difference_type = std::ptrdiff_t;
				/**
				 * What is seen of an agent.
				 **/
				using value_type = Seen;

				/**
				 * The first agent seen.
				 * @param p_around The agents
				 **/
				explicit Iterator(const Around& p_around) :
						m_around(p_around),
						m_x(p_around.m_left),
						m_y(p_around.m_top) {
					if (m_x <= p_around.m_right && m_y <= p_around.m_bottom) {
						m_row = p_around.m_grid->m_cells.data() + p_around.m_grid->rank({0, m_y});
						m_placed = m_row[m_x];
						find();
					}
				}

				/**
				 * What is seen of the agent.
				 * @return Its cell, its view and its id
				 **/
				Seen operator*() const {
					return {{m_x, m_y}, m_placed->seen(m_around.m_grid->m_commons), m_placed->m_owner.get_id()};
				}

				/**
				 * Go to the next agent.
				 * @return This iterator
				 **/
				Iterator& operator++() {
					m_placed = m_placed->m_beside;
					find();
					return *this;
				}

				/**
				 * Go to the next agent.
				 **/
				void operator++(int) { ++*this; }

				/**
				 * True after the last agent.
				 **/
				bool operator==(std::default_sentinel_t) const { return !m_placed; }
			};

			[[nodiscard]] Iterator begin() const { return Iterator(*this); }
			[[nodiscard]] std::default_sentinel_t end() const { return {}; }
			[[nodiscard]] bool empty() const { return begin() == end(); }
		};

	public:
		/**
		 * Make a grid: call Environment::create_space, which gives the first two parameters.
		 * @param p_environment The environment
		 * @param p_commons What its agents have in common
		 * @param p_width Number of columns
		 * @param p_height Number of rows
		 * @param p_ground The ground of every cell to begin with
		 * @throw std::invalid_argument without a cell
		 * @snippet 13-game-of-life/GameOfLife.hpp grid
		 **/
		Grid(Environment& p_environment, const detail::Commons& p_commons, const int p_width, const int p_height,
			 const Ground& p_ground = {}) :
				m_environment(p_environment),
				m_commons(p_commons),
				m_width(p_width),
				m_height(p_height) {
			if (p_width < 1 || p_height < 1) {
				throw std::invalid_argument("a grid has one cell at least");
			}
			m_cells.resize(static_cast<std::size_t>(p_width) * static_cast<std::size_t>(p_height));
			if constexpr (HAS_GROUND) {
				m_soils.assign(m_cells.size(), Soil{p_ground});
			}
		}

		/**
		 * The agents that outlive their environment stand nowhere.
		 **/
		~Grid() override {
			for (Placed* l_placed: m_cells) {
				for (; l_placed; l_placed = l_placed->m_beside) {
					l_placed->m_grid = nullptr;
					l_placed->m_is_there = false;
				}
			}
		}

		/**
		 * Not copied.
		 **/
		Grid(const Grid&) = delete;

		/**
		 * Not copied.
		 **/
		Grid& operator=(const Grid&) = delete;

		/**
		 * How many columns it has.
		 * @return The width
		 * @snippet 16-fire-patrol/FirePatrol.hpp plan
		 **/
		[[nodiscard]] int width() const { return m_width; }

		/**
		 * How many rows it has.
		 * @return The height
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] int height() const { return m_height; }

		/**
		 * How many agents stand in the grid.
		 * @return The number of agents that are not stopped
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] int size() const {
			if (m_commons.is_parallel_turn() || !has_stopped()) {
				return m_size;
			}
			return count([](const View&) { return true; });
		}

		/**
		 * True if a cell is in the grid.
		 * @param p_cell The cell
		 * @return False beyond an edge
		 * @snippet 16-fire-patrol/FirePatrol.hpp look
		 **/
		[[nodiscard]] bool holds(const Cell p_cell) const {
			return p_cell.m_x >= 0 && p_cell.m_x < m_width && p_cell.m_y >= 0 && p_cell.m_y < m_height;
		}

		/**
		 * True if an agent may go to a cell now: nobody stands there nor took it in this turn, or it is shared.
		 * @param p_cell The cell
		 * @return False for a cell that is taken, or not in the grid
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] bool is_free(const Cell p_cell) const {
			if (!holds(p_cell)) {
				return false;
			}
			const std::size_t l_rank = rank(p_cell);
			if (is_shared(l_rank)) {
				return true;
			}
			if (m_commons.is_parallel_turn()) {
				return !m_cells[l_rank] && !m_claims[l_rank].load(std::memory_order_acquire);
			}
			return !first_seen(m_cells[l_rank]);
		}

		/**
		 * See the agent of a cell.
		 * @param p_cell The cell
		 * @return What it shows, to read in this turn; null if nobody is there
		 * @snippet 14-predator-prey/PredatorPrey.hpp eat
		 **/
		[[nodiscard]] const View* view(const Cell p_cell) const {
			const Placed* const l_placed = holds(p_cell) ? first_seen(m_cells[rank(p_cell)]) : nullptr;
			return l_placed ? &l_placed->seen(m_commons) : nullptr;
		}

		/**
		 * Look at the agents around a cell, whoever asks.
		 * @param p_cell The cell
		 * @param p_distance How far: 1 for the cell and the eight around it
		 * @return The agents (Seen), to go through in a loop, row after row
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] auto look(const Cell p_cell, const int p_distance) const {
			return Around(*this, p_cell, p_distance, nullptr);
		}

		/**
		 * The cells above, below, on the left and on the right of a cell that fit a condition.
		 * @param p_cell The cell
		 * @param p_fits The condition: given a cell of the grid, true to keep it
		 * @return Those cells, in this order
		 * @snippet 14-predator-prey/PredatorPrey.hpp eat
		 **/
		template<typename Fits> [[nodiscard]] Cells beside(const Cell p_cell, Fits&& p_fits) const {
			const auto [l_x, l_y] = p_cell;
			Cells l_cells;
			for (const Cell l_cell: {Cell{l_x, l_y - 1}, Cell{l_x, l_y + 1}, Cell{l_x - 1, l_y}, Cell{l_x + 1, l_y}}) {
				if (holds(l_cell) && p_fits(l_cell)) {
					l_cells.push_back(l_cell);
				}
			}
			return l_cells;
		}

		/**
		 * The free cells above, below, on the left and on the right of a cell.
		 * @param p_cell The cell
		 * @return Those cells, in this order
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		[[nodiscard]] Cells free_beside(const Cell p_cell) const {
			return beside(p_cell, [this](const Cell p_beside) { return is_free(p_beside); });
		}

		/**
		 * Add an agent to the environment, in a cell. As with Environment::add, it runs from the next turn.
		 * @param p_cell The cell
		 * @param p_arguments What makes the agent
		 * @return Its id, or nothing if the cell is taken or not in the grid
		 * @throw std::invalid_argument for an agent named "cam-admin", the name of the administration service
		 * @snippet 14-predator-prey/PredatorPrey.hpp birth
		 **/
		template<std::derived_from<Situated<Grid>> T, typename... Arguments>
		std::optional<AgentId> add(const Cell p_cell, Arguments&&... p_arguments) {
			if (!is_free(p_cell)) {
				return std::nullopt;
			}
			return m_environment.template add_if<T>(
				[&](T& p_agent) { return move(static_cast<Situated<Grid>&>(p_agent).m_placed, p_cell); },
				std::forward<Arguments>(p_arguments)...);
		}

		/**
		 * Let several agents stand in a cell. To call between two turns, or while no simulation runs.
		 * @param p_cell The cell
		 * @throw std::logic_error while the agents run
		 * @throw std::out_of_range if the grid has no such cell
		 * @snippet 15-explorers/Explorers.hpp planet
		 **/
		void share(const Cell p_cell) {
			m_commons.refuse_during_turn();
			const std::size_t l_rank = checked_rank(p_cell);
			m_shared.resize(m_cells.size(), false);
			m_shared[l_rank] = true;
			m_is_sharing = true;
		}

		/**
		 * Read the ground of a cell.
		 * @param p_cell The cell
		 * @return Its ground, to read in this turn
		 * @throw std::out_of_range if the grid has no such cell
		 * @snippet 15-explorers/Explorers.hpp rules
		 **/
		[[nodiscard]] const Ground& ground(const Cell p_cell) const
			requires HAS_GROUND
		{
			return m_soils[checked_rank(p_cell)].m_ground;
		}

		/**
		 * Change the ground of a cell, one agent at a time. The change is read at once in the Sequential modes, at the next
		 * turn in Parallel mode.
		 * @param p_cell The cell
		 * @param p_change What changes it, given the ground to write (Ground&), the changes of this turn included
		 * @return What p_change returns
		 * @throw std::out_of_range if the grid has no such cell
		 * @snippet 15-explorers/Explorers.hpp rules
		 **/
		template<typename Change>
		auto change_ground(const Cell p_cell, Change&& p_change)
			requires HAS_GROUND
		{
			const std::size_t l_rank = checked_rank(p_cell);
			if (m_commons.is_parallel_turn()) {
				Plot& l_plot = m_plots[l_rank % m_plots.size()];
				const std::lock_guard l_lock(l_plot.m_mutex);
				l_plot.m_changed.push_back(l_rank);
				return p_change(m_next_soils[l_rank].m_ground);
			}
			m_changed.push_back(l_rank);
			return p_change(m_soils[l_rank].m_ground);
		}

		/**
		 * Change the ground of every cell, between two turns or while no simulation runs.
		 * @param p_change What changes it, given the ground of one cell to write (Ground&), row after row
		 * @throw std::logic_error while the agents run
		 * @snippet usages/grid.cpp ground
		 **/
		template<typename Change>
		void change_all_ground(Change&& p_change)
			requires HAS_GROUND
		{
			m_commons.refuse_during_turn();
			for (Soil& l_soil: m_soils) {
				p_change(l_soil.m_ground);
			}
			m_next_soils.clear();
		}

		/**
		 * Count the agents that fit a condition.
		 * @param p_fits The condition: given what an agent shows, true to count it
		 * @return How many fit
		 * @snippet 14-predator-prey/PredatorPrey.hpp count
		 **/
		template<typename Fits> [[nodiscard]] int count(Fits&& p_fits) const {
			int l_count = 0;
			for (Placed* const l_first: m_cells) {
				for (const Placed* l_placed = first_seen(l_first); l_placed;
					 l_placed = first_seen(l_placed->m_beside)) {
					l_count += p_fits(l_placed->seen(m_commons)) ? 1 : 0;
				}
			}
			return l_count;
		}

		/**
		 * Take a picture of the grid, from any thread and at any time: what a window draws. While a simulation runs, it is
		 * the grid at the end of the last turn; the first picture asked then is empty, if no turn ended since.
		 * @return A copy of the agents and of the ground, that nothing changes
		 * @snippet 13-game-of-life/main.cpp window
		 **/
		[[nodiscard]] std::shared_ptr<const Picture> picture();

	private:
		/**
		 * A picture under way is finished first.
		 **/
		void begin_run() override { const std::lock_guard l_lock(m_picture_mutex); }

		/**
		 * The changes made since the last turn are those it begins with.
		 **/
		void begin_turn(const bool p_is_parallel) override {
			const std::lock_guard l_lock(m_picture_mutex);
			if (p_is_parallel && m_claims.empty()) {
				m_claims = std::vector<std::atomic<Placed*>>(m_cells.size());
			}
			if constexpr (HAS_GROUND) {
				if (!m_next_soils.empty()) {
					for (const std::size_t l_rank: m_changed) {
						m_next_soils[l_rank] = m_soils[l_rank];
					}
				} else if (p_is_parallel) {
					m_next_soils = m_soils;
				}
				m_changed.clear();
			}
		}

		/**
		 * Those that moved are in their new cell, and the ground has its changes.
		 **/
		void end_turn() override {
			const std::lock_guard l_lock(m_picture_mutex);
			Placed* const l_first = m_movers.exchange(nullptr, std::memory_order_acquire);
			for (Placed* l_placed = l_first; l_placed; l_placed = l_placed->m_next_mover) {
				release(*l_placed);
				leave(*l_placed);
				l_placed->m_is_moving = false;
			}
			for (Placed* l_placed = l_first; l_placed;) {
				Placed& l_mover = *std::exchange(l_placed, l_placed->m_next_mover);
				if (l_mover.is_stopped()) {
					l_mover.m_grid = nullptr;
				} else {
					put(l_mover, l_mover.m_next_cell);
				}
			}
			if constexpr (HAS_GROUND) {
				if (!m_next_soils.empty()) {
					for (Plot& l_plot: m_plots) {
						for (const std::size_t l_rank: l_plot.m_changed) {
							m_soils[l_rank] = m_next_soils[l_rank];
						}
						l_plot.m_changed.clear();
					}
				}
			}
			if (m_picture) {
				paint();
			}
		}

		/**
		 * An agent stopped and stays in its cell for now, or those that did are about to leave.
		 **/
		void set_stopped(const bool p_has_stopped) override {
			if (has_stopped() != p_has_stopped) {
				m_has_stopped.store(p_has_stopped);
			}
		}

		/**
		 * A window reads the grid as it is.
		 **/
		void rest() override {
			const std::lock_guard l_lock(m_picture_mutex);
			if (m_picture) {
				paint();
			}
		}
	};

	/**
	 * The agents and the ground of a grid at one moment (Grid::picture).
	 * @snippet 13-game-of-life/main.cpp window
	 **/
	template<typename View, typename Ground> class Grid<View, Ground>::Picture {
		friend Grid;

	public:
		/**
		 * An agent of the picture.
		 **/
		struct Agent {
			/**
			 * The cell where it stands.
			 **/
			Cell m_cell;

			/**
			 * What it shows.
			 **/
			View m_view;

			/**
			 * Its id.
			 **/
			AgentId m_id;
		};

		/**
		 * The agents, row after row.
		 **/
		std::vector<Agent> m_agents;

	private:
		/**
		 * Number of columns.
		 **/
		int m_width = 0;

		/**
		 * The ground, row after row.
		 **/
		std::vector<Soil> m_soils;

	public:
		/**
		 * Read the ground of a cell.
		 * @param p_cell The cell
		 * @return Its ground
		 * @throw std::out_of_range if the grid has no such cell
		 * @snippet 15-explorers/main.cpp window
		 **/
		[[nodiscard]] const Ground& ground(const Cell p_cell) const {
			if (p_cell.m_x < 0 || p_cell.m_x >= m_width) {
				throw std::out_of_range("the picture has no column " + std::to_string(p_cell.m_x));
			}
			return m_soils
				.at(static_cast<std::size_t>(p_cell.m_y) * static_cast<std::size_t>(m_width) +
					static_cast<std::size_t>(p_cell.m_x))
				.m_ground;
		}
	};

	template<typename View, typename Ground> void Grid<View, Ground>::paint() {
		auto l_picture = std::make_shared<Picture>();
		l_picture->m_width = m_width;
		for (int y = 0; y < m_height; y++) {
			for (int x = 0; x < m_width; x++) {
				for (const Placed* l_placed = first_seen(m_cells[rank({x, y})]); l_placed;
					 l_placed = first_seen(l_placed->m_beside)) {
					l_picture->m_agents.push_back({{x, y}, l_placed->seen(m_commons), l_placed->m_owner.get_id()});
				}
			}
		}
		l_picture->m_soils = m_soils;
		m_picture = std::move(l_picture);
	}

	template<typename View, typename Ground>
	std::shared_ptr<const typename Grid<View, Ground>::Picture> Grid<View, Ground>::picture() {
		const std::lock_guard l_lock(m_picture_mutex);
		if (m_commons.is_free()) {
			paint();
		} else if (!m_picture) {
			auto l_blank = std::make_shared<Picture>();
			l_blank->m_width = m_width;
			l_blank->m_soils.assign(m_soils.size(), Soil{});
			m_picture = std::move(l_blank);
			m_environment.wake();  // a simulation on hold makes one
		}
		return m_picture;
	}

	/**
	 * An agent that stands in a cell of a grid. It enters it by Grid::add, or by its first move_to() if the environment
	 * added it (an agent that comes from another environment). It shows the others a view, as any agent does; the grid lets
	 * it find those around it without going through all of them.
	 * @tparam View What the others see of it
	 * @tparam Ground The ground of the grid
	 * @snippet 13-game-of-life/GameOfLife.hpp cell
	 **/
	template<typename View, typename Ground> class Situated<Grid<View, Ground>> : public Agent {
		friend Grid<View, Ground>;

	private:
		/**
		 * What it shows and where it stands. A part of the agent: what a turn reads of it is in one place.
		 **/
		typename Grid<View, Ground>::Placed m_placed;

	public:
		/**
		 * Create a new agent, to add to a grid.
		 * @param p_name Its name
		 * @param p_view What it shows to begin with
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		explicit Situated(std::string p_name, const View& p_view = {}) :
				Agent(std::move(p_name)),
				m_placed(*this, p_view, nullptr) {
			m_shown.store(&m_placed, std::memory_order_release);
		}

		/**
		 * Destructor: the agent leaves the grid, then forgets this part of it.
		 **/
		~Situated() override {
			withdraw();
			forget_shown(m_placed);
		}

	protected:
		using Agent::look;
		using Agent::show;

		/**
		 * The grid of its environment.
		 * @return The grid
		 * @throw std::logic_error if the environment has no such grid, or before the agent is in one
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		[[nodiscard]] Grid<View, Ground>& space() const {
			if (m_placed.m_grid) {
				return *m_placed.m_grid;
			}
			(void) commons();  // throws outside an environment
			return get_environment()->template space<Grid<View, Ground>>();
		}

		/**
		 * Its cell. In Parallel mode, it is at once the one it went to in this turn, where the others see it from the next.
		 * @return The cell; the last one it had if it stands nowhere, 0, 0 if it never had one
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		[[nodiscard]] Cell here() const { return m_placed.m_next_cell; }

		/**
		 * Show something new to the others, as Agent::show does.
		 * @param p_view What it shows, in place of its last view
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		void show(const View& p_view) { m_placed.show(p_view, m_is_enrolled ? m_commons : nullptr); }

		/**
		 * Look at the agents around it, itself excepted.
		 * @param p_distance How far: 1 for its cell and the eight around it
		 * @return The agents (Grid::Seen), to go through in a loop, row after row
		 * @throw std::logic_error if the environment has no such grid, or before the agent is in one
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		[[nodiscard]] auto look(const int p_distance) const {
			return typename Grid<View, Ground>::Around(space(), here(), p_distance, &m_placed);
		}

		/**
		 * Go to a cell, however far.
		 * @param p_cell The cell
		 * @return False if it is taken or not in the grid, or if this agent is stopped: it stays where it is
		 * @throw std::logic_error if the environment has no such grid, or before the agent is in one
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		bool move_to(const Cell p_cell) { return space().move(m_placed, p_cell); }

		/**
		 * Go to the cell of another agent, which is removed from the environment.
		 * @param p_cell The cell
		 * @return False if nobody is there, if another agent was faster, if the cell is shared, or if this agent is stopped
		 * @throw std::logic_error if the environment has no such grid, or before the agent is in one
		 * @snippet 14-predator-prey/PredatorPrey.hpp eat
		 **/
		bool take_over(const Cell p_cell) { return !is_dead() && space().take_over(m_placed, p_cell); }
	};

} // namespace cam
