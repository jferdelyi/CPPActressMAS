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

// One kind of work per run, for the parts of a turn that the other benchmarks hardly show. The first argument names it:
//   light       agents that do eight additions
//   uneven      the same, but one agent in a hundred is a thousand times slower, the slow ones added side by side
//   perception  agents on a grid that look for their neighbours among all the others
//   random      agents that ask for a random agent
//   births      one agent that adds all the others in one turn, and writes to each at once
//   broadcast   one agent that writes a text of 2 000 characters to all the others
//   many        agents that each write to the ten next ones
//   item        agents by pairs that send each other a structure
//   shared      agents that read a value of the environment
//   stop        agents that stop one after the other
//   filter      agents that look for the others by a part of their name
//   look:P:W    agents that show a new value one turn out of P, and W more for a hundred of them, that look at all of them
//   watch:P:W   the same, those W agents being told of the changes instead
// The stopwatch covers start(). Options: --agents N (1 000 by default), --turns T (20 by default, the setup turn
// included), --sequential, --random. Prints what the agents counted, which the smoke tests check.

#include <atomic>
#include <cmath>
#include <iomanip>
#include <string>
#include <utility>
#include <vector>

#include "common.hpp"

namespace {

	// What the agents counted, added when each one is destroyed
	std::atomic<long long> s_count{0};

	class Counter : public cam::Agent {
	public:
		explicit Counter(const std::string& p_name) : Agent(p_name) {}
		~Counter() override { s_count.fetch_add(m_count, std::memory_order_relaxed); }

	protected:
		long long m_count = 0;
	};

	// Adds numbers at each action.
	class Adder final : public Counter {
	private:
		int m_additions;
		unsigned long long m_sum = 1;

	public:
		Adder(const std::string& p_name, const int p_additions) : Counter(p_name), m_additions(p_additions) {}
		void default_action() override {
			for (int i = 0; i < m_additions; i++) {
				m_sum += m_sum ^ static_cast<unsigned long long>(i);
			}
			m_count++;
		}
	};

	// What a neighbour shows
	struct Place {
		int m_x;
		int m_y;
		int m_turn;
	};

	// Counts its neighbours on a grid, then shows its turn.
	class Neighbour final : public Counter {
	private:
		int m_x;
		int m_y;
		int m_turn = 0;

	public:
		Neighbour(const std::string& p_name, const int p_x, const int p_y) : Counter(p_name), m_x(p_x), m_y(p_y) {}
		void setup() override { show(Place{m_x, m_y, 0}); }
		void default_action() override {
			for (const auto& l_seen: look<Place>()) {
				m_count += std::abs(l_seen.m_view.m_x - m_x) <= 1 && std::abs(l_seen.m_view.m_y - m_y) <= 1 ? 1 : 0;
			}
			show(Place{m_x, m_y, ++m_turn});
		}
	};

	// What some show and others follow
	struct Level {
		int m_turn;
	};

	// Shows a new level one turn out of some.
	class Shower final : public Counter {
	private:
		int m_rank;
		int m_period;

	public:
		Shower(const std::string& p_name, const int p_rank, const int p_period) :
				Counter(p_name),
				m_rank(p_rank),
				m_period(p_period) {}
		void setup() override { show(Level{-1}); }
		void default_action() override {
			if ((turn() + m_rank) % m_period == 0) {
				show(Level{turn()});
			}
		}
	};

	// Counts the levels of the turn before, among all those it looks at or among those it is told of.
	class Watcher final : public Counter {
	private:
		bool m_is_told;

	public:
		Watcher(const std::string& p_name, const bool p_is_told) : Counter(p_name), m_is_told(p_is_told) {}
		void setup() override {
			if (m_is_told) {
				watch<Level>([this](const cam::Change<Level>& p_level) {
					m_count += p_level.m_view->m_turn == turn() - 1 ? 1 : 0;
				});
			}
		}
		void default_action() override {
			if (!m_is_told) {
				for (const auto& l_seen: look<Level>()) {
					m_count += l_seen.m_view.m_turn == turn() - 1 ? 1 : 0;
				}
			}
		}
	};

	// Asks for a random agent at each action.
	class Drawer final : public Counter {
	public:
		explicit Drawer(const std::string& p_name) : Counter(p_name) {}
		void default_action() override { m_count += environment()->random_agent().has_value() ? 1 : 0; }
	};

