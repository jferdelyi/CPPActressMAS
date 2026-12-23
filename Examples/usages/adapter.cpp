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

// A bridge to a bus of one's own (Adapter.h), attached to an environment or to a client: each passage is quoted by the
// reference. The buses of the library (MQTT, REST) are shown by the example 11-adapter.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

namespace {

	using namespace std::chrono_literals;

	// The bus of this file: lines of text, as a serial line would carry them
	class Line {
		private:
			mutable std::mutex m_mutex;
			std::vector<std::string> m_written;

		public:
			void write(const std::string& p_line) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_written.push_back(p_line);
			}

			[[nodiscard]] std::vector<std::string> written() const {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				return m_written;
			}
	};

	//! [adapter]
	// Joins the agents to a line of text: what is sent to "line" is written on it, what is typed on it goes to an agent
	class LineAdapter final : public cam::Adapter {
		private:
			std::string m_name = "line";
			Line& m_line;
			std::atomic<cam::AdapterContext*> m_context{nullptr};

		public:
			explicit LineAdapter(Line& p_line) : m_line(p_line) {}

			// The agents write to it by this name
			[[nodiscard]] const std::string& name() const override { return m_name; }

			// Attached: connect to the bus here, and keep the context to talk to the agents
			cam::transport::Result<void> open(cam::AdapterContext& p_context) override {
				m_context = &p_context;
				m_line.write("open as " + p_context.name());
				return {};  // an error here, and the adapter is not attached
			}

			// Detached, or the environment ends: the context is not used any more
			void close() override {
				m_context = nullptr;
				m_line.write("closed");
			}

			// An agent wrote to it: on the thread of the environment, so without waiting
			void receive(const cam::MessagePointer& p_message) override { m_line.write(p_message->to_string()); }
			//! [adapter]

			//! [context]
			// Typed on the line, from any thread: "tell <agent> <text>" sends, "ask <agent> <text>" waits for the reply
			void typed(const std::string& p_verb, const std::string& p_agent, const std::string& p_text) {
				cam::AdapterContext* const l_context = m_context;
				if (!l_context) {
					return;
				}
				if (p_verb == "tell") {
					if (const auto l_sent = l_context->send_by_name(p_agent, p_text); !l_sent) {
						m_line.write("nobody: " + p_agent);
					}
				} else {
					const auto l_reply = l_context->ask_by_name(p_agent, p_text, 5s).get();
					m_line.write(l_reply ? l_reply.value()->as_text() : l_reply.error().m_message);
				}
			}
			//! [context]

			//! [context_id]
			// The same, to an agent known by its id
			std::string ask(const cam::AgentId& p_agent, const std::string& p_text) {
				cam::AdapterContext& l_context = *m_context;
				(void) l_context.send(p_agent, "a question comes from " + l_context.id().str());
				const auto l_reply = l_context.ask(p_agent, p_text, 5s).get();
				return l_reply ? l_reply.value()->as_text() : l_reply.error().m_message;
			}
			//! [context_id]
	};

	// Answers "time?", and writes on the line what it is told
	class Clerk final : public cam::Agent {
		public:
			explicit Clerk(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				if (p_message->as_text() == "time?") {
					send(p_message->get_sender(), "noon");
				} else {
					send_by_name("line", "noted: " + p_message->as_text().substr(0, 10));
				}
			}
	};

	bool wait_until(const std::function<bool()>& p_condition) {
		const auto l_until = std::chrono::steady_clock::now() + 10s;
		while (!p_condition()) {
			if (std::chrono::steady_clock::now() > l_until) {
				return false;
			}
			std::this_thread::sleep_for(2ms);
		}
		return true;
	}

} // namespace

TEST_CASE("an adapter joins a bus to the agents of an environment") {
	Line l_line;
	const auto l_adapter = std::make_shared<LineAdapter>(l_line);
	cam::Environment l_environment({.m_stop_if_empty = false});
	const cam::AgentId l_clerk = l_environment.add<Clerk>("clerk");
	REQUIRE(l_environment.attach(l_adapter));
	std::thread l_simulation(&cam::Environment::start, &l_environment);

	l_adapter->typed("ask", "clerk", "time?");
	l_adapter->typed("tell", "clerk", "closed today");
	CHECK(wait_until([&] { return l_line.written().size() == 3; }));
	l_adapter->typed("tell", "nobody", "hello");
	CHECK(l_adapter->ask(l_clerk, "time?") == "noon");
	CHECK(wait_until([&] { return l_line.written().size() == 5; }));

	l_environment.stop();
	l_simulation.join();
	REQUIRE(l_environment.detach("line"));
	CHECK(l_line.written() == std::vector<std::string>{"open as line", "noon", "noted: closed tod", "nobody: nobody",
													   "noted: a question", "closed"});
}

TEST_CASE("a program without agents asks those of another, and lends them its bus") {
	const cam::NetworkConfig l_network = {.m_namespace = "usages-client"};
	cam::Environment l_environment({.m_network = l_network, .m_stop_if_empty = false});
	const cam::AgentId l_clerk = l_environment.add<Clerk>("clerk");
	std::thread l_simulation(&cam::Environment::start, &l_environment);

	Line l_line;
	{
		cam::Client l_client(l_network);
		REQUIRE(wait_until([&] { return l_client.ask(l_clerk, std::string("time?"), 5s).get().has_value(); }));
		//! [client]
		const cam::transport::SendOptions l_everywhere = {.m_scope = cam::transport::Scope::Network};
		const auto l_by_name = l_client.ask_by_name("clerk", std::string("time?"), 5s, l_everywhere).get();
		CHECK(l_by_name.value()->as_text() == "noon");

		const auto l_by_id = l_client.ask(l_clerk, std::string("time?"), 5s).get();  // the id came in a message, say
		CHECK(l_by_id.value()->as_text() == "noon");
		//! [client]
		//! [client_adapter]
		// A gateway: a bus joined to the agents of the namespace, in a program that hosts none
		REQUIRE(l_client.attach(std::make_shared<LineAdapter>(l_line)));
		REQUIRE(l_client.detach("line"));
		//! [client_adapter]
		//! [client_id]
		CHECK(l_client.get_id() != l_environment.get_id());  // its own in the namespace, for a log
		//! [client_id]
	}
	l_environment.stop();
	l_simulation.join();
	CHECK(l_line.written() == std::vector<std::string>{"open as line", "closed"});
}
