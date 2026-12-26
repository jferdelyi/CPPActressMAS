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

#include <atomic>
#include <cassert>
#include <concepts>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <CPPActressMAS/Look.h>
#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/Random.h>
#include <CPPActressMAS/detail/AgentHost.h>
#include <CPPActressMAS/detail/KeptApart.h>
#include <CPPActressMAS/detail/MPSCQueue.hpp>
#include <CPPActressMAS/detail/SharedValue.h>
#include <CPPActressMAS/transport/Types.h>

/**
 * CPPActressMAS
 **/
namespace cam {
	class Environment;

	class TurnPool;

	class AgentCollection;

	class Admin;

	class Agent;

	/**
	 * An agent that stands in a space, such as a grid (Grid.h).
	 **/
	template<typename Space> class Situated;

	/**
	 * A class of agents: what add<T>() and register_agent_type<T>() take.
	 **/
	template<typename T>
	concept ConceptAgent = std::is_base_of_v<Agent, T>;

	/**
	 * The base class for an agent that runs on a turn-based manner in its
	 * environment. You must create your own agent classes derived from this abstract class.
	 **/
	class Agent {
		friend Environment;
		friend AgentCollection;
		friend TurnPool;
		friend Admin;
		template<typename Space> friend class Situated;
		/**
		 * It puts the agents that show something in the order of their addition.
		 **/
		template<typename View> friend class detail::Table;

	private:
		/**
		 * The environment where the agent is.
		 **/
		Environment* m_environment;

		/**
		 * What the agent asks of its environment.
		 **/
		AgentHost* m_host;

		/**
		 * What the agents of its environment have in common (null before it is in one).
		 **/
		detail::Commons* m_commons = nullptr;

		/**
		 * What the agent waits for: its questions and its delays (Agent.cpp).
		 **/
		struct Waits;

		/**
		 * The same, null until its first ask() or after().
		 **/
		std::unique_ptr<Waits> m_waits;

		/**
		 * True if setup.
		 **/
		bool m_is_setup;

		/**
		 * Bit of m_state: the agent is stopped or removed.
		 **/
		static constexpr std::uint8_t DEAD = 1;

		/**
		 * Bit of m_state: the agent is in the collection of its environment.
		 **/
		static constexpr std::uint8_t INSERTED = 2;

		/**
		 * DEAD and INSERTED, changed by one atomic operation each (any thread may stop the agent while the simulation
		 * thread inserts it): of a stop and an insertion that race, exactly one sees the other, so the collection counts a
		 * stopped agent once, and only while it holds it.
		 **/
		std::atomic<std::uint8_t> m_state;

		/**
		 * True while a migration of this agent is in progress: the agent does not run, its messages wait.
		 **/
		bool m_in_transit;

		/**
		 * True while the others may see it: from its addition to an environment until it leaves.
		 **/
		bool m_is_enrolled = false;

		/**
		 * The order of an agent not inserted yet.
		 **/
		static constexpr std::uint64_t NOT_INSERTED = static_cast<std::uint64_t>(-1);

		/**
		 * What seldom changes of an agent.
		 **/
		struct Identity {
			/**
			 * Its rank among the agents ever inserted in its environment; the last one while it is not inserted.
			 **/
			std::uint64_t m_order = NOT_INSERTED;

			/**
			 * Name of the agent; the messages it sends keep a copy, which outlives the agent.
			 **/
			std::string m_name;

			/**
			 * Unique ID: 15 base62 characters (see generate_agent_id), never allocated when copied.
			 **/
			AgentId m_id;
		};

		/**
		 * Messages arrived, and the identity between the two ends of the queue: it keeps them apart, and the agent small.
		 **/
		MPSCQueue<MessagePointer, Identity> m_messages;

		/**
		 * What the agent shows, the last type first; the others read the list while it grows.
		 **/
		std::atomic<detail::ShownView*> m_shown{nullptr};

	public:
		/**
		 * The replies to a question (ask), in the order of their arrival.
		 **/
		using Replies = std::vector<MessagePointer>;

		/**
		 * Create a new agent.
		 * @param p_name Name of the new agent
		 * @snippet 01-hello/main.cpp agent
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		explicit Agent(std::string p_name);

		/**
		 * Closes its questions, and shows nothing more.
		 **/
		virtual ~Agent();

