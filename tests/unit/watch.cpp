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


// Agent::watch: an agent told of what changes in what the others show. When it is told, of whom, how it stops, and, at
// random, that what it was told is what a look gives. The agents record and never assert.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/Grid.h>

namespace {

	using cam::Mode;

	constexpr Mode s_modes[] = {Mode::Sequential, Mode::SequentialRandom, Mode::Parallel};

	struct Card {
		int m_number = 0;
	};

	struct Badge {
		int m_number = 0;
	};

	// Runs the functions given by the test: at its setup, at each action, at each message
	struct Actor final : cam::Agent {
		using Act = std::function<void(Actor&)>;
		explicit Actor(const std::string& p_name, Act p_setup = {}, Act p_act = {}) :
				Agent(p_name),
				m_setup(std::move(p_setup)),
				m_act(std::move(p_act)) {}
		void setup() override {
			if (m_setup) {
				m_setup(*this);
			}
		}
		void action(const cam::MessagePointer& p_message) override {
			m_heard.push_back(at("message " + p_message->as_text()));
		}
		void default_action() override {
			m_actions++;
			if (m_act) {
				m_act(*this);
			}
		}
		void move_failed(const cam::Error&) override { m_failures++; }
		using Agent::look;
		using Agent::show;
		using Agent::turn;
		using Agent::unwatch;
		using Agent::watch;

		std::string at(const std::string& p_what) const { return std::to_string(turn()) + ": " + p_what; }

		// What it hears of a card, as "turn: name number", without a number when it is gone
		void hear(const cam::Change<Card>& p_card) {
			m_heard.push_back(
				at(p_card.m_name + (p_card.m_view ? " " + std::to_string(p_card.m_view->m_number) : " gone")));
		}
		void listen() {
			watch<Card>([this](const cam::Change<Card>& p_card) { hear(p_card); });
		}

		std::vector<std::string> m_heard;
		int m_actions = 0;
		int m_failures = 0;

	private:
		Act m_setup;
		Act m_act;
	};

	using Heard = std::vector<std::string>;

	std::shared_ptr<Actor> actor(const std::string& p_name, Actor::Act p_setup = {}, Actor::Act p_act = {}) {
		return std::make_shared<Actor>(p_name, std::move(p_setup), std::move(p_act));
	}

	// Watches all the cards
	std::shared_ptr<Actor> listener(const std::string& p_name) {
		return actor(p_name, [](Actor& p_actor) { p_actor.listen(); });
	}

	cam::EnvironmentConfig turns(const int p_turns, const Mode p_mode) {
		return {.m_turns = p_turns, .m_mode = p_mode, .m_seed = 1, .m_run_setup_separately = false};
	}

}  // namespace

TEST_CASE("an agent hears first of what is shown already, then of each view shown again, even the same") {
	const auto l_show = [](Actor& p_actor) {
		if (p_actor.turn() == 2 || p_actor.turn() == 3) {
			p_actor.show(Card{7});
		}
	};
	const auto l_begin = [](Actor& p_actor) { p_actor.show(Card{1}); };
	SUBCASE("one after the other: at its next turn, which comes before or after") {
		cam::Environment l_environment(turns(6, Mode::Sequential));
		const auto l_before = listener("before");
		const auto l_after = listener("after");
		l_environment.add(l_before);
		l_environment.add(actor("shower", l_begin, l_show));
		l_environment.add(l_after);
		l_environment.start();
		CHECK(l_before->m_heard == Heard{"1: shower 1", "3: shower 7", "4: shower 7"});
		CHECK(l_after->m_heard == Heard{"0: shower 1", "2: shower 7", "3: shower 7"});
		CHECK(l_after->m_actions == 6);  // told or not, it acts
	}
	SUBCASE("in parallel: in the next turn, for all") {
		cam::Environment l_environment(turns(6, Mode::Parallel));
		const auto l_before = listener("before");
		const auto l_after = listener("after");
		l_environment.add(l_before);
		l_environment.add(actor("shower", l_begin, l_show));
		l_environment.add(l_after);
		l_environment.start();
		CHECK(l_before->m_heard == Heard{"1: shower 1", "3: shower 7", "4: shower 7"});
		CHECK(l_after->m_heard == l_before->m_heard);
		CHECK(l_after->m_actions == 6);
	}
}

