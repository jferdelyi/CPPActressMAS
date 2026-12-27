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

// Reactive agents: explorers bring the samples of a planet back to their base. An explorer has no plan, no map and no
// memory: at each turn it follows the first of five rules that fits what it perceives where it stands. The planet is a
// grid: a cell holds one explorer, and its ground the samples left there; the base has room for all.

#pragma once

#include <cstdlib>
#include <string>

#include <CPPActressMAS/Grid.h>

namespace mars {

	// What an explorer shows
	struct Rover {
			bool m_carrying = false;
	};

	// The ground of a cell
	struct Soil {
			int m_samples = 0;
	};

	using Map = cam::Grid<Rover, Soil>;

	// The one thing every explorer knows: the environment shares it
	struct Base {
			cam::Cell m_cell;
	};

	//! [explorer]
	class Explorer final : public cam::Situated<Map> {
		private:
			bool m_carrying;

			//! [rules]
			// False if there is none: another explorer may take it in the same turn
			bool take_sample() {
				return space().ground(here()).m_samples > 0 && space().change_ground(here(), [](Soil& p_soil) {
					return p_soil.m_samples > 0 && p_soil.m_samples-- > 0;
				});
			}

			void drop_sample() {
				space().change_ground(here(), [](Soil& p_soil) { p_soil.m_samples++; });
			}
			//! [rules]

			// One cell closer to the base, along the longer way; false on an obstacle
			bool go_home(const cam::Cell p_base) {
				const auto [l_x, l_y] = here();
				const int l_dx = p_base.m_x - l_x;
				const int l_dy = p_base.m_y - l_y;
				if (std::abs(l_dx) > std::abs(l_dy)) {
					return move_to({l_x + (l_dx > 0 ? 1 : -1), l_y});
				}
				return move_to({l_x, l_y + (l_dy > 0 ? 1 : -1)});
			}

			void wander() {
				if (const auto l_cell = random().pick(space().free_beside(here()))) {
					move_to(*l_cell);
				}
			}

		public:
			explicit Explorer(const std::string& p_name, const bool p_carrying = false) :
					Situated(p_name, {p_carrying}),
					m_carrying(p_carrying) {}

			// Five rules: the first that fits wins, whatever the others say
			void default_action() override {
				const cam::Cell l_base = shared<Base>().m_cell;
				if (m_carrying && here() == l_base) {
					drop_sample();
					m_carrying = false;
				} else if (m_carrying) {
					if (!go_home(l_base)) {
						wander();
					}
				} else if (here() != l_base && take_sample()) {
					m_carrying = true;
				} else {
					wander();
				}
				show({m_carrying});
			}
	};
	//! [explorer]

	//! [planet]
	// The map, its base in the middle and its samples elsewhere, at random; ends once every sample is at the base
	class Planet : public cam::Environment {
		private:
			Map& m_map;
			const cam::Cell m_base;
			const int m_samples;

		public:
			Planet(const int p_size, const int p_samples, const int p_explorers,
				   const cam::EnvironmentConfig& p_config) :
					Environment(p_config),
					m_map(create_space<Map>(p_size, p_size)),
					m_base{p_size / 2, p_size / 2},
					m_samples(p_samples) {
				share(Base{m_base});
				m_map.allow_many(m_base);  // several explorers may stand there
				for (int i = 0; i < p_samples;) {
					const int l_x = random().below(p_size);
					const cam::Cell l_cell{l_x, random().below(p_size)};
					if (l_cell != m_base && m_map.ground(l_cell).m_samples == 0) {
						m_map.change_ground(l_cell, [](Soil& p_soil) { p_soil.m_samples = 1; });
						i++;
					}
				}
				for (int i = 1; i <= p_explorers; i++) {
					m_map.add<Explorer>(m_base, "explorer-" + std::to_string(i));
				}
			}

			void turn_finished(int) override {
				if (m_map.ground(m_base).m_samples == m_samples) {
					stop();
				}
			}
	};
	//! [planet]

}  // namespace mars
