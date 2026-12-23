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

// The patrol of FirePatrol.hpp in a window: the terrain, and under it what the patrol has in mind. A click on the
// terrain lights a fire: the window asks the terrain, as anyone outside the system, and goes on drawing while it waits
// for the reply.

#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>

#include <Window.hpp>

#include "FirePatrol.hpp"

namespace {

	constexpr int c_size = 20;  // cells
	constexpr int c_cell = 40;  // pixels on a side of a cell
	constexpr int c_mind = 180;  // pixels under the terrain, for the mind of the patrol
	constexpr int c_width = c_size * c_cell;
	constexpr int c_top = c_cell;  // the terrain, under the row where the patrol walks

	using Reply = std::future<cam::transport::Result<cam::MessagePointer>>;

	// Water is blue, a fire an orange triangle; the patrol a disk above its cell, blue inside when it carries water
	void draw_terrain(const fire::Scene& p_scene, const fire::Mind& p_mind) {
		for (int i = 0; i < c_size; i++) {
			const std::string l_cell = p_scene.at(i);
			const float l_x = static_cast<float>(i * c_cell);
			DrawRectangle(i * c_cell + 1, c_top + 1, c_cell - 2, c_cell - 2,
						  l_cell == "water" ? window::c_blue : window::c_surface);
			if (l_cell == "fire") {
				DrawTriangle({l_x + c_cell / 2.0f, c_top + 6}, {l_x + 6, c_top + c_cell - 6},
							 {l_x + c_cell - 6, c_top + c_cell - 6}, window::c_orange);
			}
		}
		const int l_x = p_mind.m_place * c_cell + c_cell / 2;
		DrawCircle(l_x, c_top / 2, 14, window::c_text);
		DrawCircle(l_x, c_top / 2, 10, p_mind.m_has_water ? window::c_blue : window::c_night);
	}

	// A list on one line, cut when it is too long for the window
	template<class T> std::string line(const std::string& p_title, const T& p_items) {
		std::string l_line = p_title;
		for (const auto& l_item: p_items) {
			l_line += (l_line.size() == p_title.size() ? " " : ", ");
			if constexpr (std::is_same_v<std::decay_t<decltype(l_item)>, int>) {
				l_line += "fire at " + std::to_string(l_item);
			} else {
				l_line += l_item;
			}
			if (l_line.size() > 60) {
				return l_line + "...";
			}
		}
		return l_line.size() == p_title.size() ? p_title + " none" : l_line;
	}

	void draw_mind(const fire::Mind& p_mind) {
		const int l_top = c_top + c_cell + 16;
		const std::string l_lines[] = {line("Beliefs:", p_mind.m_fires), line("Desires:", p_mind.m_desires),
									   "Intention: " + p_mind.m_intention, line("Plan:", p_mind.m_plan)};
		for (int i = 0; i < 4; i++) {
			DrawText(l_lines[i].c_str(), 10, l_top + i * 30, 20, i == 2 ? window::c_orange : window::c_text);
		}
	}

	//! [click]
	// A click on a cell of the terrain asks for a fire there; the reply is read when it comes
	void light_on_click(const cam::Environment& p_environment, Reply& p_reply, std::string& p_status) {
		const Vector2 l_mouse = GetMousePosition();
		if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && l_mouse.y >= c_top && l_mouse.y < c_top + c_cell) {
			const int l_cell = static_cast<int>(l_mouse.x) / c_cell;
			p_reply = p_environment.ask_by_name("terrain", std::make_shared<const json>(json{{"light", l_cell}}),
												std::chrono::minutes(1));
			p_status = "a fire is asked for";
		}
		if (p_reply.valid() && p_reply.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			const auto l_answer = p_reply.get();
			p_status = l_answer && l_answer.value()->as_json()["lit"].get<bool>() ? "a fire is lit" : "no fire there";
		}
	}
	//! [click]

} // namespace

int main() {
	fire::Scene l_scene(c_size, {12});  // a first fire
	cam::Environment l_environment({.m_mode = cam::EnvironmentMasMode::Sequential, .m_delay_after_turn = 120});
	l_environment.add<fire::Terrain>(l_scene);
	l_environment.add<fire::Patrol>(l_scene);

	const int l_height = c_top + c_cell + c_mind;
	if (!window::open(c_width, l_height + window::c_toolbar, "CAM: fire patrol")) {
		return 1;
	}

	Reply l_reply;
	std::string l_status = "click on the terrain to light a fire";
	l_environment.step();  // the turn of the setups, then it holds until Play or Step
	std::thread l_simulation(&cam::Environment::start, &l_environment);
	while (!WindowShouldClose()) {
		light_on_click(l_environment, l_reply, l_status);
		const fire::Mind l_mind = l_scene.mind();
		BeginDrawing();
		ClearBackground(window::c_night);
		draw_terrain(l_scene, l_mind);
		draw_mind(l_mind);
		window::controls(l_environment, l_height, 1);
		DrawText(l_status.c_str(), 250, l_height + 15, 20, window::c_text);
		EndDrawing();
	}
	CloseWindow();

	l_environment.stop();
	l_simulation.join();
	return 0;
}