		/**
		 * Return id.
		 * @return Id of the agent
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] const AgentId& get_id() const { return m_messages.m_between.m_id; }

		/**
		 * Return name.
		 * @return Name of the agent
		 * @snippet 01-hello/main.cpp agent
		 **/
		[[nodiscard]] const std::string& get_name() const { return m_messages.m_between.m_name; }

		/**
		 * True once setup() has run.
		 * @return True if the setup is done
		 * @snippet usages/agent.cpp state
		 **/
		[[nodiscard]] bool is_setup() const { return m_is_setup; }

		/**
		 * True if is dead.
		 * @return True if is dead
		 * @snippet usages/agent.cpp state
		 **/
		[[nodiscard]] bool is_dead() const { return (m_state.load(std::memory_order_relaxed) & DEAD) != 0; }

		/**
		 * True while a migration of this agent is in progress.
		 * @return True if in transit
		 * @snippet usages/agent.cpp state
		 **/
		[[nodiscard]] bool is_in_transit() const { return m_in_transit; }

		/**
		 * Stops the execution of the agent and removes it from the environment.
		 * Use the Stop method instead of Environment.Remove when the decision to be stopped belongs to the agent itself.
		 * The agent is no longer counted, found by name nor sent to; it finishes its current turn and is
		 * destroyed at the turn boundary. Stopping twice does nothing.
		 * @snippet 01-hello/main.cpp agent
		 **/
		void stop();