TEST_CASE("of two views shown in a turn, an agent hears of the last one, once") {
	for (const Mode l_mode: s_modes) {
		CAPTURE(static_cast<int>(l_mode));
		cam::Environment l_environment(turns(5, l_mode));
		const auto l_listener = listener("listener");
		l_environment.add(l_listener);
		l_environment.add(actor("shower", {}, [](Actor& p_actor) {
			if (p_actor.turn() == 1) {
				p_actor.show(Card{1});
				p_actor.show(Card{2});
			}
		}));
		l_environment.start();
		REQUIRE(l_listener->m_heard.size() == 1);
		CHECK(l_listener->m_heard.front().ends_with(": shower 2"));
	}
}

TEST_CASE("an agent hears nothing of itself, nor of another type of view") {
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(5, l_mode));
		int l_of_itself = 0;
		const auto l_alone = actor(
			"alone",
			[&l_of_itself](Actor& p_actor) {
				p_actor.listen();
				p_actor.watch<Card>(p_actor.id(), [&l_of_itself](const cam::Change<Card>&) { l_of_itself++; });
			},
			[](Actor& p_actor) { p_actor.show(Card{p_actor.turn()}); });
		l_environment.add(l_alone);
		l_environment.add(actor("other", {}, [](Actor& p_actor) { p_actor.show(Badge{p_actor.turn()}); }));
		l_environment.start();
		CHECK(l_alone->m_heard.empty());
		CHECK(l_of_itself == 0);
	}
}

TEST_CASE("an agent hears before its messages") {
	cam::Environment l_environment(turns(3, Mode::Sequential));
	const auto l_listener = listener("listener");
	const cam::AgentId l_id = l_listener->id();
	l_environment.add(actor("shower", {}, [l_id](Actor& p_actor) {
		if (p_actor.turn() == 1) {
			(void) p_actor.send(l_id, "hello");
			p_actor.show(Card{3});
		}
	}));
	l_environment.add(l_listener);
	l_environment.start();
	CHECK(l_listener->m_heard == Heard{"1: shower 3", "1: message hello"});
}

TEST_CASE("an agent that stops, or that the program removes, is told gone once, by its id and its name") {
	for (const Mode l_mode: s_modes) {
		CAPTURE(static_cast<int>(l_mode));
		cam::Environment l_environment(turns(4, l_mode));
		std::vector<cam::AgentId> l_gone;
		const auto l_listener = actor("listener", [&l_gone](Actor& p_actor) {
			p_actor.watch<Card>([&l_gone](const cam::Change<Card>& p_card) {
				if (!p_card.m_view) {
					l_gone.push_back(p_card.m_id);
				}
			});
			p_actor.listen();  // a second function hears the same
		});
		const auto l_show = [](Actor& p_actor) { p_actor.show(Card{1}); };
		const auto l_first = l_environment.add(actor("first", l_show, [](Actor& p_actor) {
			if (p_actor.turn() == 2) {
				p_actor.show(Card{2});  // not heard: gone in the same turn
				p_actor.stop();
			}
		}));
		l_environment.add(l_listener);
		const auto l_second = l_environment.add(actor("second", l_show));
		l_environment.start();
		l_environment.remove(l_second);
		l_environment.start();
		CHECK(l_gone == std::vector<cam::AgentId>{l_first, l_second});
		const auto l_heard = [&l_listener](const std::string& p_end) {
			return std::ranges::count_if(l_listener->m_heard,
										 [&p_end](const std::string& p_line) { return p_line.ends_with(p_end); });
		};
		CHECK(l_heard(": first gone") == 1);
		CHECK(l_heard(": second gone") == 1);
		CHECK(l_heard(": first 2") == 0);
		if (l_mode == Mode::Sequential) {
			CHECK(std::ranges::count(l_listener->m_heard, "2: first gone") == 1);  // at once, as a look
		}
	}
}

