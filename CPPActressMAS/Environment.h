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
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <shared_mutex>
#include <tuple>
#include <typeindex>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

using json = nlohmann::json;

#include "Adapter.h"
#include "AdminRights.h"
#include "Agent.h"
#include "AggregateException.h"
#include "AgentTypes.h"
#include "Message.h"
#include "NetworkConfig.h"
#include "detail/AgentCollection.h"
#include "detail/RecyclingAllocator.hpp"
#include "transport/Endpoint.h"

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * Environments execution modes.
	 **/
	enum class EnvironmentMasMode {
		Parallel,
		Sequential,
		SequentialRandom
	};

	/**
	 * Generator of the random order and of random_agent: Mt19937 draws the same numbers with every standard
	 * library; DotNet draws as the seeded System.Random of .NET (seeded with the int value of the seed), so that a port
	 * follows the order of the C# exactly.
	 **/
	enum class RandomEngine {
		Mt19937,
		DotNet
	};

	class Agent;

	/**
	 * Configuration of an environment, written with designated initializers:
	 * cam::Environment l_environment({.m_turns = 100, .m_mode = cam::EnvironmentMasMode::Sequential});
	 * m_turns: maximum number of turns, 0 for no limit; m_delay_after_turn: in milliseconds; m_seed: seed of the
	 * random order, drawn from std::random_device when absent; m_random: its generator; m_network: protocol, host, port
	 * and namespace, the environment connects at its first start() unless the protocol is None (an invalid namespace
	 * throws std::invalid_argument); m_endpoint: name and limits of that connection; m_accepted_agent_types: wire names of the agent types that may arrive here by migration (every type
	 * of the catalogue of the process when absent); m_run_setup_separately: false to run the setup of an agent in the
	 * same turn as its first see and action.
	 **/
	struct EnvironmentConfig {
		/**
		 * Maximum number of turns, 0 for no limit.
		 **/
		int m_turns = 0;

		/**
		 * Execution mode of the turns.
		 **/
		EnvironmentMasMode m_mode = EnvironmentMasMode::Parallel;

		/**
		 * Delay after each turn, in milliseconds.
		 **/
		int m_delay_after_turn = 0;

		/**
		 * Seed of the random order, drawn from std::random_device when absent.
		 **/
		std::optional<unsigned int> m_seed{};

		/**
		 * Generator of the random order and of random_agent.
		 **/
		RandomEngine m_random = RandomEngine::Mt19937;

		/**
		 * Network: protocol, meeting point (host and port) and namespace; the environment connects at its first start()
		 * unless the protocol is None (the loopback of the process, in its namespace).
		 **/
		NetworkConfig m_network{};

		/**
		 * Name and limits of that connection.
		 **/
		transport::EndpointConfig m_endpoint{};

		/**
		 * Wire names of the agent types that may arrive by migration (every type of the catalogue when absent).
		 **/
		std::optional<std::vector<std::string>> m_accepted_agent_types{};

		/**
		 * True: setup() runs alone at the first turn of an agent, as the C#; false: in that turn, setup() runs once, then
		 * see() and the action, in every mode, an agent that arrives by migration included.
		 **/
		bool m_run_setup_separately = true;

		/**
		 * True: the simulation ends when no agent is left, as the C#. False: an environment with no agent stops running
		 * turns and sleeps until something arrives (an agent added or arriving by migration, a message, a request or
		 * its reply, a presence, stop()), then runs its turns again once it has an agent; stop() ends it.
		 **/
		bool m_stop_if_empty = true;

		/**
		 * True: the environment answers the requests of the administration channel (cam-admin: what it is, its agents,
		 * the observables and saved state of an agent; its pause and its turns; agents added, removed and moved; at its
		 * turn boundary). False: they get an error.
		 **/
		bool m_admin = true;

		/**
		 * What the requests of the administration channel may do, by where they come from: by default this machine acts
		 * and a network reads.
		 **/
		AdminRights m_admin_rights{};
	};

	/**
	 * An abstract base class for the multiagent environment, where all the agents are executed.
	 * Threads: the public functions that add, remove, send or search may be called from any thread, even while start()
	 * or continue_simulation() runs in another one (a service fed from outside); they read the agents under a shared lock,
	 * which the turn boundaries take exclusively, as the ConcurrentDictionary of the C# in Parallel mode. The agents call
	 * them during their turn without that lock.
	 **/
	class Environment {
		friend Agent;

	public:
		/**
		 * Builds the transport of the network from the URL the environment makes of it (loopback://, zenoh://, mqtt://,
		 * mqtts://, actressmas://) and its configuration: the default one is cam::transport::open; a custom one can
		 * replace the transport of a protocol and fall back on cam::transport::open for the others.
		 **/
		using TransportFactory = std::function<transport::Result<std::shared_ptr<transport::Transport>>(const std::string& p_url, transport::TransportConfig p_config)>;

	private:
		/**
		 * A move asked by an agent during a turn, handled at the end of the turn.
		 **/
		struct MoveRequest {
			/**
			 * Agent that moves.
			 **/
			AgentId m_agent_id;

			/**
			 * Environment it moves to.
			 **/
			std::string m_target;

			/**
			 * Priority of the move, copied to its offer (reserved, 0 today).
			 **/
			std::uint32_t m_priority = 0;
		};

		/**
		 * A migration started here, waiting for the destination.
		 **/
		struct Transit {
			/**
			 * Agent on the move.
			 **/
			AgentId m_agent_id;

			/**
			 * Environment it moves to.
			 **/
			std::string m_target;

			/**
			 * When the move fails without an answer (EndpointConfig::m_migration_timeout).
			 **/
			std::chrono::steady_clock::time_point m_deadline;
			std::vector<MessagePointer> m_carried;  ///< messages sent with the offer, given back if the move fails
		};

		/**
		 * An agent received here, waiting for the confirmation of its origin.
		 **/
		struct PendingArrival {
			/**
			 * The agent received, not inserted yet.
			 **/
			AgentPointer m_agent;

			/**
			 * Environment it comes from.
			 **/
			std::string m_origin;

			/**
			 * When its migration fails without the confirmation of its origin (EndpointConfig::m_accept_hold_timeout).
			 **/
			std::chrono::steady_clock::time_point m_deadline;
		};

		/**
		 * An agent that left: messages still arriving for it are forwarded for a few turns.
		 **/
		struct MovedAgent {
			/**
			 * Its new environment.
			 **/
			std::string m_host;

			/**
			 * Turn boundary when it left.
			 **/
			std::uint64_t m_boundary;
		};

		/**
		 * A request from outside the agents (ask), waiting for its reply under its reply address.
		 **/
		struct PendingAsk {
			/**
			 * Resolved by the reply, the deadline or the end of the environment.
			 **/
			std::promise<transport::Result<MessagePointer>> m_promise;

			/**
			 * When the request fails without a reply.
			 **/
			std::chrono::steady_clock::time_point m_deadline;
		};

		/**
		 * An adapter attached to the environment: its id and name, the messages sent to it until the turn boundary, and
		 * the context it acts through (docs/ADAPTERS.md).
		 **/
		class AdapterSlot final : public AdapterContext {
		public:
			/**
			 * A slot for an adapter.
			 * @param p_environment The environment it is attached to
			 * @param p_adapter The adapter
			 * @param p_id Its id
			 **/
			AdapterSlot(Environment& p_environment, std::shared_ptr<Adapter> p_adapter, AgentId p_id);

			[[nodiscard]] const AgentId& id() const override;
			[[nodiscard]] const std::string& name() const override;
			transport::Result<void> send(const AgentId& p_receiver_id, MessageContent p_content) override;
			transport::Result<void> send_by_name(const std::string& p_receiver_name, MessageContent p_content) override;
			[[nodiscard]] std::future<transport::Result<MessagePointer>> ask(const AgentId& p_receiver_id, MessageContent p_content,
																			 std::chrono::milliseconds p_timeout) override;
			[[nodiscard]] std::future<transport::Result<MessagePointer>> ask_by_name(const std::string& p_receiver_name, MessageContent p_content,
																					 std::chrono::milliseconds p_timeout) override;

			/**
			 * The environment it is attached to.
			 **/
			Environment& m_environment;

			/**
			 * The adapter.
			 **/
			std::shared_ptr<Adapter> m_adapter;

			/**
			 * Its id, announced as the id of an agent.
			 **/
			AgentId m_id;

			/**
			 * Its name.
			 **/
			std::string m_name;

			/**
			 * What its requests to the administration channel may do, given to Environment::attach().
			 **/
			AdminRole m_admin_role = AdminRole::Read;

			/**
			 * Guards m_inbox: filled by the sends of any thread, emptied at the turn boundary.
			 **/
			std::mutex m_inbox_mutex;

			/**
			 * The messages sent to the adapter since the last turn boundary, in their order.
			 **/
			std::vector<MessagePointer> m_inbox;

			/**
			 * Held while the adapter receives and while it closes: a detached adapter never closes during a receive.
			 **/
			std::mutex m_serve_mutex;

			/**
			 * True once the adapter is closed (under m_serve_mutex): it receives nothing more.
			 **/
			bool m_closed = false;
		};

		/**
		 * Unique id of the environment (UUID), the same online and offline.
		 **/
		std::string m_id;

		/**
		 * The maximum number of turns of the simulation.
		 **/
		int m_no_turns;

		/**
		 * A delay (in milliseconds) after each turn.
		 **/
		int m_delay_after_turn;

		/**
		 * The agents in the environment.
		 **/
		AgentCollection m_agent_collection;

		/**
		 * Information that agent can get about the environment.
		 **/
		json m_environment_data;

		/**
		 * Guards m_environment_data: the agents of a Parallel turn, and other threads, read and write it at once.
		 **/
		mutable std::shared_mutex m_environment_data_mutex;

		/**
		 * Side of this environment on its transport; null while offline.
		 **/
		std::unique_ptr<transport::Endpoint> m_endpoint;

		/**
		 * Loopback of the process next to a network transport opened without a factory (same namespace): the environments
		 * of the process are reached through it, the network serves the others; null otherwise.
		 **/
		std::unique_ptr<transport::Endpoint> m_loopback_endpoint;

		/**
		 * Network of this environment: protocol, meeting point and namespace.
		 **/
		NetworkConfig m_network;

		/**
		 * Factory that opens the transport of the network (empty: the default one).
		 **/
		TransportFactory m_transport_factory;

		/**
		 * Connection asked by the network (a protocol), made at the first start(); dropped once connected or after an
		 * explicit disconnect().
		 **/
		bool m_connect_on_start = false;

		/**
		 * True while the endpoint is the loopback joined by start() without configuration: hidden from is_connected() and
		 * statistics(), replaced by any explicit connection.
		 **/
		bool m_implicit_loopback = false;

		/**
		 * The loopback of the process is joined by start() when nothing is configured; dropped after an explicit
		 * disconnect().
		 **/
		bool m_join_loopback_on_start = true;

		/**
		 * Endpoint configuration of that connection.
		 **/
		transport::EndpointConfig m_endpoint_config;

		/**
		 * Wire names of the agent types that may arrive here (every type of AgentTypes when absent).
		 **/
		std::optional<std::vector<std::string>> m_accepted_agent_types;

		/**
		 * Guards m_move_requests.
		 **/
		std::mutex m_move_mutex;

		/**
		 * Moves asked during the turn (any thread), handled at the end of the turn.
		 **/
		std::vector<MoveRequest> m_move_requests;

		/**
		 * Migrations started here and in progress, by transfer id.
		 **/
		std::unordered_map<std::string, Transit> m_transits;

		/**
		 * Migrations received here and waiting for the confirmation of their origin, by transfer id.
		 **/
		std::unordered_map<std::string, PendingArrival> m_arrivals;

		/**
		 * Agents that left, with their new host, for the forwarding grace period.
		 **/
		std::unordered_map<AgentId, MovedAgent> m_moved_agents;

		/**
		 * Number of turn boundaries seen (forwarding grace is counted in boundaries).
		 **/
		std::uint64_t m_boundary;

		/**
		 * Guards m_asks: the requests come from any thread, their replies from the agents of the turn or the turn
		 * boundary.
		 **/
		mutable std::mutex m_asks_mutex;

		/**
		 * Requests from outside the agents waiting for their reply, by reply address.
		 **/
		mutable std::unordered_map<AgentId, PendingAsk> m_asks;

		/**
		 * Number of requests waiting, read without the lock: a send to an agent that is not here looks for a request
		 * only when there is one.
		 **/
		mutable std::atomic<std::size_t> m_ask_count{0};

		/**
		 * Most senders whose route is remembered (see m_reply_routes).
		 **/
		static constexpr std::size_t REPLY_ROUTES = 4096;

		/**
		 * Guards m_reply_routes and m_reply_route_order: learned at the turn boundary, read by the sends of the agents
		 * and of the outside.
		 **/
		mutable std::mutex m_reply_routes_mutex;

		/**
		 * Where to reach a sender the directory does not know (the reply address of a request from outside the agents):
		 * the environment its last message came from.
		 **/
		std::unordered_map<AgentId, std::string> m_reply_routes;

		/**
		 * The senders of m_reply_routes in the order they were learned: past REPLY_ROUTES, the oldest is forgotten.
		 **/
		std::deque<AgentId> m_reply_route_order;

		/**
		 * True: the simulation ends when no agent is left (EnvironmentConfig::m_stop_if_empty).
		 **/
		bool m_stop_if_empty;

		/**
		 * True: the environment answers the administration channel (EnvironmentConfig::m_admin).
		 **/
		bool m_admin;

		/**
		 * What the requests of the administration channel may do, by where they come from (EnvironmentConfig::m_admin_rights).
		 **/
		AdminRights m_admin_rights;

		/**
		 * Set by stop(), from any thread: the simulation ends at its next turn boundary.
		 **/
		std::atomic<bool> m_stop_requested{false};

		/**
		 * Guards the changes of m_paused and m_steps.
		 **/
		mutable std::mutex m_pause_mutex;

		/**
		 * Set by pause() and step(), cleared by resume(): the simulation holds at its turn boundaries. Changed under
		 * m_pause_mutex, read without it first, so that the turns of a simulation never paused take no lock.
		 **/
		std::atomic<bool> m_paused{false};

		/**
		 * The turns a paused simulation still runs, asked by step().
		 **/
		int m_steps = 0;

		/**
		 * True while the environment, with no agent or paused, sleeps until something arrives (see idle()).
		 **/
		mutable std::atomic<bool> m_idle{false};

		/**
		 * Guards m_wake_pending.
		 **/
		mutable std::mutex m_idle_mutex;

		/**
		 * Wakes the idle environment.
		 **/
		mutable std::condition_variable m_idle_condition;

		/**
		 * Something arrived since the idle environment last looked.
		 **/
		mutable bool m_wake_pending = false;

		/**
		 * Pace of the drains of an idle environment while an endpoint holds envelopes behind a missing sequence: they
		 * are given out after EndpointConfig::m_reorder_turns drains, as between turns.
		 **/
		static constexpr std::chrono::milliseconds IDLE_DRAIN_PERIOD{10};

		/**
		 * Guards m_adapters and m_adapter_events: attached and detached from any thread, read by the sends of the agents
		 * and of the outside, and at the turn boundary.
		 **/
		mutable std::shared_mutex m_adapters_mutex;

		/**
		 * The adapters attached, in their order of attachment.
		 **/
		std::vector<std::shared_ptr<AdapterSlot>> m_adapters;

		/**
		 * Number of adapters attached, read without the lock: a send looks for an adapter only when there is one.
		 **/
		std::atomic<std::size_t> m_adapter_count{0};

		/**
		 * Adapters attached or detached since the last turn boundary, announced there as agents added or removed.
		 **/
		std::vector<std::tuple<transport::DirectoryEventKind, AgentId, std::string>> m_adapter_events;

		/**
		 * True while m_adapter_events is not empty, read without the lock at each turn boundary.
		 **/
		std::atomic<bool> m_adapter_events_pending{false};

		/**
		 * A request to the administration service by its name, from this environment (docs/ADMIN.md).
		 **/
		struct AdminRequest {
			/**
			 * Its sender: the answer goes there.
			 **/
			AgentId m_reply_to;

			/**
			 * The request: a JSON value or a JSON text.
			 **/
			MessageContent m_content;

			/**
			 * What it may do: an agent of the environment acts, an adapter has the role it was attached with.
			 **/
			AdminRole m_role = AdminRole::Act;
		};

		/**
		 * Guards m_admin_inbox: filled by the sends of any thread, emptied at the turn boundary.
		 **/
		mutable std::mutex m_admin_mutex;

		/**
		 * The mailbox of the administration service: the requests sent to its name from this environment.
		 **/
		mutable std::vector<AdminRequest> m_admin_inbox;

		/**
		 * True while m_admin_inbox is not empty, read without the lock at each turn boundary.
		 **/
		mutable std::atomic<bool> m_admin_pending{false};

	public:

		/**
		 * Initializes a new instance of the Environment class.
		 *
		 * @param p_no_turns The maximum number of turns of the simulation. Setup is
		 * considered to be the first turn. The simulation may stop earlier if there
		 * are no more agents in the environment. If the number of turns is 0, the
		 * simulation runs indefinitely, or until there are no more agents in the
		 * environment.
		 * @param p_mode Whether agent behaviors are executed in parallel,
		 * sequentially or sequentially with random order. The code of a single agent
		 * in a turn is always executed sequentially.
		 * @param p_delay_after_turn A delay (in milliseconds) after each turn.
		 * @param p_seed A random number generator seed for non-deterministic but
		 * repeatable experiments.
		 **/
		explicit Environment(int p_no_turns = 0, const EnvironmentMasMode& p_mode = EnvironmentMasMode::Parallel,
							 int p_delay_after_turn = 0, unsigned int p_seed = std::random_device()());

		/**
		 * Initializes a new instance of the Environment class from its configuration, for instance
		 * cam::Environment l_environment({.m_turns = 10, .m_mode = cam::EnvironmentMasMode::Sequential}).
		 * @param p_config The configuration
		 **/
		explicit Environment(const EnvironmentConfig& p_config);

		/**
		 * Disconnects from the transport, if connected.
		 **/
		virtual ~Environment();

		/**
		 * Adds an agent to the environment, as the immediate Add of the C#: it is at once reached by every send and search,
		 * counted by agents_count() and drawn by random_agent(), and it runs from the next turn (inserted at the next
		 * turn boundary).
		 * @param p_args Argument to create a new agent
		 * @return Id of the agent, a copy that stays valid after the agent is gone
		 * @throw std::invalid_argument for an agent named "cam-admin", the name of the administration service
		 **/
		template<ConceptAgent T>
		AgentId add(auto&& ... p_args) {
			static const bool s_catalogued = AgentTypes::catalogue<T>();  // once per type: its wire name for migration
			(void) s_catalogued;
			const AgentPointer l_agent = make_agent<T>(std::forward<decltype(p_args)>(p_args)...);
			refuse_reserved_name(l_agent->get_name());
			l_agent->set_environment(this);
			m_agent_collection.add(l_agent);
			wake();
			return l_agent->get_id();
		}

		/**
		 * Adds an agent built by the caller (for instance restored with load_state()).
		 * @param p_agent The agent
		 * @return Id of the agent
		 * @throw std::invalid_argument for an agent named "cam-admin", the name of the administration service
		 **/
		AgentId add(AgentPointer p_agent);

		/**
		 * Continues the simulation for an additional number of turns, after an
		 * initial simulation has finished. The simulation may stop earlier if there
		 * are no more agents in the environment. If the number of turns is 0, the
		 * simulation runs indefinitely, or until there are no more agents in the
		 * environment. An exception thrown by an agent leaves it as it leaves start().
		 *
		 * @param p_no_turns The maximum number of turns of the continued simulation
		 **/
		void continue_simulation(int p_no_turns = 0);

		/**
		 * Stops the execution of the agent identified by id and removes it from the
		 * environment. Use the Remove method instead of Agent.Stop when the decision
		 * to stop an agent does not belong to the agent itself, but to some other
		 * agent or to an external factor.
		 * During a turn the agent is no longer counted, found by name nor sent to, and it is destroyed at the turn
		 * boundary (in Parallel mode it still runs in this turn if it has not yet, as the C#); while a simulation runs,
		 * from any thread, it is marked the same way and destroyed at the next boundary; outside a simulation it is
		 * removed at once. An agent added but not yet inserted is removed at once, as the C#. An unknown id is ignored.
		 *
		 * @param p_agent_id The id of the agent to be removed
		 **/
		void remove(const AgentId& p_agent_id);

		/**
		 * Sends a message from the outside of the multiagent system. Whenever
		 * possible, the agents should use the Send method of their own class, not
		 * the Send method of the environment. This method can also be used to
		 * simulate a forwarding behavior. A local receiver is served directly; a
		 * receiver known from the directory of another environment is reached through
		 * the transport at the end of the turn, whatever the scope.
		 * @param p_sender_id The sender ID
		 * @param p_receiver_id The receiver ID
		 * @param p_content The content (text, JSON value or bytes), moved into the message of a local receiver
		 * @param p_options Send options (encoding of a JSON value on the wire; scope and priority are not used by id)
		 * @return Success, or UnknownDestination when no environment hosts the receiver
		 **/
		transport::Result<void> send_content(const AgentId& p_sender_id, const AgentId& p_receiver_id,
											 MessageContent p_content, const transport::SendOptions& p_options = {}) const;

		/**
		 * Sends bytes by id (see send_content).
		 * @param p_sender_id The sender ID
		 * @param p_receiver_id The receiver ID
		 * @param p_message The bytes
		 * @param p_length The number of bytes
		 * @param p_options Send options
		 * @return Success, or UnknownDestination when no environment hosts the receiver
		 **/
		transport::Result<void> send(const AgentId& p_sender_id, const AgentId& p_receiver_id, const uint8_t* p_message,
									 const size_t& p_length, const transport::SendOptions& p_options = {}) const;

		/**
		 * Sends a message by name: to the local agents, then, with the network scope,
		 * to every connected environment (first_only applies per environment).
		 * @param p_sender_id The sender ID
		 * @param p_receiver_name The receiver name
		 * @param p_content The content (text, JSON value or bytes), moved into the message of the last local receiver
		 * @param p_is_fragment If true search all agent that the name contain "p_receiver_name"
		 * @param p_first_only If true send to the first agent found
		 * @param p_options Send options (scope, encoding of a JSON value on the wire)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_content_by_name(const AgentId& p_sender_id, const std::string& p_receiver_name,
													 MessageContent p_content, bool p_is_fragment, bool p_first_only,
													 const transport::SendOptions& p_options = {}) const;

		/**
		 * Sends bytes by name (see send_content_by_name).
		 * @param p_sender_id The sender ID
		 * @param p_receiver_name The receiver name
		 * @param p_message The bytes
		 * @param p_length The number of bytes
		 * @param p_is_fragment If true search all agent that the name contain "p_receiver_name"
		 * @param p_first_only If true send to the first agent found
		 * @param p_options Send options (scope)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_by_name(const AgentId& p_sender_id, const std::string& p_receiver_name, const uint8_t* p_message,
											 const size_t& p_length, bool p_is_fragment, bool p_first_only,
											 const transport::SendOptions& p_options = {}) const;

		/**
		 * Send a new message to all agents: the local ones except the sender, then,
		 * with the network scope, every agent of the connected environments.
		 * @param p_sender_id From
		 * @param p_content The content (text, JSON value or bytes), moved into the message of the last local receiver
		 * @param p_options Send options (scope, encoding of a JSON value on the wire)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> broadcast_content(const AgentId& p_sender_id, MessageContent p_content,
												  const transport::SendOptions& p_options = {}) const;

		/**
		 * Broadcast bytes (see broadcast_content).
		 * @param p_sender_id From
		 * @param p_message The bytes
		 * @param p_length The number of bytes
		 * @param p_options Send options (scope)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> broadcast(const AgentId& p_sender_id, const uint8_t* p_message, const size_t& p_length,
										  const transport::SendOptions& p_options = {}) const;

		/**
		 * Asks an agent from the outside of the multiagent system and gives its reply. The request leaves with a reply
		 * address of its own as sender, and the agent answers it as any sender, by send(p_message->get_sender(), ...):
		 * the reply comes back whether the agent is in this environment, in another one of the process, of the machine
		 * or of the network. For the outside of the agents only: an agent that waits for the future during its turn
		 * holds the simulation. Callable from any thread.
		 * @param p_receiver_id The agent asked
		 * @param p_content The content of the request (text, JSON value or bytes)
		 * @param p_timeout How long the reply is awaited, checked at each turn boundary
		 * @param p_options Send options (encoding of a JSON value on the wire)
		 * @return The reply; or UnknownDestination at once when no environment hosts the agent, Timeout once the
		 * deadline has passed, Cancelled when the environment ends first
		 **/
		[[nodiscard]] std::future<transport::Result<MessagePointer>> ask(const AgentId& p_receiver_id, MessageContent p_content,
																		 std::chrono::milliseconds p_timeout,
																		 const transport::SendOptions& p_options = {}) const;

		/**
		 * Asks the first agent of a name (see ask). With the network scope, every connected environment that has one
		 * receives the request: the first reply wins, the others are dropped.
		 * @param p_receiver_name The name of the agent asked
		 * @param p_content The content of the request (text, JSON value or bytes)
		 * @param p_timeout How long the reply is awaited, checked at each turn boundary
		 * @param p_options Send options (scope, encoding of a JSON value on the wire)
		 * @return The reply; or UnknownDestination at once when the local scope finds no agent of that name, NotConnected
		 * when the network scope is asked offline, Timeout once the deadline has passed, Cancelled when the environment
		 * ends first
		 **/
		[[nodiscard]] std::future<transport::Result<MessagePointer>> ask_by_name(const std::string& p_receiver_name, MessageContent p_content,
																				 std::chrono::milliseconds p_timeout,
																				 const transport::SendOptions& p_options = {}) const;

		/**
		 * Asks another environment through the administration channel (cam-admin, docs/ADMIN.md), as ask asks an agent:
		 * {"cam-admin": 1, "op": "environment"}, {"cam-admin": 1, "op": "agents"} or {"cam-admin": 1, "op": "agent",
		 * "id": "..."}. The environment answers at its turn boundary, in the content encoding of the request; an answer
		 * with "error" tells why it could not. Callable from any thread.
		 * @param p_environment_id The environment asked (one of environments())
		 * @param p_request The request
		 * @param p_timeout How long the answer is awaited, checked at each turn boundary
		 * @param p_options Send options (the encoding of the request, MessagePack by default; the answer takes it)
		 * @return The answer, its content a JSON value (a text for a text request); or UnknownDestination at once when
		 * the environment is not known, InvalidTarget for this environment itself (its own functions read it), Timeout,
		 * Cancelled
		 **/
		[[nodiscard]] std::future<transport::Result<MessagePointer>> ask_environment(const std::string& p_environment_id, json p_request,
																					 std::chrono::milliseconds p_timeout,
																					 const transport::SendOptions& p_options = {}) const;

		/**
		 * Attaches an adapter (docs/ADAPTERS.md): it gets the id and the name of an agent, is announced as one at the next
		 * turn boundary, and opens with its context. It receives what is sent to it by id, name or fragment, at the turn
		 * boundary, but no broadcast, and does not count as an agent. Callable from any thread, before or during the
		 * simulation.
		 * @param p_adapter The adapter
		 * @param p_role What its requests to the administration channel may do (read only by default: its bus decides who
		 * reaches it)
		 * @return Its id; or InvalidConfiguration for a null adapter, AlreadyExists when an adapter of that name is
		 * attached, or the error of its open()
		 **/
		transport::Result<AgentId> attach(std::shared_ptr<Adapter> p_adapter, AdminRole p_role = AdminRole::Read);

		/**
		 * Detaches an adapter: it is closed, announced as removed at the next turn boundary, and the messages that wait
		 * for it are dropped. Callable from any thread.
		 * @param p_name The name of the adapter
		 * @return Success, or NotAttached when no adapter has that name
		 **/
		transport::Result<void> detach(const std::string& p_name);

		/**
		 * Starts the simulation. An exception thrown by an agent leaves it, as in the C#: at once in the Sequential modes,
		 * and in Parallel mode once every agent of the turn has run, together with those of the other agents of the turn,
		 * in an AggregateException; turn_finished() and simulation_finished() are not called then.
		 **/
		void start();

		/**
		 * Ends the simulation at its next turn boundary, from any thread, whether it runs turns or idles with no agent
		 * (EnvironmentConfig::m_stop_if_empty); simulation_finished() is called as usual. A stop asked while no
		 * simulation runs ends the next one at its first boundary.
		 **/
		void stop();

		/**
		 * Holds the simulation at its next turn boundary, from any thread: no turn runs until resume() or step(), while the
		 * environment still takes in messages, agents added or removed, the administration channel and its adapters;
		 * stop() ends it, and an empty one ends or waits as EnvironmentConfig::m_stop_if_empty says. A pause asked while
		 * no simulation runs holds the next one at its first boundary; it stays until resume(). Not in the C#.
		 **/
		void pause();

		/**
		 * Runs the turns of a paused simulation again, from any thread; the turns still asked by step() are dropped.
		 **/
		void resume();

		/**
		 * Runs a number of turns, then holds the simulation as pause() does, from any thread: on a paused simulation the
		 * turns asked add to those not run yet; on a running one, it holds after that many more turns.
		 * @param p_turns The number of turns, at least one
		 * @throw std::invalid_argument for fewer than one turn
		 **/
		void step(int p_turns = 1);

		/**
		 * True from pause() or step() until resume(), whether the simulation holds already or still runs the turns asked.
		 * @return True if paused
		 **/
		[[nodiscard]] bool is_paused() const;

		/**
		 * The number of agents in the environment, the stopped or removed ones excluded.
		 **/
		[[nodiscard]] size_t agents_count() const;

		/**
		 * Get the agents of a name, the stopped or removed ones excluded.
		 * @param p_name The name
		 * @param p_first_only If true, the first one found only
		 * @return Their ids
		 **/
		[[nodiscard]] std::vector<AgentId>
		get_agents_by_name(const std::string& p_name, bool p_first_only = false) const;

		/**
		 * Get all the agents, as AllAgents of the C# gives their names: in their order, the agents added and not inserted
		 * yet last, the stopped or removed ones excluded.
		 * @return Their ids
		 **/
		[[nodiscard]] std::vector<AgentId> all_agents() const;

		/**
		 * Get the first agent of a name.
		 * @param p_name The name
		 * @return Its id, or nothing
		 **/
		[[nodiscard]] std::optional<AgentId> get_first_agent_by_name(const std::string& p_name) const;

		/**
		 * Get the name of an agent.
		 * @param p_id The agent id
		 * @return Its name, or nothing
		 **/
		[[nodiscard]] std::optional<std::string> get_agent_name(const AgentId& p_id) const;

		/**
		 * Get all agents by fragment name (the stopped or removed ones excluded).
		 * @param p_fragment_name the fragment name of agent
		 * @param p_first_only if true the first found
		 * @return All agents by fragment name
		 **/
		[[nodiscard]] std::vector<AgentId>
		get_filtered_agents(const std::string& p_fragment_name, bool p_first_only = false) const;

		/**
		 * Returns the id of a randomly selected agent from the environment: one draw of the generator of this
		 * environment over the agents in their order, as RandomAgent of the C# (the stopped or removed ones excluded).
		 * Any agent may come out, the one that calls included: a caller that wants another kind of agent draws again,
		 * as the manager of the C# example E04 does.
		 * @return The id, or nothing when no agent is left (the C# throws)
		 **/
		[[nodiscard]] std::optional<AgentId> random_agent() const;

		/**
		 * Seed of the random generator of this environment (given, or drawn when absent).
		 * @return The seed
		 **/
		[[nodiscard]] unsigned int seed() const { return m_agent_collection.m_seed; }

		/**
		 * Get the id of the environment (UUID), online or offline.
		 * @return The id
		 **/
		[[nodiscard]] const std::string& get_id() const { return m_id; }

		/**
		 * Get the data of the environment, shared with its agents (a copy, read under a lock: any thread may write them).
		 * @return The data
		 **/
		[[nodiscard]] json get_global_data() const;

		/**
		 * Get one data of the environment, without copying the others.
		 * @param p_key The key
		 * @return A copy of its value, or nothing when the key is absent
		 **/
		[[nodiscard]] std::optional<json> get_global_data(const std::string& p_key) const;

		/**
		 * Set a data of the environment, from any thread.
		 * @param p_key The key
		 * @param p_value The value
		 **/
		void set_global_data(const std::string& p_key, const json& p_value);

		/**
		 * Remove a data of the environment, from any thread.
		 * @param p_key The key
		 **/
		void remove_global_data(const std::string& p_key);

		//###############################################################
		//	Transport
		//###############################################################

		/**
		 * The network of this environment: protocol, meeting point and namespace.
		 * @return The network
		 **/
		[[nodiscard]] const NetworkConfig& get_network() const { return m_network; }

		/**
		 * Replace the network of this environment, used by the next start() or connect(). Called by the simulation thread,
		 * outside a turn. On the loopback joined without configuration (no connect), a new namespace takes the
		 * environment to the loopback of that namespace at once.
		 * @param p_network The network
		 * @return Success, InvalidConfiguration (invalid namespace) or AlreadyConnected (connected explicitly: disconnect
		 * first)
		 **/
		transport::Result<void> set_network(NetworkConfig p_network);

		/**
		 * Replace the factory that opens the transport of the network (extension point: a transport of your own for a
		 * protocol). An empty factory restores the default one.
		 * @param p_factory The factory
		 **/
		void set_transport_factory(TransportFactory p_factory) { m_transport_factory = std::move(p_factory); }

		/**
		 * Connect the environment through its network (m_network). Without any configuration, start() joins the loopback
		 * of the process in its namespace ("default"): the environments of the process reach each other without connect;
		 * an explicit connection replaces it. With Zenoh, the environment listens on the host and port of its network when
		 * it can, and connects there otherwise. Without protocol this call refuses (InvalidConfiguration).
		 * @return Success, or an error (nothing configured, transport not compiled in, broker unreachable...)
		 **/
		transport::Result<void> connect();

		/**
		 * Connect the environment to a transport built elsewhere: attach an endpoint, announce the
		 * presence of the environment and learn the environments already there.
		 * Called by the simulation thread, outside a turn (before start() or in
		 * turn_finished()). The transport is used alone, without the loopback of the process beside it.
		 * @param p_transport The transport (shared by the environments of the process), in the namespace of the network of
		 * this environment
		 * @param p_config The endpoint configuration (name, capacities, delays)
		 * @return Success, or an error (another namespace, already connected, transport closed...)
		 **/
		transport::Result<void> connect(std::shared_ptr<transport::Transport> p_transport, transport::EndpointConfig p_config = {});

		/**
		 * Disconnect from the transport: flush the pending envelopes, announce the
		 * departure and detach. Called by the simulation thread, outside a turn. The loopback joined without
		 * configuration is left too, and not joined again.
		 * @return Success, or NotConnected
		 **/
		transport::Result<void> disconnect();

		/**
		 * True if connected to a transport (not the loopback joined without configuration).
		 * @return True if connected
		 **/
		[[nodiscard]] bool is_connected() const;

		/**
		 * The other environments known through the transport, or through the loopback joined without configuration
		 * (snapshot of values).
		 * @return The environments, empty offline
		 **/
		[[nodiscard]] std::vector<transport::EnvironmentInfo> environments() const;

		/**
		 * Counters of the transport side of this environment.
		 * @return The statistics, zero offline and on the loopback joined without configuration
		 **/
		[[nodiscard]] transport::Statistics statistics() const;

		/**
		 * Give the agent type T a stable wire name in the catalogue of the process (AgentTypes) and accept it here
		 * when this environment has a list of accepted types. T is built as T(const std::string& name), then
		 * load_state() restores it. Without it, add<T>() already names T automatically and CAM_AGENT_TYPE(T) gives a
		 * stable name to a program that only receives T.
		 * @param p_type_name The wire name of the type (the same on every environment)
		 **/
		template<ConceptAgent T>
		void register_agent_type(const std::string& p_type_name) {
			AgentTypes::add(std::type_index(typeid(T)), p_type_name,
							[](const std::string& p_name) -> AgentPointer { return make_agent<T>(p_name); }, true);
			if (m_accepted_agent_types && std::find(m_accepted_agent_types->begin(), m_accepted_agent_types->end(), p_type_name) == m_accepted_agent_types->end()) {
				m_accepted_agent_types->push_back(p_type_name);
			}
		}

		/**
		 * True if agents of this wire name may arrive here: known by the catalogue and accepted here.
		 * @param p_type_name The wire name
		 * @return True if registered
		 **/
		[[nodiscard]] bool is_agent_type_registered(const std::string& p_type_name) const;

		/**
		 * A method that may be optionally overridden to perform additional
		 * processing after the simulation has finished.
		 **/
		virtual void simulation_finished() {}

		/**
		 * A method that may be optionally overridden to perform additional
		 * processing after a turn of the simulation has finished.
		 * @param p_turn The turn that has just finished
		 **/
		virtual void turn_finished(int) {}

		// Delete copy constructor
		Environment(const Environment&) = delete;

		Environment& operator=(const Environment&) = delete;

	protected:

		/**
		 * Stops the execution of the agent and removes it from the environment. Use
		 * the Remove method instead of Agent.Stop when the decision to stop an agent
		 * does not belong to the agent itself, but to some other agent or to an
		 * external factor. Same rules as remove(const AgentId&); a null agent is ignored.
		 *
		 * @param p_agent The agent to be removed
		 **/
		void remove(const AgentPointer& p_agent);

		/**
		 * Get an agent.
		 * @param p_id Agent ID
		 * @return Agent pointer
		 **/
		AgentPointer get(const AgentId& p_id) const;

		/**
		 * Run one turn.
		 * @param p_turn The current turn
		 **/
		void run_turn(int p_turn);

		/**
		 * Run the turns of start() or continue_simulation(), numbered from 0, with a turn boundary before each one.
		 * @param p_no_turns The maximum number of turns, 0 for no limit
		 **/
		void run_turns(int p_no_turns);

		/**
		 * While no turn may run (held()): apply what arrives and send what is queued, sleeping in between, until a turn
		 * may run or a stop is asked. No turn runs (simulation thread).
		 **/
		void idle();

		/**
		 * True when no turn may run now: no agent while the environment waits for them (m_stop_if_empty false), or a
		 * pause with no turn asked by step().
		 * @return True if the simulation holds
		 **/
		[[nodiscard]] bool held() const;

		/**
		 * Takes the right to run one turn: always without a pause; with one, a turn asked by step(), then counted.
		 * @return True if a turn may run
		 **/
		bool take_turn();

		/**
		 * Wake the environment if it idles (any thread).
		 **/
		void wake() const;

		/**
		 * The nearest deadline the idle environment wakes for: a request from outside, a migration under way, envelopes
		 * held behind a missing sequence.
		 * @return The deadline, or nothing
		 **/
		[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> next_deadline() const;

		//###############################################################
		//	Transport handlers (simulation thread, turn boundary)
		//###############################################################

		/**
		 * Handler called when the connection of the transport changes (connected, lost, recovered).
		 * @param p_event The event
		 **/
		virtual void on_transport_event(transport::TransportEvent) {}

		/**
		 * Handler called when another environment appears on the transport.
		 * @param p_environment The environment
		 **/
		virtual void on_environment_joined(const transport::EnvironmentInfo&) {}

		/**
		 * Handler called when another environment leaves the transport, or when its node dies.
		 * @param p_environment The environment
		 **/
		virtual void on_environment_left(const transport::EnvironmentInfo&) {}

		/**
		 * Handler called when an envelope could not be published at the end of a turn, or when a
		 * migration started here failed (refused, timed out: the agent resumed here).
		 * @param p_error The error
		 **/
		virtual void on_delivery_failure(const transport::Error&) {}

	private:

		/**
		 * The published observables of the other agents that pass the perception filter of an agent, the agents added
		 * and not inserted yet last (Agent::internal_see).
		 * @param p_perceiving_agent Perceiving agent
		 * @return The copies, in the order of the agents
		 **/
		[[nodiscard]] std::vector<cam::ObservablesPointer> get_list_of_observable_agents(const Agent* p_perceiving_agent) const;

		/**
		 * Mark an agent dead (stop or removal), once: it is no longer counted, found by name nor sent to, and the turn
		 * boundary erases it. Called from any thread of a turn.
		 * @param p_agent The agent
		 **/
		void retire(Agent& p_agent);

		/**
		 * Make an agent: one block for the agent and its counter, recycled per thread, unless its type needs more than
		 * the default alignment of new.
		 * @param p_args Arguments of its constructor
		 * @return The agent
		 **/
		template<ConceptAgent T>
		static std::shared_ptr<T> make_agent(auto&& ... p_args) {
			if constexpr (alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
				return std::allocate_shared<T>(RecyclingAllocator<T>(), std::forward<decltype(p_args)>(p_args)...);
			} else {
				return std::make_shared<T>(std::forward<decltype(p_args)>(p_args)...);
			}
		}

		/**
		 * Turn boundary: apply what the transport delivered, then add the new agents
		 * and remove the dead ones (publishing the directory events).
		 **/
		void process_buffers();

		/**
		 * Apply one envelope received from the transport.
		 * @param p_envelope The envelope
		 * @param p_from The endpoint it came through (its presences and directory events update that one)
		 **/
		void apply_incoming(transport::Envelope&& p_envelope, transport::Endpoint& p_from);

		/**
		 * Send a message of an agent by id (see the public send_content): the message keeps the name of its sender.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content
		 * @param p_options Send options (scope, encoding, priority)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_content(const AgentId& p_sender_id, const std::string& p_sender_name,
											 const AgentId& p_receiver_id, MessageContent p_content,
											 const transport::SendOptions& p_options) const;

		/**
		 * Send a message of an agent by name (see the public send_content_by_name): the message keeps the name of its
		 * sender.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_name Name, or fragment of name, of the receivers
		 * @param p_content The content
		 * @param p_is_fragment If true, every agent whose name contains p_receiver_name
		 * @param p_first_only If true, the first matching agent only
		 * @param p_options Send options (scope, encoding, priority)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> send_content_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
													 const std::string& p_receiver_name, MessageContent p_content, bool p_is_fragment,
													 bool p_first_only, const transport::SendOptions& p_options) const;

		/**
		 * Broadcast a message of an agent (see the public broadcast_content): the messages keep the name of their sender.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_content The content
		 * @param p_options Send options (scope, encoding, priority)
		 * @return Success, or NotConnected when the network scope is asked offline
		 **/
		transport::Result<void> broadcast_content(const AgentId& p_sender_id, const std::string& p_sender_name,
												  MessageContent p_content, const transport::SendOptions& p_options) const;

		/**
		 * Register a request from outside the agents under a new reply address.
		 * @param p_timeout How long its reply is awaited
		 * @return The reply address and the future of the reply
		 **/
		std::pair<AgentId, std::future<transport::Result<MessagePointer>>> open_ask(std::chrono::milliseconds p_timeout) const;

		/**
		 * Give a reply to the request waiting at an address, if one waits there.
		 * @param p_sender_id Id of the agent that replies
		 * @param p_sender_name Its name; empty when unknown
		 * @param p_address The reply address
		 * @param p_content The content, moved only when a request waits there
		 * @param p_sender_environment Environment of the agent that replies, when the reply came through the transport
		 * @return True if a request waited there (otherwise a late reply, or an address that is not one)
		 **/
		bool reply_to_ask(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_address,
						  MessageContent& p_content, const std::string& p_sender_environment) const;

		/**
		 * End the request waiting at an address with an error, if one waits there.
		 * @param p_address The reply address
		 * @param p_error The error
		 **/
		void fail_ask(const AgentId& p_address, transport::Error p_error) const;

		/**
		 * End the requests whose deadline has passed with Timeout (turn boundary).
		 **/
		void expire_asks() const;

		/**
		 * End every request still waiting with Cancelled (end of the environment).
		 **/
		void cancel_asks() const;

		/**
		 * Answer a request of the administration channel received at the turn boundary, in the content encoding of the
		 * request (detail/Admin.h).
		 * @param p_reply_to Its sender, the reply address of the request
		 * @param p_request The envelope of the request
		 * @param p_role What it may do: the role of the machine or of the network, by the transport it came through
		 **/
		void answer_admin(const AgentId& p_reply_to, const transport::Envelope& p_request, AdminRole p_role);

		/**
		 * Remember where a sender the directory does not know is reached: the environment its message came from
		 * (turn boundary).
		 * @param p_sender The sender
		 * @param p_environment_id Its environment
		 **/
		void learn_reply_route(const AgentId& p_sender, const std::string& p_environment_id);

		/**
		 * The environment learned for a receiver the directory does not know.
		 * @param p_receiver_id The receiver
		 * @return Its environment, or nothing
		 **/
		[[nodiscard]] std::optional<std::string> reply_route(const AgentId& p_receiver_id) const;

		/**
		 * The living agents whose name matches, in their order, the agents added and not inserted yet last; without the
		 * lock (an agent during a turn, or the simulation thread).
		 * @param p_name The name, or a fragment of it
		 * @param p_is_fragment If true, the names that contain p_name
		 * @param p_first_only If true, the first one only
		 * @return Their ids
		 **/
		[[nodiscard]] std::vector<AgentId> find_agents(const std::string& p_name, bool p_is_fragment, bool p_first_only) const;

		/**
		 * The first living agent whose name matches, in the order of the collection, then of the agents added and not
		 * inserted yet: the one a search finds first and a send with first_only reaches; without the lock.
		 * @param p_name The name, or a fragment of it
		 * @param p_is_fragment If true, the names that contain p_name
		 * @param p_hold Holds the agent when it is added and not inserted yet, as long as the caller uses it
		 * @return The agent, or null
		 **/
		[[nodiscard]] Agent* find_first_agent(const std::string& p_name, bool p_is_fragment, AgentPointer& p_hold) const;

		/**
		 * The name of an agent, added and not inserted yet included; without the lock (an agent during a turn, or the
		 * simulation thread).
		 * @param p_id The agent id
		 * @return The name, or nothing
		 **/
		[[nodiscard]] std::optional<std::string> find_agent_name(const AgentId& p_id) const;

		/**
		 * The number of agents, added and not inserted yet included; without the lock (an agent during a turn, or the
		 * simulation thread).
		 * @return The number of agents
		 **/
		[[nodiscard]] size_t count_agents() const { return m_agent_collection.count(); }

		/**
		 * All the living agents in their order, the agents added and not inserted yet last; without the lock.
		 * @return Their ids
		 **/
		[[nodiscard]] std::vector<AgentId> list_agents() const;

		/**
		 * Deliver a message to a local agent by id; nothing leaves the environment.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content, moved into the message
		 * @param p_sender_environment Origin environment of a message received through the transport
		 * @return True if the agent exists here
		 **/
		bool deliver_local(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_receiver_id,
						   MessageContent p_content, const std::string& p_sender_environment = {}) const;

		/**
		 * Deliver a message to the local agents matching a name or a fragment.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_name Name, or fragment of name, of the receivers
		 * @param p_content The content, copied for every receiver but the last, which takes it
		 * @param p_is_fragment If true, every agent whose name contains p_receiver_name
		 * @param p_first_only If true, the first matching agent only
		 * @param p_sender_environment Origin environment of a message received through the transport
		 * @return True if at least one agent received it
		 **/
		bool deliver_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
							 const std::string& p_receiver_name, MessageContent p_content, bool p_is_fragment, bool p_first_only,
							 const std::string& p_sender_environment = {}) const;

		/**
		 * Deliver a message to every local agent but the sender, unless it asks for its own copy.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_content The content, copied for every receiver but the last, which takes it
		 * @param p_include_sender If true, the sender receives it too
		 * @param p_sender_environment Origin environment of a message received through the transport
		 **/
		void deliver_broadcast(const AgentId& p_sender_id, const std::string& p_sender_name, MessageContent p_content,
							   bool p_include_sender, const std::string& p_sender_environment = {}) const;

		/**
		 * Queue a message for an adapter of this environment, given to it at the turn boundary (any thread).
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the adapter
		 * @param p_content The content, moved into the message
		 * @param p_sender_environment Origin environment of a message received through the transport
		 * @return True if an adapter has that id
		 **/
		bool deliver_to_adapter(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_receiver_id,
								MessageContent& p_content, const std::string& p_sender_environment = {}) const;

		/**
		 * Queue a message for the adapters of a name, or whose name holds a fragment (any thread).
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_name Name, or fragment of name, of the receivers
		 * @param p_content The content, copied for each adapter
		 * @param p_is_fragment If true, every adapter whose name contains p_receiver_name
		 * @param p_first_only If true, the first adapter attached that matches only
		 * @param p_sender_environment Origin environment of a message received through the transport
		 * @return True if at least one adapter received it
		 **/
		bool deliver_to_adapters_by_name(const AgentId& p_sender_id, const std::string& p_sender_name, const std::string& p_receiver_name,
										 const MessageContent& p_content, bool p_is_fragment, bool p_first_only,
										 const std::string& p_sender_environment = {}) const;

		/**
		 * At the turn boundary (simulation thread): announce the adapters attached or detached since the last one, and
		 * give each adapter the messages sent to it, in their order.
		 **/
		void serve_adapters();

		/**
		 * Queue a request for the administration service, sent to its name from this environment (any thread).
		 * @param p_sender_id Id of the sender, where the answer goes
		 * @param p_content The request, moved into the mailbox
		 * @param p_role What the sender may do (admin_role_of())
		 **/
		void deliver_to_admin(const AgentId& p_sender_id, MessageContent p_content, AdminRole p_role) const;

		/**
		 * The role of a sender of this environment in the administration channel: an adapter has the role it was attached
		 * with; an agent, or the program through the functions of the environment, acts.
		 * @param p_sender_id Id of the sender
		 * @return Its role
		 **/
		[[nodiscard]] AdminRole admin_role_of(const AgentId& p_sender_id) const;

		/**
		 * At the turn boundary (simulation thread): answer each request of the mailbox of the administration service, in
		 * their order, to its sender.
		 **/
		void serve_admin();

		/**
		 * The answer of the administration service to a request (turn boundary): what the network and the name ask the
		 * same way.
		 * @param p_content The request: a JSON value, or a text holding one
		 * @param p_role What it may do
		 * @return The answer
		 **/
		json admin_answer(const MessageContent& p_content, AdminRole p_role);

		/**
		 * Do an operation of the administration channel that the role of its asker allows (turn boundary).
		 * @param p_operation The operation
		 * @param p_request The request, checked
		 * @param p_role What the asker may do
		 * @return The answer
		 **/
		json admin_operation(const std::string& p_operation, const json& p_request, AdminRole p_role);

		/**
		 * True if an adapter of this environment has that name, or the administration service has it.
		 * @param p_name The name
		 * @return True if a send to that name from here reaches someone that is not an agent
		 **/
		[[nodiscard]] bool has_named_adapter(const std::string& p_name) const;

		/**
		 * Refuse the name of the administration service for an agent.
		 * @param p_name The name of the agent
		 * @throw std::invalid_argument for "cam-admin"
		 **/
		static void refuse_reserved_name(const std::string& p_name);

		/**
		 * Close and forget every adapter (the end of the environment).
		 **/
		void close_adapters();

		/**
		 * Build a message for a local queue.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content, moved into the message (a reference: one move less per message)
		 * @param p_sender_environment Origin environment of a message received through the transport
		 * @return The message
		 **/
		static MessagePointer make_message(const AgentId& p_sender_id, const std::string& p_sender_name,
										   const AgentId& p_receiver_id, MessageContent&& p_content, const std::string& p_sender_environment);

		//###############################################################
		//	Migration (three steps: offer, accept or reject, commit or abort)
		//###############################################################

		/**
		 * Called by Agent::move from the agent's thread: checks, then queues the move for the end of the turn.
		 * @param p_agent The agent that moves
		 * @param p_environment_id The environment it moves to
		 * @param p_options Send options of the offer
		 * @return Success, or the reason the move is refused
		 **/
		transport::Result<void> request_move(const Agent& p_agent, const std::string& p_environment_id,
											 const transport::SendOptions& p_options);

		/**
		 * End of turn: send an AgentOffer for every move asked during the turn.
		 **/
		void process_move_requests();

		/**
		 * Turn boundary: give up the migrations whose deadline passed (origin: restore; destination: discard),
		 * forget the moved agents past the forwarding grace.
		 **/
		void expire_migrations();

		/**
		 * Queue a control envelope (accept, reject, commit, abort) about a transfer.
		 * @param p_kind The kind of control
		 * @param p_environment_id The environment it goes to
		 * @param p_transfer_id The transfer
		 * @param p_agent_id The agent on the move
		 * @param p_accepted True if the agent is accepted
		 * @param p_reason Why it is refused or abandoned, if it is
		 **/
		void send_control(transport::EnvelopeKind p_kind, const std::string& p_environment_id, const std::string& p_transfer_id,
						  const AgentId& p_agent_id, bool p_accepted, const std::string& p_reason);

		/**
		 * End of a transit without success: the agent runs here again with all its messages.
		 * @param p_transit The transit
		 * @param p_error Why it failed, reported to on_delivery_failure()
		 **/
		void restore_agent(const Transit& p_transit, const transport::Error& p_error);

		/**
		 * Forward to the new host of an agent the messages it received here while leaving.
		 * @param p_agent_id The agent
		 * @param p_host Its new environment
		 * @param p_messages The messages
		 **/
		void forward_messages(const AgentId& p_agent_id, const std::string& p_host, const std::vector<MessagePointer>& p_messages);

		/**
		 * Apply an agent offer: rebuild the agent and accept it, held until its origin commits the move, or refuse it.
		 * @param p_envelope The offer
		 **/
		void apply_agent_offer(const transport::Envelope& p_envelope);

		/**
		 * Apply an answer or a confirmation of a migration (accept, reject, commit, abort).
		 * @param p_envelope The control
		 **/
		void apply_agent_control(const transport::Envelope& p_envelope);

		/**
		 * Queue the presence of this environment (online or offline) for the end of the turn, on every endpoint.
		 * @param p_online True if present
		 **/
		void announce_presence(bool p_online);

		/**
		 * Queue the presence of this environment (online or offline) for the end of the turn, on one endpoint.
		 * @param p_endpoint The endpoint
		 * @param p_online True if present
		 **/
		void announce_presence(transport::Endpoint& p_endpoint, bool p_online);

		/**
		 * Queue a directory event about a local agent for the end of the turn.
		 * @param p_event What happened to the agent
		 * @param p_agent_id The agent
		 * @param p_agent_name Its name
		 **/
		void announce_agent(transport::DirectoryEventKind p_event, const AgentId& p_agent_id, const std::string& p_agent_name);

		/**
		 * Queue a directory event for the end of the turn, on every endpoint.
		 * @param p_event The event
		 **/
		void publish_directory(const transport::DirectoryEvent& p_event);

		/**
		 * The endpoint that reaches an environment: the loopback of the process when it knows it, the transport otherwise.
		 * @param p_environment_id The environment
		 * @return The endpoint
		 **/
		[[nodiscard]] transport::Endpoint& endpoint_for(const std::string& p_environment_id) const;

		/**
		 * True if an endpoint of this environment knows that environment.
		 * @param p_environment_id The environment
		 * @return True if known
		 **/
		[[nodiscard]] bool knows_environment(const std::string& p_environment_id) const;

		/**
		 * Join, next to a network transport, the loopback of its namespace, hidden; without it, the environment keeps its
		 * network transport alone.
		 * @param p_namespace The namespace of the network transport
		 * @param p_config The endpoint configuration of that connection
		 **/
		void join_loopback_beside(const std::string& p_namespace, const transport::EndpointConfig& p_config);

		/**
		 * Attach an endpoint to a transport, announce the presence of the environment and learn the environments already
		 * there; an explicit connection replaces the loopback joined without configuration, which comes back if it fails.
		 * @param p_transport The transport
		 * @param p_config The endpoint configuration
		 * @param p_implicit True for the loopback joined without configuration (set with the endpoint, under the same lock)
		 * @return Success, or an error (already connected, null or closed transport...)
		 **/
		transport::Result<void> attach_transport(std::shared_ptr<transport::Transport> p_transport, transport::EndpointConfig p_config,
												 bool p_implicit = false);

		/**
		 * Connect through the network of this environment: the URL of its protocol, its meeting point and its namespace,
		 * then the loopback of that namespace beside a network transport.
		 * @return Success, or an error
		 **/
		transport::Result<void> connect_network();

		/**
		 * Open a transport for a URL built from the network, through the factory of this environment when it has one.
		 * @param p_url The URL
		 * @return The open transport, or an error
		 **/
		[[nodiscard]] transport::Result<std::shared_ptr<transport::Transport>> open_transport(const std::string& p_url) const;

		/**
		 * The configuration of a transport built from the network: namespace, codec, credentials and TLS.
		 * @return The configuration
		 **/
		[[nodiscard]] transport::TransportConfig transport_config() const;

		/**
		 * True if the changes of the agents are announced: on a transport, or on the loopback joined without
		 * configuration once another environment is there (a newcomer learns the agents from the presence answered to it).
		 * @return True if announced
		 **/
		[[nodiscard]] bool announces_agents() const;

		/**
		 * Join the loopback of the process (namespace "default") without configuration, hidden; an environment that cannot
		 * join stays alone, as offline.
		 **/
		void join_loopback();

		/**
		 * Leave the transport: migrations given up, departure announced, endpoint detached.
		 * @return Success, or the error of the detach
		 **/
		transport::Result<void> detach_endpoint();

		/**
		 * True if the environment has an endpoint, the loopback joined without configuration included.
		 * @return True if it has one
		 **/
		[[nodiscard]] bool has_endpoint() const { return m_endpoint != nullptr; }

		/**
		 * True offline: no endpoint, or alone on the loopback joined without configuration, which then answers as
		 * offline (NotConnected for the network scope and a move).
		 * @return True if offline
		 **/
		[[nodiscard]] bool is_offline() const;

		/**
		 * Publish the queued envelopes and report the failures to on_delivery_failure().
		 **/
		void flush_outbox();

		/**
		 * Queue a message envelope carrying already encoded bytes.
		 * @param p_endpoint The endpoint that sends it
		 * @param p_address The destination
		 * @param p_target_kind Kind of target
		 * @param p_target_id Id of the target agent (TargetKind::Id)
		 * @param p_target_name Name or fragment of the targets (TargetKind::Name, Fragment)
		 * @param p_first_only If true, the first matching agent only
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_content The encoded content
		 * @param p_content_encoding Its encoding
		 * @param p_options Send options (scope, encoding, priority)
		 * @param p_origin_environment Environment whose agent emitted the message, when this one forwards it
		 * @return Success, OutboxFull or NotAttached
		 **/
		transport::Result<void> enqueue_message(transport::Endpoint& p_endpoint, const transport::Address& p_address, transport::TargetKind p_target_kind,
												const std::string& p_target_id, const std::string& p_target_name, bool p_first_only,
												const std::string& p_sender_id, const std::string& p_sender_name, std::vector<std::uint8_t> p_content,
												ContentEncoding p_content_encoding, const transport::SendOptions& p_options,
												const std::string& p_origin_environment = {}) const;

		/**
		 * Encode a content for the wire and queue its envelope.
		 * @param p_endpoint The endpoint that sends it
		 * @param p_address The destination
		 * @param p_target_kind Kind of target
		 * @param p_target_id Id of the target agent (TargetKind::Id)
		 * @param p_target_name Name or fragment of the targets (TargetKind::Name, Fragment)
		 * @param p_first_only If true, the first matching agent only
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_content The content
		 * @param p_options Send options (scope, encoding, priority)
		 * @param p_origin_environment Environment whose agent emitted the message, when this one forwards it
		 * @return Success, a validation error of the content, OutboxFull or NotAttached
		 **/
		transport::Result<void> enqueue_content(transport::Endpoint& p_endpoint, const transport::Address& p_address, transport::TargetKind p_target_kind,
												const std::string& p_target_id, const std::string& p_target_name, bool p_first_only,
												const std::string& p_sender_id, const std::string& p_sender_name, const MessageContent& p_content,
												const transport::SendOptions& p_options, const std::string& p_origin_environment = {}) const;
	};

	// Environment pointer
	//using EnvironmentPointer = std::shared_ptr<Environment>;
} // namespace cam
