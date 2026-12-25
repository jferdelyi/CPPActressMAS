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
// The stopwatch covers start(). Options: --agents N (1 000 by default), --turns T (20 by default, the setup turn
// included), --sequential, --random. Prints what the agents counted, which the smoke tests check.

#include <atomic>
#include <cmath>
#include <iomanip>
#include <utility>

#include "common.hpp"

namespace {

	// What the agents counted, added when each one is destroyed
	std::atomic<long long> s_count{0};

	class Counter : public cam::Agent {
	public:
		explicit Counter(const std::string& p_name, const bool p_using_observables = false) :
				Agent(p_name, p_using_observables) {}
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

	// Counts its neighbours on a grid, then shows its turn.
	class Neighbour final : public Counter {
	private:
		int m_x;
		int m_y;
		int m_turn = 0;

	public:
		Neighbour(const std::string& p_name, const int p_x, const int p_y) :
				Counter(p_name, true),
				m_x(p_x),
				m_y(p_y) {}
		void setup() override {
			(*m_observables)["X"] = m_x;
			(*m_observables)["Y"] = m_y;
		}
		[[nodiscard]] bool perception_filter(const cam::ObservablesPointer& p_observed) const override {
			return std::abs(p_observed->at("X").get<int>() - m_x) <= 1 &&
				   std::abs(p_observed->at("Y").get<int>() - m_y) <= 1;
		}
		void see(const std::vector<cam::ObservablesPointer>& p_observable_agents) override {
			m_count += static_cast<long long>(p_observable_agents.size());
		}
		void default_action() override { (*m_observables)["Turn"] = ++m_turn; }
	};

	// Asks for a random agent at each action.
	class Drawer final : public Counter {
	public:
		explicit Drawer(const std::string& p_name) : Counter(p_name) {}
		void default_action() override { m_count += get_environment()->random_agent().has_value() ? 1 : 0; }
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
				send(get_environment()->add<Reader>("child" + std::to_string(m_children)), "hello");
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

	// Adds the agents of a work; false if its name is unknown
	bool add_agents(cam::Environment& p_environment, const std::string& p_work, const bench::Options& p_options) {
		const int l_agents = p_options.m_agents;
		const int l_side = static_cast<int>(std::ceil(std::sqrt(l_agents)));
		if (p_work == "births") {
			p_environment.add<Mother>("mother", l_agents);
			return true;
		}
		for (int i = 0; i < l_agents; i++) {
			const std::string l_name = "a" + std::to_string(i);
			if (p_work == "light") {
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
	const auto l_mode = l_options.m_sequential ? cam::EnvironmentMasMode::Sequential
						: l_options.m_random   ? cam::EnvironmentMasMode::SequentialRandom
											   : cam::EnvironmentMasMode::Parallel;
	long long l_elapsed_us = 0;
	{
		cam::Environment l_environment({.m_turns = l_options.m_turns, .m_mode = l_mode, .m_seed = 1});
		if (!add_agents(l_environment, l_work, l_options)) {
			std::cerr << "usage: " << argv[0] << " light|uneven|perception|random|births|broadcast [options]\n";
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