TEST_CASE("of an agent that stops, then shows for the first time in the same turn, nothing is heard") {
	for (const Mode l_mode: s_modes) {
		CAPTURE(static_cast<int>(l_mode));
		cam::Environment l_environment(turns(4, l_mode));
		const auto l_before = listener("before");
		const auto l_after = listener("after");
		l_environment.add(l_before);
		l_environment.add(actor("quitter", {}, [](Actor& p_actor) {
			if (p_actor.turn() == 1) {
				p_actor.stop();
				p_actor.show(Card{1});
			}
		}));
		l_environment.add(l_after);
		l_environment.start();
		CHECK(l_before->m_heard == Heard{});
		CHECK(l_after->m_heard == Heard{});
	}
}

TEST_CASE("one agent is watched by its id, before it comes and until it leaves; the others are not heard") {
	for (const Mode l_mode: s_modes) {
		CAPTURE(static_cast<int>(l_mode));
		cam::Environment l_environment(turns(4, l_mode));
		const auto l_star = actor(
			"star", [](Actor& p_actor) { p_actor.show(Card{0}); },
			[](Actor& p_actor) {
				if (p_actor.turn() == 6) {
					p_actor.show(Card{6});
				} else if (p_actor.turn() == 8) {
					p_actor.stop();
				}
			});
		const auto l_fan = actor("fan", [l_id = l_star->id()](Actor& p_actor) {
			p_actor.watch<Card>(l_id, [&p_actor](const cam::Change<Card>& p_card) { p_actor.hear(p_card); });
		});
		l_environment.add(actor("other", {}, [](Actor& p_actor) { p_actor.show(Card{p_actor.turn()}); }));
		l_environment.add(l_fan);
		l_environment.start();
		CHECK(l_fan->m_heard.empty());
		l_environment.add(l_star);
		l_environment.start();
		l_environment.start();
		if (l_mode == Mode::SequentialRandom) {  // in the turn of the change or in the next one
			REQUIRE(l_fan->m_heard.size() == 3);
			CHECK(l_fan->m_heard[0].ends_with(": star 0"));
			CHECK(l_fan->m_heard[1].ends_with(": star 6"));
			CHECK(l_fan->m_heard[2].ends_with(": star gone"));
		} else {
			CHECK(l_fan->m_heard == Heard{"5: star 0", "7: star 6", "9: star gone"});
		}
	}
}

TEST_CASE("an agent that stops, unwatches or throws while it hears hears no more") {
	enum class Then { Stop, Unwatch, UnwatchOther, Throw };
	// Any order: this agent may run before some of the others, and so hear of them a turn later
	const auto l_is_any_order = [](const Mode p_mode) { return p_mode == Mode::SequentialRandom; };
	for (const Mode l_mode: s_modes) {
		for (const bool l_is_late: {false, true}) {  // of what is shown already, or of the changes
			for (const int l_showers: {3, 70}) {  // the changes come by packets
				for (const Then l_then: {Then::Stop, Then::Unwatch, Then::UnwatchOther, Then::Throw}) {
					CAPTURE(static_cast<int>(l_mode));
					CAPTURE(l_is_late);
					CAPTURE(l_showers);
					CAPTURE(static_cast<int>(l_then));
					cam::Environment l_environment(turns(5, l_mode));
					const int l_last = l_is_late ? l_showers + 2 : 2;
					int l_cards = 0;
					int l_badges = 0;
					const auto l_listener = actor("listener", [&](Actor& p_actor) {
						p_actor.watch<Card>([&, l_text = std::string(40, 'x')](const cam::Change<Card>&) {
							if (++l_cards != l_last) {
								return;
							}
							switch (l_then) {
								case Then::Stop: p_actor.stop(); break;
								case Then::Unwatch: p_actor.unwatch<Card>(); break;
								case Then::UnwatchOther: p_actor.unwatch<Badge>(); break;
								case Then::Throw: throw std::runtime_error("heard " + l_text);
							}
						});
						p_actor.watch<Badge>([&](const cam::Change<Badge>&) { l_badges++; });
					});
					const auto l_show = [](Actor& p_actor) {
						p_actor.show(Card{p_actor.turn()});
						p_actor.show(Badge{p_actor.turn()});
					};
					for (int i = 0; i < l_showers; i++) {
						l_environment.add(actor("shower", l_show, l_show));
					}
					l_environment.add(l_listener);
					if (l_then == Then::Throw) {
						CHECK_THROWS(l_environment.start());
						CHECK(l_cards == l_last);
						l_environment.start();  // what was left is told again
						CHECK(l_cards >= l_last + (l_is_any_order(l_mode) ? 3 : 4) * l_showers);
						continue;
					}
					l_environment.start();
					if (l_then == Then::UnwatchOther) {
						CHECK(l_cards > l_last);
						CHECK(l_badges <= 2 * l_showers);
						if (!l_is_any_order(l_mode)) {
							CHECK(l_badges == (l_is_late ? l_showers : 0));
						}
					} else {
						CHECK(l_cards == l_last);
					}
					if (l_then == Then::Unwatch) {
						CHECK(l_badges >= (l_is_any_order(l_mode) ? 2 : 4) * l_showers);
						CHECK(l_listener->m_actions == 5);
					}
				}
			}
		}
	}
}

