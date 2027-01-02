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

// What the agents show (Agent::show) and who sees it: a loop on a type of view, one agent by its id, the environment from
// outside; what a Parallel turn hides until the next one, and what happens to the view of an agent that leaves.
// tests/unit/observables.cpp compares with the observables of the C#.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>

#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;
	using cam::Mode;

	constexpr Mode s_modes[] = {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel};

	// Its text is long enough to have its own block of memory
	struct Card {
		int m_number = 0;
		std::string m_text = std::string(64, 'x');
	};

	struct Badge {
		std::string m_word;
	};

	static_assert(std::ranges::input_range<cam::Look<Card>>);

	// Runs the functions given by the test: in its constructor, at each action
	struct Actor final : cam::Agent {
		using Act = std::function<void(Actor&)>;
		explicit Actor(const std::string& p_name, Act p_act = {}, const Act& p_at_birth = {}) :
				Agent(p_name),
				m_act(std::move(p_act)) {
			if (p_at_birth) {
				p_at_birth(*this);
			}
		}
		~Actor() override { s_destroyed++; }
		void default_action() override {
			if (m_act) {
				m_act(*this);
			}
		}
		using Agent::environment;
		using Agent::look;
		using Agent::show;
		using Agent::turn;
		static inline std::atomic<int> s_destroyed{0};

		// The numbers of the cards it sees
		std::vector<int> numbers() const {
			std::vector<int> l_numbers;
			for (const auto& l_seen: look<Card>()) {
				l_numbers.push_back(l_seen.m_view.m_number);
			}
			return l_numbers;
		}
		int number_of(const cam::AgentId& p_id) const {
			const Card* const l_card = look<Card>(p_id);
			return l_card ? l_card->m_number : -1;
		}

		std::vector<std::vector<int>> m_seen;  // at each turn
		std::vector<int> m_found;  // the same, by an id

	private:
		Act m_act;
	};

	// Calls a function after each turn
	struct Hooked final : cam::Environment {
		using Environment::Environment;
		void turn_finished(const int p_turn) override {
			if (m_hook) {
				m_hook(p_turn);
			}
		}
		std::function<void(int)> m_hook;
	};

	cam::EnvironmentConfig turns(const int p_turns, const Mode p_mode) {
		return {.m_turns = p_turns, .m_mode = p_mode, .m_run_setup_separately = false};
	}

	template<typename View> std::vector<std::string> names_of(const cam::Look<View>& p_look) {
		std::vector<std::string> l_names;
		for (const auto& l_seen: p_look) {
			l_names.push_back(l_seen.m_name);
		}
		return l_names;
	}

}  // namespace

TEST_CASE("what an agent showed before its first turn is seen from that turn on, the last view only") {
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(2, l_mode));
		const auto l_shower = std::make_shared<Actor>("shower", Actor::Act(), [](Actor& p_actor) {
			p_actor.show(Card{1});
			p_actor.show(Card{2});
		});
		const auto l_viewer = std::make_shared<Actor>("viewer", [&](Actor& p_actor) {
			p_actor.m_seen.push_back(p_actor.numbers());
			p_actor.m_found.push_back(p_actor.number_of(l_shower->id()));
		});
		l_environment.add(l_viewer);
		l_environment.add(l_shower);
		l_environment.start();
		CHECK(l_viewer->m_seen == std::vector<std::vector<int>>{{2}, {2}});
		CHECK(l_viewer->m_found == std::vector<int>{2, 2});
	}
}