	// Counts its messages.
	class Reader final : public Counter {
	public:
		explicit Reader(const std::string& p_name) : Counter(p_name) {}
		void action(const cam::MessagePointer& p_message) override { m_count += p_message->as_text().empty() ? 0 : 1; }
	};

	// Adds the other agents at its first action, and writes to each one.
	class Mother final : public Counter {
	private:
		int m_children;

	public:
		Mother(const std::string& p_name, const int p_children) : Counter(p_name), m_children(p_children) {}
		void default_action() override {
			for (; m_children > 0; m_children--) {
				send(environment()->add<Reader>("child" + std::to_string(m_children)), "hello");
			}
		}
	};

	// Writes a long text to the others at each action but the last, so that every text is read.
	class Speaker final : public Counter {
	private:
		std::string m_text = std::string(2000, 'x');
		int m_texts;

	public:
		Speaker(const std::string& p_name, const int p_texts) : Counter(p_name), m_texts(p_texts) {}
		void default_action() override {
			if (m_texts-- > 0) {
				broadcast(m_text);
			}
		}
	};

	// Writes to the ten next agents at each action but the last, so that every text is read.
	class Lister final : public Counter {
	private:
		const std::vector<cam::AgentId>& m_ids;
		std::vector<cam::AgentId> m_receivers{};
		int m_rank;
		int m_texts;

		// Writes once more, if it still has to
		void write() {
			if (m_texts-- > 0) {
				send(m_receivers, std::string("hello"));
			}
		}

	public:
		Lister(const std::string& p_name, const std::vector<cam::AgentId>& p_ids, const int p_rank, const int p_texts) :
				Counter(p_name),
				m_ids(p_ids),
				m_rank(p_rank),
				m_texts(p_texts) {}
		void setup() override {
			for (int i = 1; i <= 10; i++) {
				m_receivers.push_back(m_ids[static_cast<std::size_t>(m_rank + i) % m_ids.size()]);
			}
		}
		void default_action() override { write(); }
		void action(const cam::MessagePointer& p_message) override {
			m_count += static_cast<long long>(p_message->as_text().size());
			write();
		}
	};

	// What the agents of a pair send each other
	struct Item {
		int m_number = 0;
		std::string m_name;
	};
	void to_json(nlohmann::json& p_json, const Item& p_item) {
		p_json["number"] = p_item.m_number;
		p_json["name"] = p_item.m_name;
	}
	void from_json(const nlohmann::json& p_json, Item& p_item) {
		p_json.at("number").get_to(p_item.m_number);
		p_json.at("name").get_to(p_item.m_name);
	}

	// Sends an item to the other agent of its pair at each action but the last.
	class Giver final : public Counter {
	private:
		const std::vector<cam::AgentId>& m_ids;
		std::size_t m_other;
		int m_items;

		// Gives once more, if it still has to
		void give() {
			if (m_items-- > 0 && m_other < m_ids.size()) {
				send(m_ids[m_other], nlohmann::json(Item{1, "item"}));
			}
		}

	public:
		Giver(const std::string& p_name, const std::vector<cam::AgentId>& p_ids, const int p_rank, const int p_items) :
				Counter(p_name),
				m_ids(p_ids),
				m_other(static_cast<std::size_t>(p_rank ^ 1)),
				m_items(p_items) {}
		void default_action() override { give(); }
		void action(const cam::MessagePointer& p_message) override {
			m_count += p_message->as_json().get<Item>().m_number;
			give();
		}
	};

	// What the environment shares
	struct Step {
		int m_step;
	};

	// Reads the shared value at each action.
	class Knower final : public Counter {
	public:
		explicit Knower(const std::string& p_name) : Counter(p_name) {}
		void default_action() override { m_count += shared<Step>().m_step; }
	};

	// Stops after some turns.
	class Mortal final : public Counter {
	private:
		int m_turns;

	public:
		Mortal(const std::string& p_name, const int p_turns) : Counter(p_name), m_turns(p_turns) {}
		void default_action() override {
			m_count++;
			if (--m_turns <= 0) {
				stop();
			}
		}
	};