TEST_CASE("what an exception kept an agent from hearing is told at its next turn") {
	for (const Mode l_mode: s_modes) {
		for (const int l_showers: {5, 100}) {
			for (const bool l_do_all_show: {false, true}) {  // most of the views change, or few of them
				CAPTURE(static_cast<int>(l_mode));
				CAPTURE(l_showers);
				CAPTURE(l_do_all_show);
				cam::Environment l_environment(turns(6, l_mode));
				std::map<cam::AgentId, int> l_known;
				bool l_has_thrown = false;
				const auto l_listener = actor("listener", [&](Actor& p_actor) {
					p_actor.watch<Card>([&](const cam::Change<Card>& p_card) {
						if (p_card.m_view->m_number == 2 && !std::exchange(l_has_thrown, true)) {
							throw std::runtime_error("the first of them");
						}
						l_known[p_card.m_id] = p_card.m_view->m_number;
					});
				});
				for (int i = 0; i < l_showers; i++) {
					const bool l_shows_again = l_do_all_show || i % 4 == 0;
					l_environment.add(actor(
						"shower", [](Actor& p_actor) { p_actor.show(Card{1}); },
						[l_shows_again](Actor& p_actor) {
							if (l_shows_again && p_actor.turn() == 2) {  // once, and never again
								p_actor.show(Card{2});
							}
						}));
				}
				l_environment.add(l_listener);
				CHECK_THROWS(l_environment.start());
				l_environment.start();
				std::map<cam::AgentId, int> l_expected;
				for (const auto& l_seen: l_environment.look<Card>()) {
					l_expected[l_seen.m_id] = l_seen.m_view.m_number;
				}
				CHECK(static_cast<int>(l_expected.size()) == l_showers);
				CHECK(l_known == l_expected);
			}
		}
	}
}