TEST_CASE("Parallel: what an agent shows in a turn, once or more, for the first time or not, is seen in the next one") {
	Hooked l_environment(turns(20, Mode::Parallel));
	std::atomic<int> l_shown{-1};  // the last turn in which the shower ran
	const auto l_shower = std::make_shared<Actor>("shower", [&](Actor& p_actor) {
		if (p_actor.turn() >= 3) {  // nothing before
			p_actor.show(Card{-1});
			p_actor.show(Card{p_actor.turn()});
		}
		l_shown = p_actor.turn();
	});
	std::vector<std::shared_ptr<Actor>> l_viewers;
	const auto l_add = [&] {
		l_viewers.push_back(std::make_shared<Actor>("viewer", [&](Actor& p_actor) {
			// After the shower, when its thread gets there in time
			(void) cam::test::wait_until([&] { return l_shown == p_actor.turn(); }, 20ms, 0ms);
			p_actor.m_seen.push_back(p_actor.numbers());
			p_actor.m_found.push_back(p_actor.number_of(l_shower->id()));
		}));
		l_environment.add(l_viewers.back());
	};
	std::ranges::for_each(std::views::iota(0, 20), [&](int) { l_add(); });
	l_environment.add(l_shower);
	std::ranges::for_each(std::views::iota(0, 20), [&](int) { l_add(); });
	std::vector<int> l_after;
	l_environment.m_hook = [&](int) {
		const auto l_look = l_environment.look<Card>();
		l_after.push_back(l_look.empty() ? -1 : (*l_look.begin()).m_view.m_number);
	};
	l_environment.start();
	for (int i = 0; i < 20; i++) {
		CHECK(l_after[static_cast<std::size_t>(i)] == (i < 3 ? -1 : i));  // between two turns: the last view
		for (const auto& l_viewer: l_viewers) {
			REQUIRE(l_viewer->m_seen[static_cast<std::size_t>(i)] ==
					(i < 4 ? std::vector<int>{} : std::vector<int>{i - 1}));
			REQUIRE(l_viewer->m_found[static_cast<std::size_t>(i)] == (i < 4 ? -1 : i - 1));
		}
	}
}

TEST_CASE("an agent shows views of several types, and sees itself by its id only") {
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(2, l_mode));
		const auto l_both = std::make_shared<Actor>(
			"both",
			[](Actor& p_actor) {
				p_actor.m_seen.push_back(p_actor.numbers());
				p_actor.m_found.push_back(p_actor.number_of(p_actor.id()));
			},
			[](Actor& p_actor) {
				p_actor.show(Card{7});
				p_actor.show(Badge{"red"});
			});
		l_environment.add(l_both);
		const cam::AgentId l_badge =
			l_environment.add<Actor>("badge", Actor::Act(), [](Actor& p_actor) { p_actor.show(Badge{"blue"}); });
		l_environment.start();
		CHECK(l_both->m_seen == std::vector<std::vector<int>>{{}, {}});
		CHECK(l_both->m_found == std::vector<int>{7, 7});
		CHECK(l_both->number_of(l_badge) == -1);  // there, but it shows no card
		CHECK(l_both->number_of(cam::AgentId::generate()) == -1);
		CHECK(names_of(l_environment.look<Card>()) == std::vector<std::string>{"both"});
		CHECK(names_of(l_environment.look<Badge>()) == std::vector<std::string>{"both", "badge"});
		CHECK(l_environment.look<int>().empty());
	}
}

TEST_CASE("an agent that stops is seen until the end of a Parallel turn, no more in a sequential one") {
	for (const Mode l_mode: {Mode::Sequential, Mode::Parallel}) {
		cam::Environment l_environment(turns(3, l_mode));
		std::atomic<bool> l_stopped{false};
		const cam::AgentId l_quitter = l_environment.add<Actor>(
			"quitter",
			[&](Actor& p_actor) {
				if (p_actor.turn() == 1) {
					p_actor.stop();
					l_stopped = true;
				}
			},
			[](Actor& p_actor) { p_actor.show(Card{1}); });
		const auto l_viewer = std::make_shared<Actor>("viewer", [&](Actor& p_actor) {
			if (p_actor.turn() == 1) {
				(void) cam::test::wait_until([&] { return l_stopped.load(); }, 2s, 0ms);
			}
			p_actor.m_seen.push_back(p_actor.numbers());
			p_actor.m_found.push_back(p_actor.number_of(l_quitter));
		});
		l_environment.add(l_viewer);
		l_environment.start();
		const int l_during = l_mode == Mode::Parallel ? 1 : -1;
		CHECK(l_viewer->m_found == std::vector<int>{1, l_during, -1});
		CHECK(l_viewer->m_seen[1].empty() == (l_during == -1));
		CHECK(l_viewer->m_seen[2].empty());
	}
}

