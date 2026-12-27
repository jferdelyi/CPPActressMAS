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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>

#include <CPPActressMAS/Space.h>
#include <CPPActressMAS/detail/Window.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * A point of a plane, or the way from one to another.
	 * @snippet usages/space.cpp plane
	 **/
	struct Point {
		/**
		 * How far to the right.
		 **/
		double m_x = 0.0;

		/**
		 * How far down.
		 **/
		double m_y = 0.0;

		/**
		 * True for the very same point.
		 **/
		bool operator==(const Point&) const = default;

		/**
		 * Write a point in JSON, for a message or for the tools: {"x": 3.5, "y": 5.0}.
		 **/
		friend void to_json(json& p_json, const Point& p_point) { p_json = {{"x", p_point.m_x}, {"y", p_point.m_y}}; }
	};

	/**
	 * What the edges of a plane are.
	 **/
	enum class Edges : std::uint8_t {
		Walls,  // nobody goes beyond
		Joined  // whoever leaves by one side comes back by the other, and sees across
	};

	/**
	 * The geometry of a Plane: boxes as wide as what an agent usually sees, each of which holds any number of agents.
	 **/
	class PlaneMap {
	private:
		/**
		 * More boxes would cost more than they spare.
		 **/
		static constexpr double MOST_BOXES = 2048.0;  // on a side

		/**
		 * In boxes: far above a rounding error, for no box may be forgotten.
		 **/
		static constexpr double MARGIN = 1e-6;

		double m_width;
		double m_height;
		std::size_t m_columns;
		std::size_t m_rows;
		Edges m_edges;

		/**
		 * How many boxes on a side.
		 **/
		[[nodiscard]] static std::size_t count(const double p_side, const double p_sight) {
			return static_cast<std::size_t>(std::clamp(std::floor(p_side / p_sight), 1.0, MOST_BOXES));
		}

		/**
		 * The box of a coordinate, on its side.
		 **/
		[[nodiscard]] static std::size_t rank(const double p_at, const double p_side, const std::size_t p_count) {
			return std::min(static_cast<std::size_t>(p_at / p_side * static_cast<double>(p_count)), p_count - 1);
		}

		/**
		 * A coordinate in the plane, given one that is a number.
		 **/
		[[nodiscard]] static double wrapped(const double p_at, const double p_side) {
			if (p_at >= 0.0 && p_at < p_side) {
				return p_at;
			}
			const double l_rest = std::fmod(p_at, p_side);
			const double l_at = l_rest < 0.0 ? l_rest + p_side : l_rest;
			return l_at < p_side ? l_at : 0.0;  // what is just below 0 rounds to the side itself
		}

		/**
		 * The way from a coordinate to another of the plane.
		 **/
		[[nodiscard]] double way(const double p_from, const double p_to, const double p_side) const {
			const double l_way = p_to - p_from;
			if (m_edges == Edges::Joined) {
				if (l_way > p_side / 2.0) {
					return l_way - p_side;
				}
				if (l_way < -p_side / 2.0) {
					return l_way + p_side;
				}
			}
			return l_way;
		}

		/**
		 * The boxes around a coordinate, on its side.
		 **/
		[[nodiscard]] detail::Line line(const double p_at, const double p_distance, const double p_side,
										const std::size_t p_count) const {
			const auto l_count = static_cast<double>(p_count);
			const double l_low = std::floor((p_at - p_distance) / p_side * l_count - MARGIN);
			const double l_high = std::floor((p_at + p_distance) / p_side * l_count + MARGIN);
			if (m_edges == Edges::Joined) {
				if (l_high - l_low + 1.0 >= l_count) {
					return {0, p_count};
				}
				return {static_cast<std::size_t>(l_low < 0.0 ? l_low + l_count : l_low),
						static_cast<std::size_t>(l_high - l_low + 1.0)};
			}
			const double l_first = std::max(l_low, 0.0);
			return {static_cast<std::size_t>(l_first),
					static_cast<std::size_t>(std::min(l_high, l_count - 1.0) - l_first + 1.0)};
		}

	public:
		/**
		 * An agent stands at a point.
		 **/
		using Place = Point;

		/**
		 * It looks that far, in a circle.
		 **/
		using Distance = double;

		/**
		 * Any number of agents in each box, and at each point.
		 **/
		static constexpr bool ONE_EACH = false;

		/**
		 * A plane.
		 * @param p_width Its width
		 * @param p_height Its height
		 * @param p_sight How far its agents usually look
		 * @param p_edges What its edges are
		 * @throw std::invalid_argument if one of the three is not a number above 0
		 * @snippet usages/space.cpp maps
		 **/
		PlaneMap(const double p_width, const double p_height, const double p_sight, const Edges p_edges) :
				m_width(p_width),
				m_height(p_height),
				m_columns(0),
				m_rows(0),
				m_edges(p_edges) {
			for (const double l_length: {p_width, p_height, p_sight}) {
				if (!std::isfinite(l_length) || l_length <= 0.0) {
					throw std::invalid_argument("the sides of a plane and what its agents see are above 0");
				}
			}
			m_columns = count(p_width, p_sight);
			m_rows = count(p_height, p_sight);
		}

		/**
		 * How wide it is.
		 * @return The width
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] double width() const { return m_width; }

		/**
		 * How high it is.
		 * @return The height
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] double height() const { return m_height; }

		/**
		 * How many boxes it has.
		 * @return Their number
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::size_t boxes() const { return m_columns * m_rows; }

		/**
		 * How many boxes from one to the next below it.
		 * @return The length of a row
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::size_t row() const { return m_columns; }

		/**
		 * The box of a point.
		 * @param p_point The point
		 * @return Its number
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::size_t box(const Point p_point) const {
			return rank(p_point.m_y, m_height, m_rows) * m_columns + rank(p_point.m_x, m_width, m_columns);
		}

		/**
		 * A point of the plane.
		 * @param p_point A point
		 * @return With walls, the point, or nothing beyond them; with joined edges, the point where it comes back
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] std::optional<Point> accept(const Point p_point) const {
			if (p_point.m_x >= 0.0 && p_point.m_x < m_width && p_point.m_y >= 0.0 && p_point.m_y < m_height) {
				return p_point;
			}
			if (m_edges == Edges::Joined && std::isfinite(p_point.m_x) && std::isfinite(p_point.m_y)) {
				return Point{wrapped(p_point.m_x, m_width), wrapped(p_point.m_y, m_height)};
			}
			if (p_point.m_x >= 0.0 && p_point.m_x <= m_width && p_point.m_y >= 0.0 && p_point.m_y <= m_height) {
				return p_point;  // against a wall
			}
			return std::nullopt;
		}

		/**
		 * The boxes around a point.
		 * @param p_point The point
		 * @param p_distance How far
		 * @return Those that a circle may touch
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] detail::Window around(const Point p_point, const double p_distance) const {
			if (!(p_distance >= 0.0)) {
				return {};
			}
			return {line(p_point.m_x, p_distance, m_width, m_columns), line(p_point.m_y, p_distance, m_height, m_rows),
					m_columns, m_rows};
		}

		/**
		 * Whether a point is in the circle around another one.
		 * @param p_from The middle of the circle
		 * @param p_to The point
		 * @param p_distance How far
		 * @return True up to that distance, included
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] bool reaches(const Point p_from, const Point p_to, const double p_distance) const {
			const Point l_offset = offset(p_from, p_to);
			return l_offset.m_x * l_offset.m_x + l_offset.m_y * l_offset.m_y <= p_distance * p_distance;
		}

		/**
		 * The shortest way from a point of the plane to another.
		 * @param p_from The first point
		 * @param p_to The second one
		 * @return What to add to the first to be at the second, across an edge if they are joined
		 * @snippet usages/space.cpp maps
		 **/
		[[nodiscard]] Point offset(const Point p_from, const Point p_to) const {
			return {way(p_from.m_x, p_to.m_x, m_width), way(p_from.m_y, p_to.m_y, m_height)};
		}
	};

	/**
	 * A plane where agents stand at any point (Situated), made by Environment::create_space: a Space whose places are
	 * points. Two agents may be at the same point: a move is only refused beyond a wall.
	 * @tparam View What the others see of an agent
	 * @snippet 18-flock/Flock.hpp bird
	 * @snippet 18-flock/Flock.hpp populate
	 **/
	template<typename View> class Plane final : public Space<View, PlaneMap> {
	public:
		/**
		 * Make a plane: call Environment::create_space, which gives the first two parameters.
		 * @param p_environment The environment
		 * @param p_commons What its agents have in common
		 * @param p_width Its width
		 * @param p_height Its height
		 * @param p_sight How far its agents usually look: a look of that distance is the fastest, any other one works
		 * @param p_edges What its edges are
		 * @throw std::invalid_argument if one of the three numbers is not above 0
		 * @snippet usages/space.cpp plane
		 **/
		Plane(Environment& p_environment, const detail::Commons& p_commons, const double p_width, const double p_height,
			  const double p_sight, const Edges p_edges = Edges::Walls) :
				Space<View, PlaneMap>(p_environment, p_commons, PlaneMap(p_width, p_height, p_sight, p_edges)) {}

		/**
		 * How wide it is.
		 * @return The width
		 * @snippet usages/space.cpp plane
		 **/
		[[nodiscard]] double width() const { return this->map().width(); }

		/**
		 * How high it is.
		 * @return The height
		 * @snippet usages/space.cpp plane
		 **/
		[[nodiscard]] double height() const { return this->map().height(); }

		/**
		 * The shortest way from a point to another, across an edge if they are joined.
		 * @param p_from The first point, in the plane
		 * @param p_to The second one, in the plane
		 * @return What to add to the first to be at the second
		 * @snippet usages/space.cpp plane
		 **/
		[[nodiscard]] Point offset(const Point p_from, const Point p_to) const {
			return this->map().offset(p_from, p_to);
		}

		/**
		 * How far a point is from another, by the shortest way.
		 * @param p_from The first point, in the plane
		 * @param p_to The second one, in the plane
		 * @return The distance
		 * @snippet usages/space.cpp plane
		 **/
		[[nodiscard]] double distance(const Point p_from, const Point p_to) const {
			const Point l_offset = offset(p_from, p_to);
			return std::hypot(l_offset.m_x, l_offset.m_y);
		}
	};

} // namespace cam