	// Looks at each action for the agents whose name holds "a1".
	class Finder final : public Counter {
	public:
		explicit Finder(const std::string& p_name) : Counter(p_name) {}
		void default_action() override { m_count += static_cast<long long>(agents_by_fragment("a1").size()); }
	};

	// The ids of the agents, in the order of their addition
	std::vector<cam::AgentId> s_ids;

	// Adds the agents of a work; false if its name is unknown
	bool add_agents(cam::Environment& p_environment, const std::string& p_work, const bench::Options& p_options) {
		const int l_agents = p_options.m_agents;
		const int l_side = static_cast<int>(std::ceil(std::sqrt(l_agents)));
		if (p_work == "births") {
			p_environment.add<Mother>("mother", l_agents);
			return true;
		}
		if (p_work == "shared") {
			p_environment.share(Step{1});
		}
		for (int i = 0; i < l_agents; i++) {
			const std::string l_name = "a" + std::to_string(i);
			if (p_work.starts_with("look:") || p_work.starts_with("watch:")) {
				const std::size_t l_period = p_work.find(':') + 1;
				if (i % 100 < std::stoi(p_work.substr(p_work.find(':', l_period) + 1))) {
					p_environment.add<Watcher>("w" + l_name, p_work.starts_with("watch:"));
				}
				p_environment.add<Shower>(l_name, i, std::stoi(p_work.substr(l_period)));
			} else if (p_work == "light") {
				p_environment.add<Adder>(l_name, 8);
			} else if (p_work == "uneven") {
				p_environment.add<Adder>(l_name, i < l_agents / 100 ? 100000 : 100);
			} else if (p_work == "perception") {
				p_environment.add<Neighbour>(l_name, i % l_side, i / l_side);
			} else if (p_work == "random") {
				p_environment.add<Drawer>(l_name);
			} else if (p_work == "broadcast" && i == 0) {
				p_environment.add<Speaker>(l_name, p_options.m_turns - 2);
			} else if (p_work == "broadcast") {
				p_environment.add<Reader>(l_name);
			} else if (p_work == "many") {
				s_ids.push_back(p_environment.add<Lister>(l_name, s_ids, i, p_options.m_turns - 2));
			} else if (p_work == "item") {
				s_ids.push_back(p_environment.add<Giver>(l_name, s_ids, i, p_options.m_turns - 2));
			} else if (p_work == "shared") {
				p_environment.add<Knower>(l_name);
			} else if (p_work == "stop") {
				p_environment.add<Mortal>(l_name, 1 + i % p_options.m_turns);
			} else if (p_work == "filter") {
				p_environment.add<Finder>(l_name);
			} else {
				return false;
			}
		}
		return true;
	}

}  // namespace

int main(int argc, char** argv) {
	const std::string l_work = argc > 1 ? argv[1] : "";
	bench::Options l_options = bench::parse(argc - (argc > 1 ? 1 : 0), argv + (argc > 1 ? 1 : 0), 1000);
	// The default of --turns is the one of PingPong: 20 here unless it is given
	bool l_has_turns = false;
	for (int i = 2; i < argc; i++) {
		l_has_turns = l_has_turns || std::strcmp(argv[i], "--turns") == 0;
	}
	if (!l_has_turns) {
		l_options.m_turns = 20;
	}
	const auto l_mode = l_options.m_sequential ? cam::Mode::Sequential
						: l_options.m_random   ? cam::Mode::SequentialRandom
											   : cam::Mode::Parallel;
	long long l_elapsed_us = 0;
	{
		cam::Environment l_environment({.m_turns = l_options.m_turns, .m_mode = l_mode, .m_seed = 1});
		if (!add_agents(l_environment, l_work, l_options)) {
			std::cerr
				<< "usage: " << argv[0]
				<< " light|uneven|perception|random|births|broadcast|many|item|shared|stop|filter|look:P:W|watch:P:W [options]\n";
			return 2;
		}
		const bench::Stopwatch l_stopwatch;
		l_environment.start();
		l_elapsed_us = l_stopwatch.elapsed_us();
	}
	std::cout << s_count.load() << " counted\n"
			  << std::fixed << std::setprecision(3) << static_cast<double>(l_elapsed_us) / 1000.0 << " ms\n";
	return 0;
}