TEST_CASE("an agent that stops, then shows for the first time in the same turn, is seen by nobody") {
	for (const Mode l_mode: s_modes) {
		CAPTURE(static_cast<int>(l_mode));
		cam::Environment l_environment(turns(3, l_mode));
		const auto l_quitter = std::make_shared<Actor>("quitter", [](Actor& p_actor) {
			if (p_actor.turn() == 1) {
				p_actor.stop();
				p_actor.show(Card{1});
			}
		});
		const auto l_viewer = std::make_shared<Actor>("viewer", [&](Actor& p_actor) {
			p_actor.m_seen.push_back(p_actor.numbers());
			p_actor.m_found.push_back(p_actor.number_of(l_quitter->id()));
		});
		l_environment.add(l_quitter);
		l_environment.add(l_viewer);
		l_environment.start();
		CHECK(l_viewer->m_seen == std::vector<std::vector<int>>(3));
		CHECK(l_viewer->m_found == std::vector<int>{-1, -1, -1});
		CHECK(l_environment.look<Card>().empty());
	}
}

TEST_CASE("Parallel: an agent that shows for the first time is found by its id in the next turn only") {
	cam::Environment l_environment(turns(3, Mode::Parallel));
	std::atomic<bool> l_shown{false};
	const auto l_shower = std::make_shared<Actor>("shower", [&](Actor& p_actor) {
		if (p_actor.turn() == 1) {
			p_actor.show(Card{1});
			l_shown = true;
		}
	});
	const auto l_viewer = std::make_shared<Actor>("viewer", [&](Actor& p_actor) {
		if (p_actor.turn() == 1) {
			(void) cam::test::wait_until([&] { return l_shown.load(); }, 2s, 0ms);
		}
		p_actor.m_seen.push_back(p_actor.numbers());
		p_actor.m_found.push_back(p_actor.number_of(l_shower->id()));
	});
	l_environment.add(l_shower);
	l_environment.add(l_viewer);
	l_environment.start();
	CHECK(l_viewer->m_seen == std::vector<std::vector<int>>{{}, {}, {1}});
	CHECK(l_viewer->m_found == std::vector<int>{-1, -1, 1});
}

TEST_CASE("an agent removed before its insertion, while another looks at it, lives until the end of the turn") {
	Actor::s_destroyed = 0;
	Hooked l_environment(turns(2, Mode::Sequential));
	std::vector<std::string> l_notes;
	l_environment.add<Actor>("viewer", [&](Actor& p_actor) {
		if (p_actor.turn() != 0) {
			return;
		}
		const cam::AgentId l_id =
			p_actor.environment()->add<Actor>("short", Actor::Act(), [](Actor& p_short) { p_short.show(Card{3}); });
		for (const auto& l_seen: p_actor.look<Card>()) {
			std::thread([&] { p_actor.environment()->remove(l_id); }).join();
			l_notes.push_back(l_seen.m_name + " " + std::to_string(l_seen.m_view.m_text.size()));
		}
		l_notes.push_back(p_actor.look<Card>().empty() ? "gone" : "there");
		l_notes.push_back(p_actor.number_of(l_id) == -1 ? "gone" : "there");
		l_notes.push_back("destroyed: " + std::to_string(Actor::s_destroyed.load()));
	});
	l_environment.start();
	CHECK(l_notes == std::vector<std::string>{"short 64", "gone", "gone", "destroyed: 0"});
	CHECK(Actor::s_destroyed == 1);
	// Without a simulation, it leaves at once
	l_environment.remove(l_environment.add<Actor>("late", Actor::Act(), [](Actor& p_late) { p_late.show(Card{4}); }));
	CHECK(Actor::s_destroyed == 2);
	CHECK(l_environment.look<Card>().empty());
}