TEST_CASE("a function that cannot be moved for sure, or that counts in itself, is called as any other") {
	struct Careful {
		Careful(Actor& p_actor) : m_actor(&p_actor) {}
		Careful(const Careful& p_other) : m_actor(p_other.m_actor), m_count(p_other.m_count) {}  // no promise
		void operator()(const cam::Change<Card>&) { m_actor->m_heard.push_back(std::to_string(++m_count)); }
		Actor* m_actor;
		int m_count = 0;
	};
	static_assert(!std::is_nothrow_move_constructible_v<Careful>);
	for (const Mode l_mode: s_modes) {
		cam::Environment l_environment(turns(4, l_mode));
		const auto l_careful = actor("careful", [](Actor& p_actor) { p_actor.watch<Card>(Careful(p_actor)); });
		const auto l_counting = actor("counting", [](Actor& p_actor) {
			p_actor.watch<Card>([&p_actor, l_count = 0](const cam::Change<Card>&) mutable {
				p_actor.m_heard.push_back(std::to_string(++l_count));
			});
		});
		l_environment.add(actor("shower", {}, [](Actor& p_actor) { p_actor.show(Card{1}); }));
		l_environment.add(l_careful);
		l_environment.add(l_counting);
		l_environment.start();
		CHECK(l_careful->m_heard.size() >= 3);
		CHECK(l_careful->m_heard.back() == std::to_string(l_careful->m_heard.size()));
		CHECK(l_counting->m_heard.back() == std::to_string(l_counting->m_heard.size()));
	}
}

TEST_CASE("an agent watches in an environment only, and may outlive it") {
	const auto l_listener = listener("listener");
	CHECK_THROWS_AS(l_listener->listen(), std::logic_error);
	{
		cam::Environment l_environment(turns(3, Mode::Parallel));
		l_environment.add(actor("shower", {}, [](Actor& p_actor) { p_actor.show(Card{1}); }));
		l_environment.add(l_listener);
		l_environment.start();
	}
	CHECK_FALSE(l_listener->m_heard.empty());
	l_listener->unwatch<Card>();
}

TEST_CASE("in parallel, what an agent hears comes in the same order at each run, with any number of threads") {
	const auto l_run = [] {
		cam::Environment l_environment(turns(8, Mode::Parallel));
		const auto l_listener = listener("listener");
		l_environment.add(l_listener);
		for (int i = 0; i < 200; i++) {
			// All of them for the first time in the same turn, then some
			l_environment.add(actor("shower-" + std::to_string(i), {}, [i](Actor& p_actor) {
				if (p_actor.turn() == 2 || (p_actor.turn() > 2 && (i + p_actor.turn()) % 5 == 0)) {
					p_actor.show(Card{i});
				}
			}));
		}
		l_environment.start();
		return l_listener->m_heard;
	};
	const Heard l_first = l_run();
	CHECK(l_first.size() == 200 + 4 * 40);
	for (int i = 0; i < 10; i++) {
		CHECK(l_run() == l_first);
	}
}

TEST_CASE("what is shown between two turns, by a hook of the program, is heard in the next one") {
	struct Hooked final : cam::Environment {
		using Environment::Environment;
		void turn_finished(const int p_turn) override {
			if (p_turn >= 2) {
				m_shower->show(Card{100 + p_turn});
			}
		}
		std::shared_ptr<Actor> m_shower;
	};
	for (const Mode l_mode: s_modes) {
		for (const int l_others: {0, 20}) {  // alone to change, or among many
			CAPTURE(static_cast<int>(l_mode));
			CAPTURE(l_others);
			Hooked l_environment(turns(6, l_mode));
			l_environment.m_shower = actor("shower", [](Actor& p_actor) { p_actor.show(Card{0}); });
			const auto l_listener = listener("listener");
			l_environment.add(l_environment.m_shower);
			for (int i = 0; i < l_others; i++) {
				l_environment.add(actor("other", {}, [](Actor& p_actor) { p_actor.show(Card{p_actor.turn()}); }));
			}
			l_environment.add(l_listener);
			l_environment.start();
			Heard l_heard = l_listener->m_heard;
			std::erase_if(l_heard, [](const std::string& p_line) { return p_line.find("shower 10") == p_line.npos; });
			CHECK(l_heard == Heard{"3: shower 102", "4: shower 103", "5: shower 104"});
		}
	}
}

