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

// The flock of Flock.hpp in a window. One bird is followed: the circle is what it sees, the birds inside are blue. The
// window reads pictures of the sky; the environment runs on its own thread, and the buttons drive it (Window.hpp).

#include <string>

#include <Window.hpp>

#include "Flock.hpp"

namespace {

	constexpr double c_sky_width = 120.0;
	constexpr double c_sky_height = 75.0;
	constexpr int c_birds = 400;
	constexpr float c_scale = 8.0f;  // pixels for 1 in the sky
	constexpr int c_width = 960;
	constexpr int c_height = 600;

	Vector2 pixels(const cam::Point p_point) {
		return {static_cast<float>(p_point.m_x) * c_scale, static_cast<float>(p_point.m_y) * c_scale};
	}

	// A bird is a triangle whose tip shows where it heads
	void draw_bird(const cam::Point p_point, const cam::Point p_way, const Color p_color) {
		const Vector2 l_middle = pixels(p_point);
		const auto l_x = static_cast<float>(p_way.m_x);
		const auto l_y = static_cast<float>(p_way.m_y);
		DrawTriangle({l_middle.x + 8 * l_x, l_middle.y + 8 * l_y},
					 {l_middle.x - 5 * l_x + 4 * l_y, l_middle.y - 5 * l_y - 4 * l_x},
					 {l_middle.x - 5 * l_x - 4 * l_y, l_middle.y - 5 * l_y + 4 * l_x}, p_color);
	}

	//! [draw]
	void draw(const flock::Sky& p_sky, const flock::Sky::Picture& p_picture, const cam::AgentId& p_followed) {
		cam::Point l_eye;
		for (const auto& l_bird: p_picture.m_agents) {
			if (l_bird.m_id == p_followed) {
				l_eye = l_bird.m_place;
			}
		}
		// The circle again beyond each joined edge, for the part that comes back by the other side
		for (const double l_x: {-c_sky_width, 0.0, c_sky_width}) {
			for (const double l_y: {-c_sky_height, 0.0, c_sky_height}) {
				DrawCircleV(pixels({l_eye.m_x + l_x, l_eye.m_y + l_y}), static_cast<float>(flock::c_sight) * c_scale,
							window::c_surface);
			}
		}
		for (const auto& [l_point, l_heading, l_id]: p_picture.m_agents) {
			const bool l_is_seen = p_sky.distance(l_eye, l_point) <= flock::c_sight;
			draw_bird(l_point, l_heading.m_way,
					  l_id == p_followed ? window::c_orange
					  : l_is_seen        ? window::c_blue
										 : window::c_text);
		}
	}
	//! [draw]

}  // namespace

int main() {
	cam::Environment l_environment({.m_delay_after_turn = 30, .m_seed = 1});
	flock::Sky& l_sky = flock::populate(l_environment, c_sky_width, c_sky_height, c_birds);
	const cam::AgentId l_followed = l_environment.all_agents().front();

	if (!window::open(c_width, c_height + window::c_toolbar, "CAM: flock")) {
		return 1;
	}

	l_environment.step();  // the turn of the setups, then it holds until Play or Step
	const cam::Run l_simulation = l_environment.start_in_background();
	while (!WindowShouldClose()) {
		const auto l_picture = l_sky.picture();  // the sky at the end of the last turn
		BeginDrawing();
		ClearBackground(window::c_night);
		draw(l_sky, *l_picture, l_followed);
		DrawRectangle(0, c_height, c_width, window::c_toolbar, window::c_night);  // over the birds of the lower edge
		window::controls(l_environment, c_height, 10);
		const int l_percent = static_cast<int>(flock::agreement(*l_picture) * 100.0);
		DrawText(("flying the same way: " + std::to_string(l_percent) + " %").c_str(), 250, c_height + 15, 20,
				 window::c_text);
		EndDrawing();
	}
	CloseWindow();

	return 0;
}