TEST_CASE("the others stay in their order when some leave") {
	for (const Mode l_mode: s_modes) {
		Hooked l_environment(turns(4, l_mode));
		std::vector<cam::AgentId> l_ids;
		for (int i = 0; i < 100; i++) {
			l_ids.push_back(
				l_environment.add<Actor>("a", Actor::Act(), [i](Actor& p_actor) { p_actor.show(Card{i}); }));
		}
		const auto l_viewer =
			std::make_shared<Actor>("viewer", [](Actor& p_actor) { p_actor.m_seen.push_back(p_actor.numbers()); });
		l_environment.add(l_viewer);
		l_environment.m_hook = [&](const int p_turn) {
			for (std::size_t i = static_cast<std::size_t>(p_turn); i < 100; i += 3) {
				l_environment.remove(l_ids[i]);
			}
			if (p_turn == 1) {
				l_environment.add<Actor>("a", Actor::Act(), [](Actor& p_actor) { p_actor.show(Card{100}); });
			}
		};
		l_environment.start();
		for (std::size_t l_turn = 0; l_turn < 4; l_turn++) {
			std::vector<int> l_expected;
			for (int i = 0; i < 100; i++) {
				if (i % 3 >= static_cast<int>(l_turn)) {
					l_expected.push_back(i);
				}
			}
			if (l_turn >= 2) {
				l_expected.push_back(100);
			}
			CHECK(l_viewer->m_seen[l_turn] == l_expected);
		}
	}
}

TEST_CASE(
	"agents born in a Parallel turn are seen in the order of their insertion, even if the environment looked first") {
	Hooked l_environment(turns(5, Mode::Parallel));
	for (int i = 0; i < 40; i++) {
		l_environment.add<Actor>("parent", [](Actor& p_parent) {
			if (p_parent.turn() == 1 || p_parent.turn() == 2) {
				std::this_thread::sleep_for(100us);  // long enough for several threads to share the turn
				p_parent.environment()->add<Actor>("child", Actor::Act{},
												   [](Actor& p_child) { p_child.show(Card{1}); });
			}
		});
	}
	std::vector<cam::AgentId> l_seen;
	l_environment.m_hook = [&](const int p_turn) {
		if (p_turn < 2) {
			return;  // the first look comes when those of the second turn are not inserted yet
		}
		l_seen.clear();
		for (const auto& l_card: l_environment.look<Card>()) {
			l_seen.push_back(l_card.m_id);
		}
	};
	l_environment.start();
	std::vector<cam::AgentId> l_children = l_environment.all_agents();
	l_children.erase(l_children.begin(), l_children.begin() + 40);
	REQUIRE(l_children.size() == 80);
	CHECK(l_seen == l_children);
}

TEST_CASE("an agent that goes to another environment is seen there only, as it showed itself last") {
	for (const Mode l_mode: s_modes) {
		auto l_first = std::make_unique<cam::Environment>(turns(2, l_mode));
		bool l_shows = true;
		const auto l_shower = std::make_shared<Actor>("shower", [&](Actor& p_actor) {
			if (l_shows) {
				p_actor.show(Card{p_actor.turn() + 1});
			}
		});
		l_first->add(l_shower);
		l_first->start();  // shows 1, then 2 in its second turn
		l_shows = false;
		CHECK(names_of(l_first->look<Card>()).size() == 1);
		bool l_is_kept = false;
		SUBCASE("removed from the first one") {
			l_first->remove(l_shower->id());
			CHECK(l_first->look<Card>().empty());
			l_is_kept = true;
		}
		SUBCASE("the first one is destroyed") {
			l_first.reset();
		}
		cam::Environment l_second(turns(3, l_mode));
		const auto l_viewer =
			std::make_shared<Actor>("viewer", [](Actor& p_actor) { p_actor.m_seen.push_back(p_actor.numbers()); });
		l_second.add(l_shower);
		l_second.add(l_viewer);
		l_second.start();
		CHECK(l_viewer->m_seen == std::vector<std::vector<int>>{{2}, {2}, {2}});  // its second turn there as well
		if (l_is_kept) {
			CHECK(l_first->look<Card>().empty());
		}
	}
}