TEST_CASE("an agent whose move fails hears on its return of what changed and of who left meanwhile") {
	const auto l_network = [](const std::string& p_name) {
		return cam::EnvironmentConfig{.m_turns = 1,
									  .m_mode = Mode::Sequential,
									  .m_network = {.m_protocol = cam::Protocol::Loopback, .m_namespace = "watch-move"},
									  .m_endpoint = {.m_name = p_name},
									  .m_accepted_agent_types = std::vector<std::string>{},
									  .m_run_setup_separately = false};
	};
	cam::Environment l_here(l_network("here"));
	cam::Environment l_there(l_network("there"));  // accepts no agent
	REQUIRE(l_here.connect());
	REQUIRE(l_there.connect());
	l_here.register_agent_type<Actor>("Actor");
	const auto l_traveler = actor(
		"traveler", [](Actor& p_actor) { p_actor.listen(); },
		[l_target = l_there.id()](Actor& p_actor) {
			if (p_actor.turn() == 1) {
				(void) p_actor.move(l_target);
			}
		});
	const auto l_show = [](Actor& p_actor) { p_actor.show(Card{0}); };
	l_here.add(l_traveler);
	l_here.add(actor("stays", l_show, [](Actor& p_actor) {
		if (p_actor.turn() == 3) {
			p_actor.show(Card{3});
		}
	}));
	l_here.add(actor("leaves", l_show, [](Actor& p_actor) {
		if (p_actor.turn() == 2) {
			p_actor.stop();
		}
	}));
	l_there.start();
	for (int i = 0; i < 8; i++) {
		l_here.start();
	}
	CHECK(l_traveler->is_in_transit());
	CHECK(l_traveler->m_heard == Heard{"1: stays 0", "1: leaves 0"});
	l_there.start();  // refuses it
	l_here.start();
	CHECK(l_traveler->m_failures == 1);
	CHECK(l_traveler->m_heard == Heard{"1: stays 0", "1: leaves 0", "8: leaves gone", "8: stays 3"});
	l_here.start();
	CHECK(l_traveler->m_heard.size() == 4);
	REQUIRE(l_here.disconnect());
	REQUIRE(l_there.disconnect());
}

TEST_CASE("an agent taken out by the program and put back hears again of what is shown") {
	for (const Mode l_mode: s_modes) {
		CAPTURE(static_cast<int>(l_mode));
		cam::Environment l_environment(turns(4, l_mode));
		const auto l_show = [](Actor& p_actor) { p_actor.show(Card{5}); };
		const auto l_leaves = l_environment.add(actor("leaves", l_show));
		l_environment.add(actor("stays", l_show));
		const auto l_listener = listener("listener");
		l_environment.add(l_listener);
		l_environment.start();
		l_listener->m_heard.clear();
		l_environment.remove(l_listener->id());
		l_environment.remove(l_leaves);
		l_environment.start();
		CHECK(l_listener->m_heard.empty());
		l_environment.add(l_listener);
		l_environment.start();
		CAPTURE(l_listener->m_heard);
		CHECK_FALSE(l_listener->m_heard.empty());
		CHECK(std::ranges::all_of(l_listener->m_heard,
								  [](const std::string& p_line) { return p_line.ends_with(": stays 5"); }));
	}
}

namespace {

	using Board = cam::Grid<Card>;

	struct Totals {
		std::atomic<int> m_checked{0};
		std::atomic<int> m_wrong{0};
		std::atomic<int> m_gone{0};
	};

	// Draws of its own: the same whatever the mode
	struct Draws {
		unsigned m_state;
		unsigned next(const unsigned p_max) {
			m_state = m_state * 1664525U + 1013904223U;
			return (m_state >> 8U) % p_max;
		}
	};