		/**
		 * Send a new message by ID. A local receiver is served directly; a receiver hosted by
		 * another environment is reached through the transport at the end of the turn. The
		 * content stays typed locally (text, JSON value or bytes) and is encoded once on the wire.
		 * @param p_receiver_id The id of the receiver
		 * @param p_message The message (bytes)
		 * @param p_length The message size
		 * @param p_options Send options (encoding tag of the bytes, priority)
		 * @return Success, or UnknownDestination
		 * @snippet 02-messages/main.cpp reply
		 * @snippet 12-contract-net/main.cpp contractor
		 **/
		transport::Result<void> send(const AgentId& p_receiver_id, const uint8_t* p_message = nullptr,
									 const size_t& p_length = 0, const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a JSON value by ID, as the bytes overload does.
		 * @param p_receiver_id The id of the receiver
		 * @param p_message The value
		 * @param p_options Send options
		 * @return Success, or UnknownDestination
		 **/
		transport::Result<void> send(const AgentId& p_receiver_id, json p_message,
									 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text by ID, as the bytes overload does.
		 * @param p_receiver_id The id of the receiver
		 * @param p_text The text
		 * @param p_options Send options
		 * @return Success, or UnknownDestination
		 **/
		transport::Result<void> send(const AgentId& p_receiver_id, std::string p_text,
									 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text by ID, as the bytes overload does.
		 * @param p_receiver_id The id of the receiver
		 * @param p_text The text
		 * @param p_options Send options
		 * @return Success, or UnknownDestination
		 **/
		transport::Result<void> send(const AgentId& p_receiver_id, const char* p_text,
									 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a shared text by ID, as the bytes overload does. The overloads for Text are templates: a braced JSON list
		 * never takes them.
		 * @param p_receiver_id The id of the receiver
		 * @param p_text The text, shared by every message that carries it
		 * @param p_options Send options
		 * @return Success, or UnknownDestination
		 **/
		template<std::same_as<Text> T>
		transport::Result<void> send(const AgentId& p_receiver_id, const T& p_text,
									 const transport::SendOptions& p_options = {}) const {
			return send_text(p_receiver_id, p_text, p_options);
		}

		/**
		 * Send a new message by name: local agents, and with the network scope every connected environment.
		 * @param p_receiver_name The name of the receiver
		 * @param p_message The message (bytes)
		 * @param p_length The message size
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options (scope, encoding, priority)
		 * @return Success, or NotConnected when the network scope is asked offline
		 * @snippet 02-messages/main.cpp send
		 **/
		transport::Result<void> send_by_name(const std::string& p_receiver_name, const uint8_t* p_message = nullptr,
											 const size_t& p_length = 0, bool p_first_only = true,
											 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a JSON value by name, as the bytes overload does.
		 * @param p_receiver_name The name of the receiver
		 * @param p_message The value
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_name(const std::string& p_receiver_name, json p_message,
											 bool p_first_only = true,
											 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text by name, as the bytes overload does.
		 * @param p_receiver_name The name of the receiver
		 * @param p_text The text
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_name(const std::string& p_receiver_name, std::string p_text,
											 bool p_first_only = true,
											 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a shared text by name, as the bytes overload does.
		 * @param p_receiver_name The name of the receiver
		 * @param p_text The text, shared by every message that carries it
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		template<std::same_as<Text> T>
		transport::Result<void> send_by_name(const std::string& p_receiver_name, const T& p_text,
											 const bool p_first_only = true,
											 const transport::SendOptions& p_options = {}) const {
			return send_text_by_name(p_receiver_name, p_text, false, p_first_only, p_options);
		}

		/**
		 * Send a text by name, as the bytes overload does.
		 * @param p_receiver_name The name of the receiver
		 * @param p_text The text
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_name(const std::string& p_receiver_name, const char* p_text,
											 bool p_first_only = true,
											 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a new message by fragment name: local agents, and with the network scope every connected environment.
		 * @param p_fragment_name The fragment of the receivers
		 * @param p_message The message (bytes)
		 * @param p_length The message size
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options (scope, encoding, priority)
		 * @return Success, or NotConnected when the network scope is asked offline
		 * @snippet 03-broadcast/main.cpp broadcast
		 **/
		transport::Result<void> send_by_fragment_name(const std::string& p_fragment_name,
													  const uint8_t* p_message = nullptr, const size_t& p_length = 0,
													  bool p_first_only = true,
													  const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a JSON value by fragment name, as the bytes overload does.
		 * @param p_fragment_name The fragment of the receivers
		 * @param p_message The value
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_fragment_name(const std::string& p_fragment_name, json p_message,
													  bool p_first_only = true,
													  const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text by fragment name, as the bytes overload does.
		 * @param p_fragment_name The fragment of the receivers
		 * @param p_text The text
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_fragment_name(const std::string& p_fragment_name, std::string p_text,
													  bool p_first_only = true,
													  const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text by fragment name, as the bytes overload does.
		 * @param p_fragment_name The fragment of the receivers
		 * @param p_text The text
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_fragment_name(const std::string& p_fragment_name, const char* p_text,
													  bool p_first_only = true,
													  const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a shared text by fragment name, as the bytes overload does.
		 * @param p_fragment_name The fragment of the receivers
		 * @param p_text The text, shared by every message that carries it
		 * @param p_first_only If true, only the first agent found (per environment)
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		template<std::same_as<Text> T>
		transport::Result<void> send_by_fragment_name(const std::string& p_fragment_name, const T& p_text,
													  const bool p_first_only = true,
													  const transport::SendOptions& p_options = {}) const {
			return send_text_by_name(p_fragment_name, p_text, true, p_first_only, p_options);
		}

		/**
		 * Send a new message to all agents: local agents except this one, and with the network scope every
		 * agent of the connected environments.
		 * @param p_message The message (bytes)
		 * @param p_length The message size
		 * @param p_options Send options (scope, encoding, priority)
		 * @return Success, or NotConnected when the network scope is asked offline
		 * @snippet 03-broadcast/main.cpp broadcast
		 **/
		transport::Result<void> broadcast(const uint8_t* p_message = nullptr, const size_t& p_length = 0,
										  const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a JSON value to all agents, as the bytes overload does.
		 * @param p_message The value
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> broadcast(json p_message, const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text to all agents, as the bytes overload does.
		 * @param p_text The text
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> broadcast(std::string p_text, const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a text to all agents, as the bytes overload does.
		 * @param p_text The text
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> broadcast(const char* p_text, const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a shared text to all agents, as the bytes overload does.
		 * @param p_text The text, shared by every message that carries it
		 * @param p_options Send options
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		template<std::same_as<Text> T>
		transport::Result<void> broadcast(const T& p_text, const transport::SendOptions& p_options = {}) const {
			return broadcast_text(p_text, p_options);
		}

		/**
		 * Send a message to each of several agents by id, as SendToMany of the C# does by name: every receiver is
		 * served, whatever happens to the others.
		 * @param p_receiver_ids The ids of the receivers
		 * @param p_content The content: a text, a JSON value or a shared text
		 * @param p_options Send options (encoding, priority)
		 * @return Success, or the first error (UnknownDestination for a receiver that no environment hosts)
		 * @snippet usages/agent.cpp many
		 **/
		template<typename C>
		transport::Result<void> send_to_many(const std::vector<AgentId>& p_receiver_ids, const C& p_content,
											 const transport::SendOptions& p_options = {}) const {
			return send_content_to_many(p_receiver_ids, content_of(p_content), p_options);
		}

		/**
		 * Move to another environment through the transport (three-step migration). The agent type must
		 * have a wire name in the catalogue of both processes (AgentTypes: given by add<T>(), CAM_AGENT_TYPE(T) or
		 * Environment::register_agent_type) and be accepted by the destination. The agent keeps its id, carries
		 * save_state(), and its unconsumed messages, and runs setup() again on arrival.
		 * During the offer the agent stays here, inactive. Once the destination accepts it, it is kept apart until the
		 * destination proves that it started it: neither counted, nor listed, nor found by name here, the messages
		 * sent to its id waiting with it (with a destination before 1.3 of the protocol, it leaves at the acceptance).
		 * If the move fails or the destination releases it, it resumes here, at its place among the agents, without
		 * setup().
		 * @param p_environment_id Destination environment id
		 * @param p_options Send options (priority)
		 * @return Success (move started), or NotConnected, UnknownDestination, UnknownAgentType, InTransit
		 * @snippet 08-migration/main.cpp move
		 **/
		transport::Result<void> move(const std::string& p_environment_id, const transport::SendOptions& p_options = {});

		/**
		 * True if this agent may move to that environment, as CanMove of the C#: its environment is connected (the
		 * loopback joined without configuration included), the destination is another environment, and it is online
		 * among those known through the transport.
		 * @param p_environment_id Destination environment id
		 * @return True if a move there may start
		 * @snippet 08-migration/main.cpp move
		 **/
		[[nodiscard]] bool can_move(const std::string& p_environment_id) const;

		/**
		 * State of the agent carried by a migration, as JSON; the default is an empty object (never null).
		 * Derived agents return their own fields here.
		 * @return The state
		 * @snippet 07-save-restore/main.cpp state
		 **/
		[[nodiscard]] virtual json save_state() const { return json::object(); }

		/**
		 * Restore the state saved by save_state() on arrival in another environment.
		 * @param p_state The state
		 * @snippet 07-save-restore/main.cpp state
		 **/
		virtual void load_state(const json& p_state) { (void) p_state; }

		/**
		 * The number of agents in the environment.
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] size_t agents_count() const;

		/**
		 * Get the agents of a name.
		 * @param p_name The name
		 * @param p_first_only If true, the first one found only
		 * @return Their ids
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] std::vector<AgentId> get_agents_by_name(const std::string& p_name,
															  bool p_first_only = false) const;

		/**
		 * Get the first agent of a name.
		 * @param p_name The name
		 * @return Its id, or nothing
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] std::optional<AgentId> get_first_agent_by_name(const std::string& p_name) const;

		/**
		 * Get the name of an agent.
		 * @param p_id The agent id
		 * @return Its name, or nothing
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] std::optional<std::string> get_agent_name(const AgentId& p_id) const;

		/**
		 * As Format() of the C# message: "[sender -> receiver]: content", the sender named by the message itself
		 * (even once removed, or in another environment), the receiver by this environment; the raw id when no name
		 * is known (a message built by hand, or sent from outside the agents).
		 * @param p_message The message
		 * @return The text
		 * @snippet usages/agent.cpp format
		 **/
		[[nodiscard]] std::string format(const MessagePointer& p_message) const;

		/**
		 * Get all agents by fragment name.
		 * @param p_fragment_name the fragment name of agent
		 * @param p_first_only if true the first found
		 * @return All agents by fragment name
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] std::vector<AgentId> get_filtered_agents(const std::string& p_fragment_name,
															   bool p_first_only = false) const;

		/**
		 * Get all the agents of the environment, as AllAgents of the C# gives their names: in the order of
		 * Environment::all_agents(), the stopped or removed ones excluded; this agent included.
		 * @return Their ids
		 * @snippet usages/agent.cpp others
		 **/
		[[nodiscard]] std::vector<AgentId> all_agents() const;

		/**
		 * Setup the agent.
		 * @snippet 01-hello/main.cpp agent
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		virtual void setup();

		/**
		 * Compute action.
		 * @param p_message The message to compute
		 * @snippet 02-messages/main.cpp reply
		 **/
		virtual void action(const MessagePointer& p_message);

		/**
		 * Compute action if there is no message.
		 * @snippet 01-hello/main.cpp agent
		 * @snippet 13-game-of-life/GameOfLife.hpp cell
		 **/
		virtual void default_action();

		/**
		 * Not copied.
		 **/
		Agent(const Agent&) = delete;

		/**
		 * Not copied.
		 **/
		Agent& operator=(const Agent&) = delete;

	protected:
		/**
		 * Get environment.
		 * @return The environment
		 * @snippet usages/agent.cpp environment
		 **/
		Environment* get_environment() const {
			assert(m_environment);
			return m_environment;
		}

		/**
		 * The number of the turn: how many the environment ran before this one.
		 * @return 0 at the first turn of the environment
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet 01-hello/main.cpp agent
		 **/
		[[nodiscard]] int turn() const;

		/**
		 * Show something to the other agents of the environment: any type of the program that can be copied, one view of
		 * each type. In Parallel mode they see it from the next turn on; in the Sequential modes, at once.
		 * What an agent shows does not travel with it: it shows itself again in load_state() or in setup(). A program that
		 * reads the environment from outside (docs/ADMIN.md) sees the views that have a to_json(); a field that several
		 * of them give is that of the view shown first.
		 * @param p_view What it shows, in place of its last view of the same type
		 * @snippet 05-observables/main.cpp publish
		 **/
		template<typename View> void show(const View& p_view) {
			if (auto* const l_shown = find_shown<View>()) {
				l_shown->show(p_view, m_is_enrolled ? m_commons : nullptr);
				return;
			}
			detail::ShownView* const l_shown = new detail::Shown<View>(*this, p_view, m_shown.load());
			m_shown.store(l_shown);
			if ((m_state.load() & DEAD) != 0) {
				l_shown->set_stopped(true);  // stopped before the view was there to be told (mark_dead)
			}
			if (m_is_enrolled) {
				l_shown->enrol(*m_commons);
			}
		}

		/**
		 * Look at the other agents that show a type of view, in the order of their addition. In Parallel mode, every
		 * agent of a turn sees the others as they were when the turn began; in the Sequential modes, an agent sees at once
		 * what those that ran before it show, whoever began to in this turn last. An agent that stopped is no longer seen.
		 * @return The agents, to go through in a loop of this turn
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet 05-observables/main.cpp see
		 **/
		template<typename View> [[nodiscard]] Look<View> look() const { return Look<View>(commons(), &get_id()); }

		/**
		 * Look at one agent, without going through the others.
		 * @param p_id Its id
		 * @return What it shows, to read in this turn; null if it is not in this environment or shows no such view
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet usages/agent.cpp relations
		 **/
		template<typename View> [[nodiscard]] const View* look(const AgentId& p_id) const {
			const detail::Commons& l_commons = commons();
			const Agent* const l_agent = m_host->find_agent(p_id);
			const auto* const l_shown = l_agent ? l_agent->template find_shown<View>() : nullptr;
			return l_shown && l_shown->is_visible(l_commons) ? &l_shown->seen(l_commons) : nullptr;
		}

		/**
		 * Read a value that the environment shares with its agents (Environment::share), by its type. In Parallel mode every
		 * agent of a turn reads the value of its beginning.
		 * @return The value, until the end of the turn; in the Sequential modes it follows change()
		 * @throw std::logic_error if nothing of that type is shared, or before the agent is in an environment
		 * @snippet usages/agent.cpp shared
		 **/
		template<typename T> [[nodiscard]] const T& shared() const { return shared_value<T>().now(); }

		/**
		 * Change a value that the environment shares with its agents. The changes of all the agents add up, one at a time;
		 * they are read at once in the Sequential modes, at the next turn in Parallel mode.
		 * @param p_change What changes it, given the value to write (T&), the changes of this turn included; short, since
		 * the other agents wait to make theirs
		 * @return What p_change returns
		 * @throw std::logic_error if nothing of that type is shared, or before the agent is in an environment
		 * @snippet usages/agent.cpp shared
		 **/
		template<typename T, typename Change> auto change(Change&& p_change) {
			return shared_value<T>().change(std::forward<Change>(p_change), commons().is_parallel_turn());
		}

		/**
		 * Do something later, in a turn of this agent, after the messages of that turn.
		 * Nothing holds it back: its messages and default_action() go on in the meantime; a turn that runs what follows is
		 * not one without anything to do, so default_action() is not called there. A stopped agent does nothing more, and
		 * an agent that moves to another environment leaves its delays behind.
		 * @param p_turns In how many turns, 1 at least: 1 is the next one
		 * @param p_then What to do
		 * @throw std::invalid_argument for less than one turn
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet usages/agent.cpp after
		 **/
		void after(int p_turns, std::function<void()> p_then);

		/**
		 * Ask several agents, by their ids, here or in other environments, and go on once each one has replied, or after a
		 * number of turns with the replies that came. A reply is a message sent to the sender of the question: it reaches
		 * p_then, never action(). That sender is an address made for the question, dead once p_then ran: who replies sends
		 * to it, and never keeps it to write to this agent later. In Parallel mode a reply takes two turns at least.
		 * As with after(), nothing holds the agent back; a stopped agent hears no reply, and an agent that moves to another
		 * environment leaves its questions behind.
		 * @param p_receiver_ids The agents; one that no environment hosts is not waited for
		 * @param p_content The question: a text, a JSON value, bytes or a shared text
		 * @param p_turns How many turns to wait at most, 1 at least
		 * @param p_then What to do with the replies, once, in a turn of this agent
		 * @throw std::invalid_argument for less than one turn
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet 12-contract-net/main.cpp manager
		 **/
		template<typename C>
		void ask(const std::vector<AgentId>& p_receiver_ids, const C& p_content, const int p_turns,
				 std::function<void(const Replies&)> p_then) {
			ask_content(p_receiver_ids, content_of(p_content), p_turns, std::move(p_then));
		}

		/**
		 * Ask one agent, as several.
		 * @param p_receiver_id The agent
		 * @param p_content The question: a text, a JSON value, bytes or a shared text
		 * @param p_turns How many turns to wait at most, 1 at least
		 * @param p_then What to do with the reply, or without any
		 * @throw std::invalid_argument for less than one turn
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet 12-contract-net/main.cpp manager
		 **/
		template<typename C>
		void ask(const AgentId& p_receiver_id, const C& p_content, const int p_turns,
				 std::function<void(const Replies&)> p_then) {
			ask_content({p_receiver_id}, content_of(p_content), p_turns, std::move(p_then));
		}

		/**
		 * The draws of the simulation (Environment::random): the same run for the same seed in the Sequential modes.
		 * @return The draws
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet 14-predator-prey/PredatorPrey.hpp birth
		 **/
		[[nodiscard]] Random& random() const;

		/**
		 * Find another environment that is online, by its name, to move or write there.
		 * @param p_name The name
		 * @return Its id, or nothing while it is not there
		 * @throw std::logic_error before the agent is in an environment
		 * @snippet 08-migration/main.cpp move
		 **/
		[[nodiscard]] std::optional<std::string> find_environment(const std::string& p_name) const;

		/**
		 * Called when a move that move() accepted did not take place: the destination refused the agent, did not answer
		 * or went away. The agent goes on here, with its messages. Between two turns.
		 * @param p_error Why
		 * @snippet 08-migration/main.cpp move
		 **/
		virtual void move_failed([[maybe_unused]] const transport::Error& p_error) {}

	private:
		/**
		 * Run one turn (for one agent): nothing if the agent is dead or in transit; once begun, every phase runs,
		 * even if the agent stops on the way.
		 * @param p_run_setup_separately If true, setup runs alone at the first turn; otherwise once, in the same turn as
		 * the first action
		 **/
		void run_turn(bool p_run_setup_separately = true);

		/**
		 * Internal setup called by the environment.
		 **/
		void internal_setup();

		/**
		 * Internal action called by the environment.
		 **/
		void internal_action();

		/**
		 * The same for an agent that has messages. Apart: most turns have none, and stay short without it.
		 **/
		CAM_KEPT_APART void internal_action_messages();

		/**
		 * The same for an agent that waits or waited: the replies go to their question, then what is due runs.
		 **/
		void internal_action_waiting();

		/**
		 * What the agent shows of a type.
		 * @return Its view, or null
		 **/
		template<typename View> [[nodiscard]] detail::Shown<View>* find_shown() const {
			const std::type_index l_type(typeid(View));
			for (auto* l_shown = m_shown.load(std::memory_order_acquire); l_shown; l_shown = l_shown->m_next) {
				if (l_shown->m_type == l_type) {
					return static_cast<detail::Shown<View>*>(l_shown);
				}
			}
			return nullptr;
		}

		/**
		 * Its rank among the agents ever inserted in its environment.
		 * @return The rank, to read or to give
		 **/
		[[nodiscard]] std::uint64_t& order() { return m_messages.m_between.m_order; }

		/**
		 * The same, to read.
		 * @return The rank
		 **/
		[[nodiscard]] std::uint64_t order() const { return m_messages.m_between.m_order; }

		/**
		 * The agent is stopped or removed, and what it shows is no longer seen (any thread).
		 * @return Its state before
		 **/
		std::uint8_t mark_dead();

		/**
		 * Take the first view out of what the agent shows: a derived class holds it, and is about to be destroyed.
		 * @param p_first The view, which the agent does not delete
		 **/
		void forget_shown(const detail::ShownView& p_first);

		/**
		 * The agent is in its environment: the others may see it (environment only).
		 **/
		void enrol();

		/**
		 * The agent leaves its environment, never while the agents run (environment only).
		 **/
		void withdraw();

		/**
		 * The fields of what the agent shows, for a reader outside the environment (environment only).
		 * @return A JSON object, empty when it shows nothing that can be written
		 **/
		[[nodiscard]] json shown() const;

		/**
		 * Close the questions and drop the delays.
		 **/
		void forget_waits();

		/**
		 * What the agents of its environment have in common.
		 * @return The same for all of them
		 * @throw std::logic_error before the agent is in an environment
		 **/
		[[nodiscard]] detail::Commons& commons() const {
			if (!m_commons) {
				refuse_outside();
			}
			return *m_commons;
		}

		/**
		 * Say that the agent is in no environment yet.
		 * @throw std::logic_error always
		 **/
		[[noreturn]] void refuse_outside() const;

		/**
		 * A value that the environment shares.
		 * @return The value and its changes
		 * @throw std::logic_error if there is none of that type
		 **/
		template<typename T> [[nodiscard]] detail::SharedValue<T>& shared_value() const {
			if (auto* const l_value = commons().template find<detail::SharedValue<T>>()) {
				return *l_value;
			}
			throw std::logic_error("nothing of this type is shared in this environment");
		}

		/**
		 * What it waits for, made at the first use.
		 * @param p_turns The turns of the wait
		 * @return The waits
		 * @throw std::invalid_argument for less than one turn
		 * @throw std::logic_error before the agent is in an environment
		 **/
		Waits& waits(int p_turns);

		/**
		 * Ask several agents (ask).
		 * @param p_receiver_ids The agents
		 * @param p_content The question
		 * @param p_turns How many turns to wait at most
		 * @param p_then What to do with the replies
		 **/
		void ask_content(const std::vector<AgentId>& p_receiver_ids, const MessageContent& p_content, int p_turns,
						 std::function<void(const Replies&)> p_then);

		/**
		 * A value as the content of a message.
		 * @param p_message The value
		 * @return The content
		 **/
		static MessageContent content_of(json p_message);

		/**
		 * Send one content to several agents: a JSON value is made once and shared by all of them.
		 * @param p_receiver_ids The ids of the receivers
		 * @param p_content The content
		 * @param p_options Send options
		 * @return Success, or the first error
		 **/
		transport::Result<void> send_content_to_many(const std::vector<AgentId>& p_receiver_ids,
													 const MessageContent& p_content,
													 const transport::SendOptions& p_options) const;

		/**
		 * Bytes, a shared text or a content already made as the content of a message.
		 * @param p_content The content
		 * @return The content
		 **/
		template<typename C>
			requires std::same_as<C, std::vector<std::uint8_t>> || std::same_as<C, Text> ||
					 std::same_as<C, MessageContent>
		static MessageContent content_of(const C& p_content) {
			return p_content;
		}

		/**
		 * A text as the content of a message.
		 * @param p_text The text
		 * @return The content
		 **/
		static MessageContent content_of(const std::string& p_text) { return p_text; }

		/**
		 * A text as the content of a message.
		 * @param p_text The text
		 * @return The content
		 **/
		static MessageContent content_of(const char* p_text) { return std::string(p_text ? p_text : ""); }

		/**
		 * Receive a message already built (environment only).
		 * @param p_message The new message
		 **/
		void post(const MessagePointer& p_message);

		/**
		 * Reset the agent on its arrival after a migration (environment only): setup runs again, and it is no longer dead.
		 **/
		void reset();

		/**
		 * Send a shared text by id.
		 * @param p_receiver_id The receiver
		 * @param p_text The text
		 * @param p_options Send options
		 * @return Success, or UnknownDestination
		 **/
		transport::Result<void> send_text(const AgentId& p_receiver_id, const Text& p_text,
										  const transport::SendOptions& p_options) const;

		/**
		 * Send a shared text by name or by fragment of name.
		 * @param p_name The name or the fragment
		 * @param p_text The text
		 * @param p_is_fragment True for a fragment
		 * @param p_first_only True for the first agent found only
		 * @param p_options Send options
		 * @return Success, or the error of the network scope
		 **/
		transport::Result<void> send_text_by_name(const std::string& p_name, const Text& p_text, bool p_is_fragment,
												  bool p_first_only, const transport::SendOptions& p_options) const;

		/**
		 * Send a shared text to every other agent.
		 * @param p_text The text
		 * @param p_options Send options
		 * @return Success, or the error of the network scope
		 **/
		transport::Result<void> broadcast_text(const Text& p_text, const transport::SendOptions& p_options) const;

		/**
		 * Run the phases of one turn (setup, action), without any check.
		 * @param p_run_setup_separately If true, setup runs alone at the first turn; otherwise once, in the same turn as
		 * the first action
		 **/
		void run_phases(bool p_run_setup_separately);

		/**
		 * Run one turn of a Parallel snapshot (TurnPool only): the agent runs even if it was removed since the turn
		 * began, as the C#; nothing if it is in transit.
		 * @param p_run_setup_separately If true, setup runs alone at the first turn
		 **/
		void run_parallel_turn(bool p_run_setup_separately);

		/**
		 * What the agent asks of its environment, once it is in one.
		 * @return The host
		 **/
		[[nodiscard]] AgentHost* host() const {
			assert(m_host);
			return m_host;
		}

		/**
		 * The same, for what a program may ask by mistake before the agent is in an environment.
		 * @return The host
		 * @throw std::logic_error when there is none
		 **/
		[[nodiscard]] AgentHost* checked_host() const;

		/**
		 * Set environment.
		 * @param p_environment The environment
		 * @param p_host What the agent asks of it
		 **/
		void set_environment(Environment* p_environment, AgentHost* p_host);

		/**
		 * Give the agent the identity it had before a migration (environment only).
		 * @param p_id The id
		 * @param p_name The name
		 **/
		void set_identity(const AgentId& p_id, std::string p_name) {
			m_messages.m_between.m_id = p_id;
			m_messages.m_between.m_name = std::move(p_name);
		}

		/**
		 * Receive a message built by the environment, moved in: no reference count change.
		 * @param p_message The new message
		 **/
		void receive(MessagePointer&& p_message);

		/**
		 * Take every message waiting in the queue (environment only, turn boundary).
		 * @return The messages, oldest first
		 **/
		std::vector<MessagePointer> take_messages() {
			std::vector<MessagePointer> l_messages;
			MessagePointer l_message;
			while (m_messages.dequeue(l_message)) {
				l_messages.push_back(std::move(l_message));
			}
			return l_messages;
		}
	};

	/**
	 * An agent, shared by its environment and whoever keeps it.
	 **/
	using AgentPointer = std::shared_ptr<Agent>;
} // namespace cam