TEST_CASE("an agent that comes from an environment of another mode is seen as it showed itself last, then goes on") {
	for (const Mode l_mode: s_modes) {
		for (const Mode l_next_mode: s_modes) {
			for (const int l_turns: {1, 2, 3}) {
				CAPTURE(l_turns);
				bool l_shows = true;
				const auto l_shower = std::make_shared<Actor>("shower", [&](Actor& p_actor) {
					if (l_shows) {
						p_actor.show(Card{p_actor.turn() + 1});
					}
				});
				{
					cam::Environment l_first(turns(l_turns, l_mode));
					l_first.add(l_shower);
					l_first.start();
				}
				l_shows = false;
				cam::Environment l_second(turns(4, l_next_mode));  // it goes through the turns of the first one
				const auto l_viewer = std::make_shared<Actor>(
					"viewer", [](Actor& p_actor) { p_actor.m_seen.push_back(p_actor.numbers()); });
				l_second.add(l_shower);
				l_second.add(l_viewer);
				l_second.start();
				CHECK(l_viewer->m_seen == std::vector<std::vector<int>>(4, {l_turns}));
				l_shows = true;
				l_second.start();
				l_shows = false;
				l_second.start();
				CHECK(l_viewer->m_seen.back() == std::vector<int>{8});  // shown in the last of its eight turns
			}
		}
	}
}

TEST_CASE("the environment looks between two turns, never while the agents run") {
	for (const Mode l_mode: s_modes) {
		Hooked l_environment(turns(2, l_mode));
		std::atomic<int> l_refused{0};
		l_environment.add<Actor>("a", [&](Actor& p_actor) {
			p_actor.show(Card{1});
			try {
				(void) p_actor.environment()->look<Card>();
			} catch (const std::logic_error&) { l_refused++; }
		});
		l_environment.m_hook = [&](int) {
			CHECK(names_of(l_environment.look<Card>()) == std::vector<std::string>{"a"});
			std::thread([&] {
				try {
					(void) l_environment.look<Card>();
				} catch (const std::logic_error&) { l_refused++; }
			}).join();
		};
		l_environment.start();
		CHECK(l_refused == 4);
		std::thread([&] { CHECK(names_of(l_environment.look<Card>()).size() == 1); }).join();
	}
}

TEST_CASE("an agent looks at nobody before it is in an environment") {
	const Actor l_early("early");
	CHECK_THROWS_AS((void) l_early.look<Card>(), std::logic_error);
	CHECK_THROWS_AS((void) l_early.look<Card>(cam::AgentId::generate()), std::logic_error);
}

TEST_CASE("agents that come, show, look and leave from every thread of a Parallel simulation") {
	Hooked l_environment(turns(40, Mode::Parallel));
	std::atomic<int> l_wrong{0};
	const Actor::Act l_child = [&](Actor& p_actor) {
		for (const auto& l_seen: p_actor.look<Card>()) {
			l_wrong += l_seen.m_view.m_text.size() == 64 && l_seen.m_view.m_number >= p_actor.turn() ? 1 : 0;
		}
		p_actor.show(Card{p_actor.turn()});
		p_actor.stop();
	};
	for (int i = 0; i < 50; i++) {
		l_environment.add<Actor>("parent", [&](Actor& p_actor) {
			const cam::AgentId l_id =
				p_actor.environment()->add<Actor>("child", l_child, [](Actor& p_child) { p_child.show(Card{-1}); });
			if (p_actor.turn() % 4 == 0) {
				p_actor.environment()->remove(l_id);
			}
		});
	}
	l_environment.start();
	CHECK(l_wrong == 0);
	CHECK(l_environment.agents_count() == 50 + 50);  // the children of the last turn
}