	// Shows, stops, gives birth, watches and unwatches at random. What it was told is what it sees: all of it, and what
	// one other shows
	template<typename Base> struct Living final : Base {
		Living(const std::string& p_name, Totals& p_totals, const unsigned p_seed, const unsigned p_choices) :
				Base(p_name),
				m_totals(p_totals),
				m_draws{p_seed},
				m_choices(p_choices),
				m_watches(m_draws.next(2) == 0) {}

		void setup() override {
			if (m_draws.next(2) == 0) {
				this->show(Card{number()});
			}
			if (m_watches) {
				listen();
			}
		}

		void listen() {
			m_known.clear();
			m_one.reset();
			this->template watch<Card>([this](const cam::Change<Card>& p_card) {
				if (p_card.m_view) {
					m_known[p_card.m_id] = p_card.m_view->m_number;
				} else {
					m_known.erase(p_card.m_id);
					m_totals.m_gone++;
				}
			});
			const auto l_others = this->all_agents();
			m_friend = l_others[m_draws.next(static_cast<unsigned>(l_others.size()))];
			this->template watch<Card>(m_friend, [this](const cam::Change<Card>& p_card) {
				m_one = p_card.m_view ? std::optional<int>(p_card.m_view->m_number) : std::nullopt;
			});
		}

		void default_action() override {
			if (m_watches && m_is_told) {
				std::map<cam::AgentId, int> l_seen;
				for (const auto& l_card: cam::Agent::look<Card>()) {
					l_seen[l_card.m_id] = l_card.m_view.m_number;
				}
				const auto l_friend = l_seen.find(m_friend);
				const bool l_is_one_right =
					l_friend == l_seen.end() ? !m_one : m_one == std::optional<int>(l_friend->second);
				m_totals.m_checked++;
				m_totals.m_wrong += l_seen == m_known && l_is_one_right ? 0 : 1;
				if (m_draws.next(30) == 0) {
					this->template unwatch<Card>();
					listen();
					m_is_told = false;
					return;
				}
			}
			m_is_told = true;
			const unsigned l_act = m_draws.next(m_choices);
			if (l_act == 5) {
				this->stop();
			} else if (l_act == 6) {
				this->environment()->template add<Living>("child", m_totals, m_draws.next(100000), m_choices);
			} else if (l_act < 5 || l_act > 20) {
				this->show(Card{number()});
				if (l_act == 0) {
					this->show(Card{number()});
				}
			}
		}

		int number() { return static_cast<int>(m_draws.next(1000)); }

	private:
		Totals& m_totals;
		Draws m_draws;
		unsigned m_choices;
		bool m_watches;
		bool m_is_told = false;
		std::map<cam::AgentId, int> m_known;
		cam::AgentId m_friend;
		std::optional<int> m_one;
	};

	template<typename Base> void compare_with_look() {
		for (const Mode l_mode: s_modes) {
			for (const unsigned l_choices: {7U, 20U, 60U}) {  // the views change often, seldom, very often
				Totals l_totals;
				for (unsigned l_seed = 1; l_seed <= 4; l_seed++) {
					CAPTURE(static_cast<int>(l_mode));
					CAPTURE(l_choices);
					CAPTURE(l_seed);
					cam::EnvironmentConfig l_config = turns(30, l_mode);
					l_config.m_run_setup_separately = l_seed % 2 == 0;
					l_config.m_seed = l_seed;
					cam::Environment l_environment(l_config);
					Board* l_board = nullptr;
					if constexpr (!std::is_same_v<Base, cam::Agent>) {
						l_board = &l_environment.create_space<Board>(8, 8);
					}
					for (unsigned i = 0; i < 40; i++) {
						const unsigned l_seed_of_one = l_seed * 1000 + i;
						if constexpr (std::is_same_v<Base, cam::Agent>) {
							l_environment.add<Living<Base>>("agent", l_totals, l_seed_of_one, l_choices);
						} else {
							const cam::Cell l_cell{static_cast<int>(i % 8), static_cast<int>(i / 8)};
							l_board->template add<Living<Base>>(l_cell, "agent", l_totals, l_seed_of_one, l_choices);
						}
					}
					l_environment.start();
					l_environment.start();  // a second simulation goes on from the first
					REQUIRE(l_totals.m_wrong == 0);
				}
				CHECK(l_totals.m_checked > 500);
				CHECK(l_totals.m_gone > 100);
			}
		}
	}

}  // namespace

TEST_CASE("at random, what an agent was told is what it sees") {
	compare_with_look<cam::Agent>();
}

TEST_CASE("at random, the same for the agents of a grid") {
	compare_with_look<cam::Situated<Board>>();
}
