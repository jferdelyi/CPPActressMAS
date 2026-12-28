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
#include <cassert>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/Map.h>
#include <CPPActressMAS/detail/KeptApart.h>
#include <CPPActressMAS/detail/Walk.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * The ground of a space that has none.
	 **/
	struct Nothing {};

	/**
	 * Where agents stand (Situated), made by Environment::create_space: a Grid, a Plane, or a space of yours, for which you
	 * write a map (ConceptMap) and nothing else. No other agent needs a space, and any agent may read one.
	 *
	 * In the Sequential modes, what an agent does is seen at once. In Parallel mode, every agent of a turn sees the space
	 * as it was when the turn began; where a box holds one agent, it is taken at once, by one agent only, and the box left
	 * is free from the next turn on. The functions are for the agents, and for the program between two turns or while no
	 * simulation runs; a window reads picture(), at any time.
	 *
	 * Agents of a same box are seen from the last one added to the first one, whatever the number of threads.
	 * @tparam SeenView What the others see of an agent
	 * @tparam SpaceMap Its geometry
	 * @tparam Ground What a box is made of, a value of the program such as the grass that grows there; Nothing by default
	 * @snippet usages/space.cpp space
	 **/
	template<typename SeenView, ConceptMap SpaceMap, typename Ground = Nothing> class Space : public detail::Follower {
		template<typename S> friend class Situated;

	public:
		/**
		 * What the others see of an agent.
		 **/
		using View = SeenView;

		/**
		 * The geometry.
		 **/
		using Map = SpaceMap;

		/**
		 * Where an agent stands.
		 **/
		using Place = typename Map::Place;

		/**
		 * How far an agent looks.
		 **/
		using Distance = typename Map::Distance;

		/**
		 * An agent seen in the space. It refers to the view itself: copy what is kept longer than the loop.
		 **/
		struct Seen {
			/**
			 * Where it stands.
			 **/
			Place m_place;

			/**
			 * What it shows.
			 **/
			const View& m_view;

			/**
			 * Its id.
			 **/
			const AgentId& m_id;
		};

		/**
		 * The agents of a space stand somewhere (detail::Commons).
		 **/
		static constexpr bool HAS_PLACES = true;

	private:
		/**
		 * True if the boxes have a ground.
		 **/
		static constexpr bool HAS_GROUND = !std::is_same_v<Ground, Nothing>;

		/**
		 * True if a box holds one agent.
		 **/
		static constexpr bool ONE_EACH = Map::ONE_EACH;

		/**
		 * An agent of the space: what it shows, and where it stands.
		 **/
		class Placed : public detail::Shown<View> {
		public:
			/**
			 * The next agent of the same box. First, beside the view: a look reads both.
			 **/
			Placed* m_beside = nullptr;

			/**
			 * The space, null while the agent stands nowhere.
			 **/
			Space* m_space = nullptr;

			/**
			 * Its place; the last one it had when it stands nowhere.
			 **/
			Place m_place{};

			/**
			 * Its place once the turn is over: another one if it moved during a Parallel turn.
			 **/
			Place m_next_place{};

			/**
			 * The next agent that moved during the Parallel turn.
			 **/
			Placed* m_next_mover = nullptr;

			/**
			 * True once it moved during the Parallel turn.
			 **/
			bool m_is_moving = false;

			/**
			 * True if it stands in m_place: false for an agent that comes during a Parallel turn, until its end.
			 **/
			bool m_is_there = false;

			/**
			 * True once it had a place.
			 **/
			bool m_had_place = false;

			using detail::Shown<View>::Shown;
			using detail::Shown<View>::order;

			/**
			 * Its box in the memory of the space.
			 * @return The box, null when it stands nowhere
			 **/
			[[nodiscard]] detail::ShownView::Place place() const override {
				if (!m_is_there) {
					return {};
				}
				std::size_t l_row = 0;
				if constexpr (requires { m_space->m_map.row(); }) {
					l_row = m_space->m_map.row();
				}
				return {static_cast<const void*>(&m_space->m_boxes[m_space->box(m_place)]), l_row * sizeof(Placed*)};
			}

			/**
			 * Leave its box when it stops, unless agents share boxes: a loop may be going through those of this one.
			 * @return False if it stays there
			 **/
			bool leave_at_once() override {
				detail::Shown<View>::leave_at_once();
				if (m_is_there && m_space->is_sharing()) {
					return false;
				}
				if (m_is_there) {
					m_space->leave(*this);
				}
				return true;
			}

			void withdraw() override {
				detail::Shown<View>::withdraw();
				if (m_space) {
					m_space->leave(*this);
					m_space = nullptr;
				}
			}

			void describe(nlohmann::json& p_fields) const override {
				detail::Shown<View>::describe(p_fields);
				if constexpr (std::is_constructible_v<nlohmann::json, const Place&>) {
					if (m_space) {
						detail::ShownView::add_fields(p_fields, m_next_place, "place");
					}
				}
			}

			/**
			 * Take its place among those of its box, now that it has its rank.
			 **/
			CAM_KEPT_APART void settle() {
				if (m_is_there && (m_beside || m_space->m_boxes[m_space->box(m_place)] != this)) {
					m_space->leave(*this);
					m_space->put(*this, m_place);
				}
			}

			/**
			 * True if others may stand in its box: always false in most grids, which spares settle().
			 **/
			[[nodiscard]] bool is_beside() const { return m_space->is_sharing(); }

			/**
			 * Come back to its place, if nobody took it meanwhile.
			 * @param p_space The space, null if the environment has none
			 **/
			CAM_KEPT_APART void come_back(Space* const p_space) {
				if (p_space) {
					(void) p_space->move(*this, m_place);
				}
			}
		};

		/**
		 * The ground of a box, in a type of its own: a vector of bool gives no reference to one.
		 **/
		struct Soil {
			Ground m_ground;
		};

	public:
		/**
		 * The agents and the ground of a space at one moment (Space::picture).
		 * @snippet 13-game-of-life/main.cpp window
		 **/
		class Picture {
			friend Space;

		public:
			/**
			 * An agent of the picture.
			 **/
			struct Agent {
				/**
				 * Where it stands.
				 **/
				Place m_place;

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
			 * The agents, box after box.
			 **/
			std::vector<Agent> m_agents;

		private:
			/**
			 * The geometry.
			 **/
			Map m_map;

			/**
			 * The ground, box after box.
			 **/
			std::vector<Soil> m_soils;

		public:
			/**
			 * An empty picture: Space::picture gives one of its agents.
			 * @param p_map The geometry
			 * @param p_soils The ground
			 **/
			Picture(const Map& p_map, std::vector<Soil> p_soils) : m_map(p_map), m_soils(std::move(p_soils)) {}

			/**
			 * Read the ground of a place.
			 * @param p_place The place
			 * @return The ground of its box
			 * @throw std::out_of_range if the place is outside
			 * @snippet 15-explorers/main.cpp window
			 **/
			[[nodiscard]] const Ground& ground(const Place p_place) const
				requires HAS_GROUND
			{
				return m_soils[checked_box(m_map, p_place)].m_ground;
			}
		};

	private:
		/**
		 * What guards the ground of some boxes while a Parallel turn changes it, and which ones it changed.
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
		 * The geometry.
		 **/
		const Map m_map;

		/**
		 * The agents of each box: the first one, or null. Nothing changes it during a Parallel turn.
		 **/
		std::vector<Placed*> m_boxes;

		/**
		 * True if an agent of a box may be stopped: false most of the time, which spares a look at each agent.
		 **/
		std::atomic<bool> m_has_stopped{false};

		/**
		 * How many agents m_boxes holds, those that stopped and did not leave yet included.
		 **/
		int m_size = 0;

		/**
		 * The agent that took each box during the Parallel turn, or null; empty until the first such turn, and where a box
		 * holds any number of agents.
		 **/
		std::vector<std::atomic<Placed*>> m_claims;

		/**
		 * The boxes that several agents may enter although the others hold one; empty without any.
		 **/
		std::vector<bool> m_shared;

		/**
		 * True if m_shared is not empty: asked at each move.
		 **/
		bool m_is_sharing = false;

		/**
		 * The ground of each box. Nothing changes it during a Parallel turn.
		 **/
		std::vector<Soil> m_soils;

		/**
		 * The same with the changes of the Parallel turn; empty until the first such turn.
		 **/
		std::vector<Soil> m_next_soils;

		/**
		 * The boxes whose ground changed outside a Parallel turn since the last one began: to change in m_next_soils.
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
		 * Held while an agent takes over the place of another one in Parallel mode: two that take over each other are one
		 * winner and one loser.
		 **/
		std::mutex m_take_over_mutex;

		/**
		 * Guards the picture, and the space while a thread that runs no agent makes one.
		 **/
		std::mutex m_picture_mutex;

		/**
		 * The last picture, null until the first one is asked.
		 **/
		std::shared_ptr<const Picture> m_picture;

		/**
		 * The box of a place that the map accepted.
		 **/
		[[nodiscard]] std::size_t box(const Place p_place) const {
			const auto l_box = static_cast<std::size_t>(m_map.box(p_place));
			assert(l_box < m_boxes.size() && "a map gives the number of one of its boxes");
			return l_box;
		}

		/**
		 * Say that a place is outside.
		 **/
		[[noreturn]] CAM_KEPT_APART static void refuse(const Place p_place) {
			std::string l_error = "there is no such place in this space";
			if constexpr (std::is_constructible_v<nlohmann::json, const Place&>) {
				l_error += ": " + nlohmann::json(p_place).dump();
			}
			throw std::out_of_range(l_error);
		}

		/**
		 * The same, for a place given by the program.
		 **/
		[[nodiscard]] static std::size_t checked_box(const Map& p_map, const Place p_place) {
			if (const std::optional<Place> l_place = p_map.accept(p_place)) {
				return static_cast<std::size_t>(p_map.box(*l_place));
			}
			refuse(p_place);
		}

		/**
		 * True if any number of agents may enter a box.
		 **/
		[[nodiscard]] bool is_shared(const std::size_t p_box) const {
			return !ONE_EACH || (m_is_sharing && m_shared[p_box]);
		}

		/**
		 * True if there may be such a box.
		 **/
		[[nodiscard]] bool is_sharing() const { return !ONE_EACH || m_is_sharing; }

		/**
		 * True if the others see an agent of a box: in a Parallel turn, whoever was there at its beginning.
		 **/
		[[nodiscard]] bool is_seen(const Placed& p_placed) const {
			return !has_stopped() || m_commons.is_parallel_turn() || !p_placed.is_stopped();
		}

		/**
		 * The first agent that the others see, from one of a box on.
		 **/
		[[nodiscard]] Placed* first_seen(Placed* p_placed) const {
			while (p_placed && !is_seen(*p_placed)) {
				p_placed = p_placed->m_beside;
			}
			return p_placed;
		}

		/**
		 * The agent of a place: that of the box if it holds one, otherwise one that stands right there.
		 * @param p_place The place, given by the map
		 * @param p_other Not this one, which may be null
		 * @return The agent, or null
		 **/
		[[nodiscard]] Placed* find(const Place p_place, const Placed* const p_other) const {
			Placed* l_placed = first_seen(m_boxes[box(p_place)]);
			while (l_placed && (l_placed == p_other || (!ONE_EACH && !(l_placed->m_place == p_place)))) {
				l_placed = first_seen(l_placed->m_beside);
			}
			return l_placed;
		}

		/**
		 * True if an agent of a box may be stopped.
		 * @return False if none is
		 **/
		[[nodiscard]] bool has_stopped() const { return m_has_stopped.load(std::memory_order_relaxed); }

		/**
		 * Where an agent goes among those of a box: after those added later.
		 **/
		[[nodiscard]] CAM_KEPT_APART static Placed** after_later(Placed** p_link, const Placed& p_placed) {
			while (*p_link && (*p_link)->order() > p_placed.order()) {
				p_link = &(*p_link)->m_beside;
			}
			return p_link;
		}

		/**
		 * Put an agent in a box, outside a Parallel turn: after those added later, for the order must not depend on the
		 * threads.
		 **/
		void put(Placed& p_placed, const Place p_place) {
			Placed** l_link = &m_boxes[box(p_place)];
			if (*l_link) {
				l_link = after_later(l_link, p_placed);
			}
			p_placed.m_beside = *l_link;
			*l_link = &p_placed;
			p_placed.m_place = p_place;
			p_placed.m_next_place = p_place;
			p_placed.m_is_there = true;
			p_placed.m_had_place = true;
			p_placed.m_space = this;
			m_size++;
		}

		/**
		 * Take an agent out of its box, outside a Parallel turn.
		 **/
		void leave(Placed& p_placed) {
			if (!p_placed.m_is_there) {
				return;
			}
			Placed** l_link = &m_boxes[box(p_placed.m_place)];
			while (*l_link != &p_placed) {
				l_link = &(*l_link)->m_beside;
			}
			*l_link = p_placed.m_beside;
			p_placed.m_beside = nullptr;
			p_placed.m_is_there = false;
			m_size--;
		}

		/**
		 * Take a box for the end of the Parallel turn, among the agents that want it.
		 **/
		bool claim(Placed& p_placed, const std::size_t p_box) {
			Placed* l_none = nullptr;
			return is_shared(p_box) ||
				   m_claims[p_box].compare_exchange_strong(l_none, &p_placed, std::memory_order_acq_rel);
		}

		/**
		 * Let go of the box that an agent took during the Parallel turn.
		 **/
		void release(Placed& p_placed) {
			if constexpr (ONE_EACH) {
				Placed* l_placed = &p_placed;
				m_claims[box(p_placed.m_next_place)].compare_exchange_strong(l_placed, nullptr,
																			 std::memory_order_acq_rel);
			}
		}

		/**
		 * An agent goes to a place whose box it took, at the end of the Parallel turn.
		 **/
		void head_for(Placed& p_placed, const Place p_place) {
			if (p_placed.m_is_moving) {
				release(p_placed);
			} else {
				p_placed.m_is_moving = true;
				p_placed.m_space = this;
				p_placed.m_next_mover = m_movers.load(std::memory_order_relaxed);
				while (!m_movers.compare_exchange_weak(p_placed.m_next_mover, &p_placed, std::memory_order_acq_rel,
													   std::memory_order_relaxed)) {}
			}
			p_placed.m_next_place = p_place;
		}

		/**
		 * Move an agent, or give it its first place.
		 * @return False if the box is taken, or if the place is outside
		 **/
		bool move(Placed& p_placed, const Place p_place) {
			const std::optional<Place> l_place = m_map.accept(p_place);
			if (!l_place) {
				return false;
			}
			// One question for most moves, for a flock asks many times a turn: when no box is shared and nobody stopped, an
			// agent of the space is alive and alone in its box
			if (m_commons.is_parallel_turn() || has_stopped() || is_sharing() || !p_placed.m_is_there) {
				return move_with_care(p_placed, *l_place);
			}
			Placed*& l_first = m_boxes[box(*l_place)];
			if (l_first && l_first != &p_placed) {
				return false;
			}
			m_boxes[box(p_placed.m_place)] = nullptr;
			l_first = &p_placed;
			p_placed.m_place = *l_place;
			p_placed.m_next_place = *l_place;
			return true;
		}

		/**
		 * The same when the agent may be stopped, take its first place or stand beside others, or in a Parallel turn.
		 **/
		CAM_KEPT_APART bool move_with_care(Placed& p_placed, const Place p_place) {
			if (p_placed.is_stopped()) {
				return false;
			}
			return m_commons.is_parallel_turn() ? move_in_parallel(p_placed, p_place)
												: move_among_others(p_placed, p_place);
		}

		/**
		 * The same outside a Parallel turn.
		 **/
		bool move_among_others(Placed& p_placed, const Place p_place) {
			const std::size_t l_box = box(p_place);
			if (p_placed.m_is_there && l_box == box(p_placed.m_place)) {
				p_placed.m_place = p_place;
				p_placed.m_next_place = p_place;
				return true;
			}
			if (!is_shared(l_box) && first_seen(m_boxes[l_box])) {
				return false;
			}
			leave(p_placed);
			put(p_placed, p_place);
			return true;
		}

		/**
		 * The same during a Parallel turn: the agent takes the box at once, and goes there at the end of the turn.
		 **/
		bool move_in_parallel(Placed& p_placed, const Place p_place) {
			if (p_placed.m_space && p_place == p_placed.m_next_place) {
				return true;
			}
			if constexpr (ONE_EACH) {
				const std::size_t l_box = box(p_place);
				if (p_placed.m_is_moving && l_box == box(p_placed.m_next_place)) {
					p_placed.m_next_place = p_place;  // it has the box already
					return true;
				}
				const bool l_is_back = p_placed.m_is_there && l_box == box(p_placed.m_place);
				if (!l_is_back && ((m_boxes[l_box] && !is_shared(l_box)) || !claim(p_placed, l_box))) {
					return false;
				}
			}
			head_for(p_placed, p_place);
			return true;
		}

		/**
		 * Move an agent to the place of another one, which leaves the environment.
		 * @return False if nobody is there, or if somebody else was faster
		 **/
		bool take_over(Placed& p_placed, const Place p_place) {
			const std::optional<Place> l_place = m_map.accept(p_place);
			if (!l_place) {
				return false;
			}
			const std::size_t l_box = box(*l_place);
			if (ONE_EACH && is_shared(l_box)) {
				return false;
			}
			Placed* const l_other = find(*l_place, &p_placed);
			if (!l_other) {
				return false;
			}
			if (!m_commons.is_parallel_turn()) {
				m_environment.remove(l_other->m_owner.id());
				return move(p_placed, *l_place);
			}
			{
				const std::lock_guard l_lock(m_take_over_mutex);
				if (p_placed.is_stopped() || l_other->is_stopped() || !claim(p_placed, l_box)) {
					return false;
				}
				m_environment.remove(l_other->m_owner.id());
			}
			head_for(p_placed, *l_place);
			return true;
		}

		/**
		 * Call a function for each agent that the others see, box after box.
		 * @param p_call The function, given the agent (const Placed&) and what it shows (const View&)
		 **/
		template<typename Call> void for_each(Call&& p_call) const {
			const detail::Commons::Now l_now = m_commons.now();  // asked once, not for each agent
			const bool l_is_whole = !has_stopped() || l_now.is_parallel_turn();
			for (const Placed* const l_first: m_boxes) {
				if (!l_first) [[likely]] {
					continue;
				}
				for (const Placed* l_placed = l_first; l_placed; l_placed = l_placed->m_beside) {
					if (l_is_whole || !l_placed->is_stopped()) {
						p_call(*l_placed, l_placed->seen(l_now));
					}
				}
			}
		}

		/**
		 * Make the picture of the space, m_picture_mutex held.
		 **/
		void paint() {
			const auto l_picture = std::make_shared<Picture>(m_map, m_soils);
			for_each([&](const Placed& p_placed, const View& p_view) {
				l_picture->m_agents.push_back({p_placed.m_place, p_view, p_placed.m_owner.id()});
			});
			m_picture = l_picture;
		}

		/**
		 * The agents around a place, to go through in a loop.
		 **/
		class Around {
		private:
			using Boxes = decltype(std::declval<const Map&>().around(std::declval<const Place&>(),
																	 std::declval<const Distance&>()));
			const Space* m_space;
			const Placed* m_viewer;
			Place m_from;
			Distance m_distance;
			std::optional<Boxes> m_boxes;

		public:
			Around(const Space& p_space, const std::optional<Place>& p_from, const Distance p_distance,
				   const Placed* const p_viewer) :
					m_space(&p_space),
					m_viewer(p_viewer),
					m_from(p_from.value_or(Place{})),
					m_distance(p_distance) {
				if (p_from) {
					m_boxes.emplace(p_space.m_map.around(m_from, m_distance));
				}
			}

			/**
			 * An agent of the loop.
			 **/
			class Iterator {
			private:
				const Space* m_space;
				const Placed* m_viewer;
				Place m_from;
				Distance m_distance;
				detail::Walk<Boxes> m_walk;
				Placed* const* m_boxes;
				const Placed* m_placed = nullptr;

				// From m_placed on, the first agent seen; box after box
				void find() {
					while (true) {
						for (; m_placed; m_placed = m_placed->m_beside) {
							if (m_placed != m_viewer && m_space->is_seen(*m_placed) &&
								m_space->m_map.reaches(m_from, m_placed->m_place, m_distance)) {
								return;
							}
						}
						do {
							if (!m_walk.next()) {
								return;
							}
							assert(m_walk.box() < m_space->m_boxes.size());
							m_placed = m_boxes[m_walk.box()];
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
				 * @param p_around The agents, which the loop keeps
				 **/
				explicit Iterator(const Around& p_around) :
						m_space(p_around.m_space),
						m_viewer(p_around.m_viewer),
						m_from(p_around.m_from),
						m_distance(p_around.m_distance),
						m_boxes(p_around.m_space->m_boxes.data()) {
					if (p_around.m_boxes && m_walk.start(*p_around.m_boxes)) {
						m_placed = m_boxes[m_walk.box()];
						find();
					}
				}

				/**
				 * What is seen of the agent.
				 * @return Its place, its view and its id
				 **/
				Seen operator*() const {
					return {m_placed->m_place, m_placed->seen(m_space->m_commons), m_placed->m_owner.id()};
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
		 * Make a space: call Environment::create_space, which gives the first two parameters.
		 * @param p_environment The environment
		 * @param p_commons What its agents have in common
		 * @param p_map Its geometry
		 * @param p_ground The ground of every box to begin with
		 * @throw std::invalid_argument without a box
		 * @snippet usages/space.cpp space
		 **/
		Space(Environment& p_environment, const detail::Commons& p_commons, Map p_map, const Ground& p_ground = {}) :
				m_environment(p_environment),
				m_commons(p_commons),
				m_map(std::move(p_map)),
				m_boxes(static_cast<std::size_t>(m_map.boxes())) {
			if (m_boxes.empty()) {
				throw std::invalid_argument("a space has one box at least");
			}
			if constexpr (HAS_GROUND) {
				m_soils.assign(m_boxes.size(), Soil{p_ground});
			}
		}

		/**
		 * The agents that outlive their environment stand nowhere.
		 **/
		~Space() override {
			for (Placed* l_placed: m_boxes) {
				for (; l_placed; l_placed = l_placed->m_beside) {
					l_placed->m_space = nullptr;
					l_placed->m_is_there = false;
				}
			}
		}

		/**
		 * Not copied.
		 **/
		Space(const Space&) = delete;

		/**
		 * Not copied.
		 **/
		Space& operator=(const Space&) = delete;

		/**
		 * Its geometry.
		 * @return The map it was made with
		 * @snippet usages/space.cpp space
		 **/
		[[nodiscard]] const Map& map() const { return m_map; }

		/**
		 * How many agents stand in the space.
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
		 * True if a place is in the space.
		 * @param p_place The place
		 * @return False beyond an edge
		 * @snippet 16-fire-patrol/FirePatrol.hpp look
		 **/
		[[nodiscard]] bool holds(const Place p_place) const { return m_map.accept(p_place).has_value(); }

		/**
		 * True if an agent may go to a place now: it is in the space and, where a box holds one agent, nobody stands there
		 * nor took it in this turn.
		 * @param p_place The place
		 * @return False for a place that is taken, or outside
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] bool is_free(const Place p_place) const {
			const std::optional<Place> l_place = m_map.accept(p_place);
			if (!l_place) {
				return false;
			}
			const std::size_t l_box = box(*l_place);
			if (is_shared(l_box)) {
				return true;
			}
			if (m_commons.is_parallel_turn()) {
				return !m_boxes[l_box] && !m_claims[l_box].load(std::memory_order_acquire);
			}
			return !first_seen(m_boxes[l_box]);
		}

		/**
		 * See the agent of a place: the one of the box if it holds one agent, otherwise one that stands right there.
		 * @param p_place The place
		 * @return What it shows, to read in this turn; null if nobody is there
		 * @snippet 14-predator-prey/PredatorPrey.hpp eat
		 **/
		[[nodiscard]] const View* view(const Place p_place) const {
			const std::optional<Place> l_place = m_map.accept(p_place);
			const Placed* const l_placed = l_place ? find(*l_place, nullptr) : nullptr;
			return l_placed ? &l_placed->seen(m_commons) : nullptr;
		}

		/**
		 * Look at the agents around a place, whoever asks.
		 * @param p_place The place; nobody is seen from outside the space
		 * @param p_distance How far
		 * @return The agents (Seen), to go through in a loop, box after box
		 * @snippet usages/grid.cpp grid
		 **/
		[[nodiscard]] auto look(const Place p_place, const Distance p_distance) const {
			return Around(*this, m_map.accept(p_place), p_distance, nullptr);
		}

		/**
		 * Add an agent to the environment, in a place. As with Environment::add, it runs from the next turn.
		 * @param p_place The place
		 * @param p_arguments What makes the agent, of a class derived from Situated for this space
		 * @return Its id, or nothing if the place is taken or outside
		 * @throw std::invalid_argument for an agent named "cam-admin", the name of the administration service
		 * @throw std::logic_error if this space is not the one that the class of the agent names
		 * @snippet 14-predator-prey/PredatorPrey.hpp birth
		 **/
		template<typename T, typename... Arguments>
			requires std::derived_from<std::remove_pointer_t<decltype(detail::space_of(std::declval<T*>()))>, Space>
		std::optional<AgentId> add(const Place p_place, Arguments&&... p_arguments) {
			using Named = std::remove_pointer_t<decltype(detail::space_of(std::declval<T*>()))>;
			if (typeid(*this) != typeid(Named)) {
				throw std::logic_error("the agent is made for another type of space");
			}
			if (!is_free(p_place)) {
				return std::nullopt;
			}
			return m_environment.template add_if<T>(
				[&](T& p_agent) { return move(static_cast<Situated<Named>&>(p_agent).m_placed, p_place); },
				std::forward<Arguments>(p_arguments)...);
		}

		/**
		 * Let several agents enter a box, where each holds one. To call between two turns, or while no simulation runs.
		 * @param p_place A place of the box
		 * @throw std::logic_error while the agents run
		 * @throw std::out_of_range if the place is outside
		 * @snippet 15-explorers/Explorers.hpp planet
		 **/
		void allow_many(const Place p_place)
			requires ONE_EACH
		{
			m_commons.refuse_during_turn();
			const std::size_t l_box = checked_box(m_map, p_place);
			m_shared.resize(m_boxes.size(), false);
			m_shared[l_box] = true;
			m_is_sharing = true;
		}

		/**
		 * Read the ground of a place.
		 * @param p_place The place
		 * @return The ground of its box, to read in this turn
		 * @throw std::out_of_range if the place is outside
		 * @snippet 15-explorers/Explorers.hpp rules
		 **/
		[[nodiscard]] const Ground& ground(const Place p_place) const
			requires HAS_GROUND
		{
			return m_soils[checked_box(m_map, p_place)].m_ground;
		}

		/**
		 * Change the ground of a place, one agent at a time. The change is read at once in the Sequential modes, at the next
		 * turn in Parallel mode.
		 * @param p_place The place
		 * @param p_change What changes it, given the ground of its box to write (Ground&), the changes of this turn included
		 * @return What p_change returns
		 * @throw std::out_of_range if the place is outside
		 * @snippet 15-explorers/Explorers.hpp rules
		 **/
		template<typename Change>
		auto change_ground(const Place p_place, Change&& p_change)
			requires HAS_GROUND
		{
			const std::size_t l_box = checked_box(m_map, p_place);
			if (m_commons.is_parallel_turn()) {
				Plot& l_plot = m_plots[l_box % m_plots.size()];
				const std::lock_guard l_lock(l_plot.m_mutex);
				l_plot.m_changed.push_back(l_box);
				return p_change(m_next_soils[l_box].m_ground);
			}
			m_changed.push_back(l_box);
			return p_change(m_soils[l_box].m_ground);
		}

		/**
		 * Change the ground of every box, between two turns or while no simulation runs.
		 * @param p_change What changes it, given the ground of one box to write (Ground&), box after box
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
			for_each([&](const Placed&, const View& p_view) { l_count += p_fits(p_view) ? 1 : 0; });
			return l_count;
		}

		/**
		 * Take a picture of the space, from any thread and at any time: what a window draws. While a simulation runs, it is
		 * the space at the end of the last turn; the first picture asked then is empty, if no turn ended since.
		 * @return A copy of the agents and of the ground, that nothing changes
		 * @snippet 13-game-of-life/main.cpp window
		 **/
		[[nodiscard]] std::shared_ptr<const Picture> picture() {
			const std::lock_guard l_lock(m_picture_mutex);
			if (m_commons.is_free()) {
				paint();
			} else if (!m_picture) {
				m_picture = std::make_shared<Picture>(m_map, std::vector<Soil>(m_soils.size()));
				m_environment.wake();  // a simulation on hold makes one
			}
			return m_picture;
		}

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
			if (ONE_EACH && p_is_parallel && m_claims.empty()) {
				m_claims = std::vector<std::atomic<Placed*>>(m_boxes.size());
			}
			if constexpr (HAS_GROUND) {
				if (!m_next_soils.empty()) {
					for (const std::size_t l_box: m_changed) {
						m_next_soils[l_box] = m_soils[l_box];
					}
				} else if (p_is_parallel) {
					m_next_soils = m_soils;
				}
				m_changed.clear();
			}
		}

		/**
		 * Those that moved are in their new place, and the ground has its changes.
		 **/
		void end_turn() override {
			const std::lock_guard l_lock(m_picture_mutex);
			Placed* const l_first = m_movers.exchange(nullptr, std::memory_order_acquire);
			for (Placed* l_placed = l_first; l_placed; l_placed = l_placed->m_next_mover) {
				release(*l_placed);
				if (l_placed->m_is_there && !l_placed->is_stopped() &&
					box(l_placed->m_place) == box(l_placed->m_next_place)) {
					l_placed->m_place = l_placed->m_next_place;
				} else {
					leave(*l_placed);
				}
				l_placed->m_is_moving = false;
			}
			for (Placed* l_placed = l_first; l_placed;) {
				Placed& l_mover = *std::exchange(l_placed, l_placed->m_next_mover);
				if (l_mover.m_is_there) {
					continue;
				}
				if (l_mover.is_stopped()) {
					l_mover.m_space = nullptr;
				} else {
					put(l_mover, l_mover.m_next_place);
				}
			}
			if constexpr (HAS_GROUND) {
				if (!m_next_soils.empty()) {
					for (Plot& l_plot: m_plots) {
						for (const std::size_t l_box: l_plot.m_changed) {
							m_soils[l_box] = m_next_soils[l_box];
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
		 * An agent stopped and stays in its box for now, or those that did are about to leave.
		 **/
		void set_stopped(const bool p_has_stopped) override {
			if (has_stopped() != p_has_stopped) {
				m_has_stopped.store(p_has_stopped);
			}
		}

		/**
		 * A window reads the space as it is.
		 **/
		void rest() override {
			const std::lock_guard l_lock(m_picture_mutex);
			if (m_picture) {
				paint();
			}
		}
	};

	/**
	 * An agent that stands in a space: a Grid, a Plane, or one of yours. It enters it by Space::add, or by its first
	 * move_to() if the environment added it (an agent that comes from another environment). It shows the others a view, as
	 * any agent does; the space lets it find those around it without going through all of them.
	 * @tparam S The type of the space, as given to Environment::create_space
	 * @snippet 13-game-of-life/GameOfLife.hpp cell
	 **/
	template<typename S> class Situated : public Agent {
		template<typename SeenView, ConceptMap SpaceMap, typename Ground> friend class Space;

	private:
		using View = typename S::View;
		using Place = typename S::Place;
		using Distance = typename S::Distance;
		using Placed = typename S::Placed;

		/**
		 * What it shows and where it stands.
		 **/
		class Standing final : public Placed {
		public:
			using Placed::Placed;

			void enrol(detail::Commons& p_commons) override {
				detail::Shown<View>::enrol(p_commons);
				if (this->m_space) {
					if (this->is_beside()) {
						this->settle();
					}
				} else if (this->m_had_place) {
					this->come_back(p_commons.find<S>());  // a migration did not take it
				}
			}
		};

		/**
		 * A part of the agent: what a turn reads of it is in one place.
		 **/
		Standing m_placed;

	public:
		/**
		 * Create a new agent, to add to a space.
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
		 * Destructor: the agent leaves the space, then forgets this part of it.
		 **/
		~Situated() override {
			withdraw();
			forget_shown(m_placed);
		}

	protected:
		using Agent::look;
		using Agent::show;

		/**
		 * The space of its environment.
		 * @return The space
		 * @throw std::logic_error if the environment has no such space, or before the agent is in one
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		[[nodiscard]] S& space() const {
			if (m_placed.m_space) {
				return static_cast<S&>(*m_placed.m_space);
			}
			(void) commons();  // throws outside an environment
			return environment()->template space<S>();
		}

		/**
		 * Its place. In Parallel mode, it is at once the one it went to in this turn, where the others see it from the next.
		 * @return The place; the last one it had if it stands nowhere, Place() if it never had one
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		[[nodiscard]] Place here() const { return m_placed.m_next_place; }

		/**
		 * Show something new to the others, as Agent::show does.
		 * @param p_view What it shows, in place of its last view
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		void show(const View& p_view) { m_placed.show(p_view, m_is_enrolled ? m_commons : nullptr); }

		/**
		 * Look at the agents around it, itself excepted.
		 * @param p_distance How far: on a grid, 1 for its cell and the eight around it
		 * @return The agents (Space::Seen), to go through in a loop, box after box
		 * @throw std::logic_error if the environment has no such space, or before the agent is in one
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		[[nodiscard]] auto look(const Distance p_distance) const {
			const S& l_space = space();
			return typename S::Around(l_space, l_space.m_map.accept(here()), p_distance, &m_placed);
		}

		/**
		 * Go to a place, however far.
		 * @param p_place The place
		 * @return False if it is taken or outside, or if this agent is stopped: it stays where it is
		 * @throw std::logic_error if the environment has no such space, or before the agent is in one
		 * @snippet 14-predator-prey/PredatorPrey.hpp walk
		 **/
		bool move_to(const Place p_place) { return space().move(m_placed, p_place); }

		/**
		 * Go to the place of another agent, which is removed from the environment.
		 * @param p_place The place, as seen: Seen::m_place
		 * @return False if nobody is there, if another agent was faster, if several agents may enter the box although the
		 * others hold one, or if this agent is stopped
		 * @throw std::logic_error if the environment has no such space, or before the agent is in one
		 * @snippet 14-predator-prey/PredatorPrey.hpp eat
		 **/
		bool take_over(const Place p_place) { return !is_dead() && space().take_over(m_placed, p_place); }
	};

}  // namespace cam
