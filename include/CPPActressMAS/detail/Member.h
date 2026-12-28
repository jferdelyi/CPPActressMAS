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
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <CPPActressMAS/Adapter.h>
#include <CPPActressMAS/AdminRights.h>
#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/NetworkConfig.h>
#include <CPPActressMAS/detail/Correspondents.h>
#include <CPPActressMAS/transport/Endpoint.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	class Client;

	/**
	 * What only the host of a member of the namespace knows: its agents, its migrations, its hooks, and how its adapters
	 * act. An environment is one, a client another.
	 **/
	class MemberHost {
	public:
		/**
		 * Default destructor.
		 **/
		virtual ~MemberHost() = default;

		/**
		 * Apply an envelope the member does not handle itself: a message, a step of a migration (turn boundary).
		 * @param p_envelope The envelope
		 * @param p_from The endpoint it came through
		 **/
		virtual void apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from) = 0;

		/**
		 * The agents announced in an online presence of the member, before its adapters.
		 * @param p_agents Filled with their ids and names
		 **/
		virtual void list_present_agents(std::vector<std::pair<std::string, std::string>>& p_agents) const = 0;

		/**
		 * Called before the member leaves its transports: what cannot survive them ends here.
		 **/
		virtual void before_detach() = 0;

		/**
		 * Send a content for an adapter of the member, by id (AdapterContext::send).
		 * @param p_adapter_id Id of the adapter
		 * @param p_adapter_name Name of the adapter
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content
		 * @return Success, or the error of the send
		 **/
		virtual Result<void> adapter_send(const AgentId& p_adapter_id, const std::string& p_adapter_name,
										  const AgentId& p_receiver_id, MessageContent p_content) = 0;

		/**
		 * Make a request of an adapter of the member to its host, without an answer (AdapterContext::tell).
		 * @param p_adapter_id Id of the adapter
		 * @param p_adapter_name Name of the adapter
		 * @param p_role What the requests of the adapter to the administration channel may do
		 * @param p_request The name of the request
		 * @param p_content What comes with it
		 * @return Success, or UnknownDestination
		 **/
		virtual Result<void> adapter_tell(const AgentId& p_adapter_id, const std::string& p_adapter_name,
										  AdminRole p_role, const std::string& p_request, MessageContent p_content) = 0;

		/**
		 * Make a request of an adapter of the member to its host (AdapterContext::ask).
		 * @param p_role What the requests of the adapter to the administration channel may do
		 * @param p_request The name of the request
		 * @param p_content What comes with it
		 * @param p_timeout How long the answer is awaited
		 * @return The answer, or an error
		 **/
		virtual FutureReply adapter_ask(AdminRole p_role, const std::string& p_request, MessageContent p_content,
										std::chrono::milliseconds p_timeout) = 0;

		/**
		 * True if an agent of the host awaits the reply to a question at that address (Agent::ask).
		 * @param p_address The address
		 * @return True if one does
		 **/
		[[nodiscard]] virtual bool is_question(const AgentId& p_address) const = 0;

		/**
		 * True if an agent of the host is open to the outside (Environment::make_public).
		 * @param p_agent_id The agent
		 * @return True if it is
		 **/
		[[nodiscard]] virtual bool is_public(const AgentId& p_agent_id) const = 0;

		/**
		 * Handler called when the connection of the transport changes (connected, lost, recovered).
		 * @param p_event The event
		 **/
		virtual void on_transport_event(TransportEvent p_event) = 0;

		/**
		 * Handler called when another environment appears on the transport.
		 * @param p_environment The environment
		 **/
		virtual void on_environment_joined(const EnvironmentInfo& p_environment) = 0;

		/**
		 * Handler called when another environment leaves the transport, or when its node dies.
		 * @param p_environment The environment
		 **/
		virtual void on_environment_left(const EnvironmentInfo& p_environment) = 0;

		/**
		 * Handler called when an envelope could not be published.
		 * @param p_error The error
		 **/
		virtual void on_delivery_failure(const Error& p_error) = 0;
	};

	/**
	 * A host without agents, nor handlers: it answers for them all, so that a host of this kind writes only what it does. A
	 * question about the agents is added to MemberHost with its answer here.
	 **/
	class AgentlessHost : public MemberHost {
	public:
		/**
		 * No agent: the presence lists the adapters only.
		 **/
		void list_present_agents(std::vector<std::pair<std::string, std::string>>&) const override {}

		/**
		 * Nothing ends with the transports but the requests, which the member keeps.
		 **/
		void before_detach() override {}

		/**
		 * No agent.
		 **/
		[[nodiscard]] bool is_question(const AgentId&) const override { return false; }

		/**
		 * No agent.
		 **/
		[[nodiscard]] bool is_public(const AgentId&) const override { return false; }

		/**
		 * No handler.
		 **/
		void on_transport_event(TransportEvent) override {}

		/**
		 * No handler.
		 **/
		void on_environment_joined(const EnvironmentInfo&) override {}

		/**
		 * No handler.
		 **/
		void on_environment_left(const EnvironmentInfo&) override {}

		/**
		 * No handler: a failed publication is counted by the endpoint.
		 **/
		void on_delivery_failure(const Error&) override {}
	};

	/**
	 * A member of the namespace: it joins the namespace of its network through its endpoints (the loopback of the process
	 * beside a network), announces its presence, asks, and carries adapters. What only its host knows, it asks it through
	 * MemberHost. Its host ends it in its own destructor (close_adapters(), cancel_asks(), disconnect()), while the hooks
	 * still reach it.
	 **/
	class Member final {
		friend Environment;
		friend Client;

	public:
		/**
		 * Builds the transport of the network from its URL and its configuration (see Environment::TransportFactory).
		 **/
		using TransportFactory = std::function<Result<std::shared_ptr<transport::Transport>>(
			const std::string& p_url, transport::TransportConfig p_config)>;

	protected:
		/**
		 * A request from outside the agents (ask), waiting for its reply under its reply address.
		 **/
		struct PendingAsk {
			/**
			 * Resolved by the reply, the deadline or the end of the member.
			 **/
			std::promise<Result<MessagePointer>> m_promise;

			/**
			 * When the request fails without a reply.
			 **/
			std::chrono::steady_clock::time_point m_deadline;

			/**
			 * The other environment asked, which signs its answers itself; empty for a request made here.
			 **/
			std::string m_environment;
		};

		/**
		 * Where to reach a sender the directory does not know.
		 **/
		struct ReplyRoute {
			/**
			 * The environment its last message came from.
			 **/
			std::string m_environment;

			/**
			 * True when it made a request, whose answer the environment signs in the place of its agent.
			 **/
			bool m_is_request;
		};

		/**
		 * An adapter attached to the member: its id and name, the messages sent to it until the turn boundary, and the
		 * context it acts through (docs/ADAPTERS.md).
		 **/
		class AdapterSlot final : public AdapterContext {
		public:
			/**
			 * A slot for an adapter.
			 * @param p_member The member it is attached to
			 * @param p_adapter The adapter
			 * @param p_id Its id
			 **/
			AdapterSlot(Member& p_member, std::shared_ptr<Adapter> p_adapter, const AgentId& p_id);

			[[nodiscard]] const AgentId& id() const override;
			[[nodiscard]] const std::string& name() const override;
			Result<void> send(const AgentId& p_receiver_id, Content p_content) override;
			Result<void> tell(const std::string& p_request, Content p_content,
							  const std::string& p_environment) override;
			[[nodiscard]] FutureReply ask(const std::string& p_request, Content p_content,
										  std::chrono::milliseconds p_timeout,
										  const std::string& p_environment) override;

			/**
			 * The member it is attached to.
			 **/
			Member& m_member;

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
			 * What its requests to the administration channel may do, given to attach().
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
		 * Its host.
		 **/
		MemberHost& m_host;

		/**
		 * Unique id of the member (UUID), the same online and offline.
		 **/
		std::string m_id;

		/**
		 * What it announces itself as: an environment or a client.
		 **/
		PresenceKind m_kind;

		/**
		 * Guards m_endpoint and m_loopback_endpoint: swapped under the exclusive lock, read by the sends of other threads
		 * under the shared one. The lock of the host, taken by its sends anyway (the lock of the agents of an environment).
		 **/
		std::shared_mutex& m_guard;

		/**
		 * Side of this member on its transport; null while offline.
		 **/
		std::unique_ptr<transport::Endpoint> m_endpoint;

		/**
		 * Loopback of the process next to a network transport opened without a factory (same namespace): the environments
		 * of the process are reached through it, the network serves the others; null otherwise.
		 **/
		std::unique_ptr<transport::Endpoint> m_loopback_endpoint;

		/**
		 * Network of this member: protocol, meeting point and namespace.
		 **/
		NetworkConfig m_network;

		/**
		 * Factory that opens the transport of the network (empty: the default one).
		 **/
		TransportFactory m_transport_factory;

		/**
		 * Connection asked by the network (a protocol), made at the first start of the host; dropped once connected or
		 * after an explicit disconnect().
		 **/
		bool m_connect_on_start = false;

		/**
		 * True while the endpoint is the loopback joined without configuration: hidden from is_connected() and
		 * statistics(), replaced by any explicit connection.
		 **/
		bool m_implicit_loopback = false;

		/**
		 * The loopback of the process is joined at the start of the host when nothing is configured; dropped after an
		 * explicit disconnect().
		 **/
		bool m_join_loopback_on_start = true;

		/**
		 * Endpoint configuration of that connection.
		 **/
		EndpointConfig m_endpoint_config;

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
		 * Where to reach a sender the directory does not know (the reply address of a request from outside the agents).
		 **/
		std::unordered_map<AgentId, ReplyRoute> m_reply_routes;

		/**
		 * The senders of m_reply_routes in the order they were learned: past REPLY_ROUTES, the oldest is forgotten.
		 **/
		std::deque<AgentId> m_reply_route_order;

		/**
		 * The adapters of the clients the agents wrote to: only those may write to them.
		 **/
		mutable detail::Correspondents m_correspondents;

		/**
		 * True while the host sleeps until something arrives (see wait()).
		 **/
		mutable std::atomic<bool> m_idle{false};

		/**
		 * Guards m_wake_pending.
		 **/
		mutable std::mutex m_idle_mutex;

		/**
		 * Wakes the idle host.
		 **/
		mutable std::condition_variable m_idle_condition;

		/**
		 * Something arrived since the idle host last looked.
		 **/
		mutable bool m_wake_pending = false;

		/**
		 * Guards m_joins.
		 **/
		mutable std::mutex m_joins_mutex;

		/**
		 * Wakes the threads that wait for an environment (wait_for_environment()).
		 **/
		mutable std::condition_variable m_joins_condition;

		/**
		 * How many times an environment came online.
		 **/
		std::uint64_t m_joins = 0;

		/**
		 * Pace of the drains of an idle host while an endpoint holds envelopes behind a missing sequence: they are given
		 * out after EndpointConfig::m_reorder_turns drains, as between turns.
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

	public:
		/**
		 * A member of the namespace, offline.
		 * @param p_host Its host
		 * @param p_guard The lock of the host that guards the endpoints
		 * @param p_network Its network
		 * @param p_endpoint_config The endpoint configuration of its connections
		 * @param p_kind What it announces itself as
		 * @throw std::invalid_argument for an invalid namespace ([a-z0-9-]{1,32})
		 **/
		Member(MemberHost& p_host, std::shared_mutex& p_guard, NetworkConfig p_network,
			   EndpointConfig p_endpoint_config, PresenceKind p_kind);

		/**
		 * Build a message for a local queue.
		 * @param p_sender_id Id of the sending agent
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content, moved into the message (a reference: one move less per message)
		 * @param p_origin Where a message received through the transport comes from, and the conversation of the message
		 * @return The message
		 **/
		static MessagePointer make_message(const AgentId& p_sender_id, const std::string& p_sender_name,
										   const AgentId& p_receiver_id, MessageContent&& p_content,
										   Message::Origin p_origin) {
			// The message carries its counter, and its block is recycled by the thread that drops the last pointer
			return MessagePointer(
				new Message(Message::Key(), p_sender_id, p_sender_name, p_receiver_id, std::move(p_content), p_origin));
		}

		/**
		 * What accompanies a message sent to somebody of this member.
		 * @param p_options Options of the send, alive as long as the result
		 * @return Its conversation, if it has one
		 **/
		static Message::Origin origin_of(const SendOptions& p_options) {
			Message::Origin l_origin;
			if (!p_options.m_conversation_id.empty()) [[unlikely]] {
				l_origin.m_conversation_id = &p_options.m_conversation_id;
			}
			return l_origin;
		}

		//###############################################################
		//	Joining the namespace
		//###############################################################

		/**
		 * Connect through the network (see Environment::connect()).
		 * @return Success, or an error
		 **/
		Result<void> connect();

		/**
		 * Connect to a transport built elsewhere (see Environment::connect(transport, config)).
		 * @param p_transport The transport, in the namespace of the network of this member
		 * @param p_config The endpoint configuration
		 * @return Success, or an error
		 **/
		Result<void> connect(std::shared_ptr<transport::Transport> p_transport, EndpointConfig p_config);

		/**
		 * Replace the network, used by the next connection (see Environment::set_network()).
		 * @param p_network The network
		 * @return Success, InvalidConfiguration or AlreadyConnected
		 **/
		Result<void> set_network(NetworkConfig p_network);

		/**
		 * Leave the transport (see Environment::disconnect()).
		 * @return Success, or NotConnected
		 **/
		Result<void> disconnect();

		/**
		 * True if connected to a transport (not the loopback joined without configuration) whose connection is up.
		 * @return True if connected
		 **/
		[[nodiscard]] bool is_connected() const;

		/**
		 * The other environments known through the transport, or through the loopback joined without configuration
		 * (snapshot of values): the clients are left out.
		 * @return The environments, empty offline
		 **/
		[[nodiscard]] std::vector<EnvironmentInfo> environments() const;

		/**
		 * Find another environment that is online, by its name.
		 * @param p_name The name
		 * @return Its id, or nothing
		 **/
		[[nodiscard]] std::optional<std::string> find_environment(const std::string& p_name) const;

		/**
		 * Wait for another environment to be online, from a thread that does not run the host.
		 * @param p_name The name
		 * @param p_timeout How long to wait at most
		 * @return Its id, or nothing after the delay
		 **/
		[[nodiscard]] std::optional<std::string> wait_for_environment(const std::string& p_name,
																	  std::chrono::milliseconds p_timeout) const;

		/**
		 * Counters of the transport side of this member: its transport and, beside a network, the loopback of the
		 * process.
		 * @return The statistics, zero offline and on the loopback joined without configuration
		 **/
		[[nodiscard]] Statistics statistics() const;

		/**
		 * Connect through the network of this member: the URL of its protocol, its meeting point and its namespace,
		 * then the loopback of that namespace beside a network transport.
		 * @return Success, or an error
		 **/
		Result<void> connect_network();

		/**
		 * Open the transport of the network of this member.
		 * @return The open transport, or an error (no protocol to connect to included)
		 **/
		[[nodiscard]] Result<std::shared_ptr<transport::Transport>> open_network() const;

		/**
		 * Open a Zenoh transport that listens on a meeting point, or connects there when it is taken.
		 * @param p_meeting_point The host and the port
		 * @return The open transport, or an error
		 **/
		[[nodiscard]] Result<std::shared_ptr<transport::Transport>>
		open_zenoh(const std::string& p_meeting_point) const;

		/**
		 * Open a transport for a URL built from the network, through the factory of this member when it has one.
		 * @param p_url The URL
		 * @return The open transport, or an error
		 **/
		[[nodiscard]] Result<std::shared_ptr<transport::Transport>> open_transport(const std::string& p_url) const;

		/**
		 * The configuration of a transport built from the network: namespace, codec, credentials and TLS.
		 * @return The configuration
		 **/
		[[nodiscard]] transport::TransportConfig transport_config() const;

		/**
		 * Attach an endpoint to a transport, announce the presence of the member and learn the environments already
		 * there; an explicit connection replaces the loopback joined without configuration, which comes back if it fails.
		 * @param p_transport The transport
		 * @param p_config The endpoint configuration
		 * @param p_implicit True for the loopback joined without configuration (set with the endpoint, under the same lock)
		 * @return Success, or an error (already connected, null or closed transport...)
		 **/
		Result<void> attach_transport(std::shared_ptr<transport::Transport> p_transport, EndpointConfig p_config,
									  bool p_implicit = false);

		/**
		 * Join the loopback of the process (namespace "default") without configuration, hidden; a member that cannot
		 * join (its namespace opened with another codec) stays alone, as offline, and reports why to
		 * MemberHost::on_delivery_failure().
		 **/
		void join_loopback();

		/**
		 * Join, next to a network transport, the loopback of its namespace with the codec of the network, hidden;
		 * without it (a loopback of the namespace opened with another codec), the member keeps its network transport
		 * alone and reports why to MemberHost::on_delivery_failure().
		 * @param p_namespace The namespace of the network transport
		 * @param p_config The endpoint configuration of that connection
		 **/
		void join_loopback_beside(const std::string& p_namespace, const EndpointConfig& p_config);

		/**
		 * Leave the transport: what the host cannot keep ends (MemberHost::before_detach()), departure announced,
		 * endpoints detached.
		 * @return Success, or the error of the detach
		 **/
		Result<void> detach_endpoint();

		/**
		 * True if the changes of the agents are announced: on a transport, or on the loopback joined without
		 * configuration once another environment is there (a newcomer learns the agents from the presence answered to it).
		 * @return True if announced
		 **/
		[[nodiscard]] bool announces_agents() const;

		/**
		 * True offline: no endpoint, or alone on the loopback joined without configuration, which then answers as
		 * offline (NotConnected for the network scope and a move).
		 * @return True if offline
		 **/
		[[nodiscard]] bool is_offline() const;

		/**
		 * Publish the queued envelopes and report the failures to MemberHost::on_delivery_failure().
		 **/
		void flush_outbox();

		/**
		 * The endpoint that reaches an environment: the loopback of the process when it knows it, the transport otherwise.
		 * @param p_environment_id The environment
		 * @return The endpoint
		 **/
		[[nodiscard]] transport::Endpoint& endpoint_for(const std::string& p_environment_id) const;

		/**
		 * True if that environment, known here, is one of this library: it answers requests and takes agents. A container
		 * of ActressMAS in C# only exchanges messages.
		 * @param p_environment_id The environment
		 * @return True if it is
		 **/
		[[nodiscard]] bool is_full_environment(const std::string& p_environment_id) const;

		/**
		 * True if an endpoint of this member knows that environment, or that client: the route to it.
		 * @param p_environment_id The environment
		 * @return True if known
		 **/
		[[nodiscard]] bool knows_environment(const std::string& p_environment_id) const;

		/**
		 * True if that member of the namespace is a client known online: reached by its replies and its adapters only.
		 * @param p_member_id The member
		 * @return True for a client
		 **/
		[[nodiscard]] bool is_client(const std::string& p_member_id) const;

		//###############################################################
		//	Presence and directory
		//###############################################################

		/**
		 * Queue the presence of this member (online or offline) for the end of the turn, on every endpoint.
		 * @param p_online True if present
		 **/
		void announce_presence(bool p_online);

		/**
		 * Queue the presence of this member (online or offline) for the end of the turn, on one endpoint: the agents of
		 * its host, then its adapters, reachable as agents.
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
		void announce_agent(transport::DirectoryEventKind p_event, const AgentId& p_agent_id,
							const std::string& p_agent_name);

		/**
		 * Queue a directory event for the end of the turn, on every endpoint.
		 * @param p_event The event
		 **/
		void publish_directory(const transport::DirectoryEvent& p_event);

		/**
		 * Turn boundary, connected: the events of the transport, then what the loopback and the network delivered, each
		 * envelope applied once.
		 **/
		void apply_incoming();

		/**
		 * Apply one envelope received from the transport: a presence or a directory event here, the rest by the host.
		 * @param p_envelope The envelope
		 * @param p_from The endpoint it came through (its presences and directory events update that one)
		 **/
		void apply_incoming(transport::Envelope&& p_envelope, transport::Endpoint& p_from);

		/**
		 * Apply a presence: an environment or a client that joins or leaves, or a node whose death takes those it hosted.
		 * @param p_presence The presence
		 * @param p_from The endpoint it came through
		 **/
		void apply_presence(const transport::Presence& p_presence, transport::Endpoint& p_from);

		/**
		 * Apply a directory event: where an agent of another environment is.
		 * @param p_event The event
		 * @param p_from The endpoint it came through
		 **/
		void apply_directory(const transport::DirectoryEvent& p_event, transport::Endpoint& p_from);

		//###############################################################
		//	Sends and requests
		//###############################################################

		/**
		 * Send a content by id to a receiver the host does not have: an adapter of this member, the reply address of a
		 * request made here, or an agent of another environment. Under the shared lock of m_guard.
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content, moved only to an adapter or a request
		 * @param p_options Send options (scope, encoding)
		 * @return Success, or UnknownDestination, or the error of the transport
		 **/
		Result<void> send(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_receiver_id,
						  MessageContent& p_content, const SendOptions& p_options) const;

		/**
		 * Send a message of network scope (by name, by fragment, broadcast) to the other environments: those of the
		 * process through the loopback, the others through the network. Under the shared lock of m_guard.
		 * @param p_target_kind Name, Fragment or Broadcast
		 * @param p_receiver_name Name or fragment of the receivers; empty for a broadcast
		 * @param p_first_only If true, the first matching agent only
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_content The content
		 * @param p_options Send options (scope, encoding)
		 * @return Success, NotConnected offline, or the error of the transport
		 **/
		Result<void> send_to_network(transport::TargetKind p_target_kind, const std::string& p_receiver_name,
									 bool p_first_only, const AgentId& p_sender_id, const std::string& p_sender_name,
									 const MessageContent& p_content, const SendOptions& p_options) const;

		/**
		 * Ask another environment through the administration channel (see Environment::ask_environment()).
		 * @param p_environment_id The environment asked
		 * @param p_request The request
		 * @param p_timeout How long the answer is awaited
		 * @param p_options Send options
		 * @return The answer, or an error
		 **/
		[[nodiscard]] FutureReply ask_environment(const std::string& p_environment_id, json p_request,
												  std::chrono::milliseconds p_timeout,
												  const SendOptions& p_options) const;

		/**
		 * The mark, in place of the name of a target, of a message that refuses a request: its content is the code of the
		 * error.
		 **/
		static constexpr const char* REFUSED = "cam-refused";

		/**
		 * The sender of the answers an environment gives itself.
		 **/
		static constexpr const char* ENVIRONMENT_SENDER = "cam-environment";

		/**
		 * Ask another environment one of the requests it answers (see Client::ask()).
		 * @param p_environment The environment, by its id or its name
		 * @param p_request The name of the request
		 * @param p_content What comes with it
		 * @param p_timeout How long the answer is awaited
		 * @return The answer, or an error
		 **/
		[[nodiscard]] FutureReply ask_request(const std::string& p_environment, const std::string& p_request,
											  const MessageContent& p_content,
											  std::chrono::milliseconds p_timeout) const;

		/**
		 * Send a request to another environment, taken without the lock of m_guard.
		 * @param p_sender_id The address of the answer, or the adapter that tells it
		 * @param p_sender_name The name of that adapter; empty otherwise
		 * @param p_environment The environment, by its id or its name
		 * @param p_request The name of the request
		 * @param p_content What comes with it
		 * @param p_is_answered False when no answer is awaited
		 * @return Success, UnknownDestination, or the error of the transport
		 **/
		Result<void> send_request(const AgentId& p_sender_id, const std::string& p_sender_name,
								  const std::string& p_environment, const std::string& p_request,
								  const MessageContent& p_content, bool p_is_answered) const;

		/**
		 * Tell another member that its request is refused (turn boundary).
		 * @param p_address The address of the answer
		 * @param p_member_id The member that asked
		 * @param p_code Why
		 **/
		void refuse_request(const AgentId& p_address, const std::string& p_member_id, ErrorCode p_code) const;

		/**
		 * End a request made here that another environment refused (turn boundary).
		 * @param p_envelope The message
		 * @return False when the message is not a refusal
		 **/
		bool take_refusal(const transport::Envelope& p_envelope) const;

		/**
		 * True when a message comes from a client that no agent called: it aims at an agent by itself, which nothing
		 * outside the agents may do.
		 * @param p_envelope The message
		 * @return True when it must be refused
		 **/
		[[nodiscard]] bool is_uninvited(const transport::Envelope& p_envelope) const;

		/**
		 * Register a request from outside the agents under a new reply address.
		 * @param p_timeout How long its reply is awaited
		 * @return The reply address and the future of the reply
		 **/
		std::pair<AgentId, FutureReply> open_ask(std::chrono::milliseconds p_timeout) const;

		/**
		 * True when what an agent answers leaves in the name of its environment, for the outside to learn neither its id
		 * nor its name. The environment, its administration service and an agent open to the outside sign their own.
		 * @param p_sender_id Id of the sender
		 * @return True if the environment signs in its place
		 **/
		[[nodiscard]] bool is_hidden(const AgentId& p_sender_id) const;

		/**
		 * The name of an environment of the namespace, this one included; without m_guard, which the caller holds.
		 * @param p_environment_id Its id; empty for this one
		 * @return Its name; empty when unknown
		 **/
		[[nodiscard]] std::string environment_name(const std::string& p_environment_id) const;

		/**
		 * Give a reply to the request waiting at an address, if one waits there, signed by the environment of the agent
		 * that replies.
		 * @param p_sender_id Id of the agent that replies
		 * @param p_sender_name Its name; empty when unknown
		 * @param p_address The reply address
		 * @param p_content The content, moved only when a request waits there
		 * @param p_origin Environment of the agent that replies, when the reply came through the transport
		 * @return True if a request waited there (otherwise a late reply, or an address that is not one)
		 **/
		bool reply_to_ask(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_address,
						  MessageContent& p_content, Message::Origin p_origin) const;

		/**
		 * End the request waiting at an address with an error, if one waits there.
		 * @param p_address The reply address
		 * @param p_error The error
		 **/
		void fail_ask(const AgentId& p_address, Error p_error) const;

		/**
		 * End the requests whose deadline has passed with Timeout (turn boundary).
		 **/
		void expire_asks() const;

		/**
		 * End every request still waiting with Cancelled (end of the host).
		 **/
		void cancel_asks() const;

		/**
		 * Remember where a sender the directory does not know is reached: the environment its message came from
		 * (turn boundary).
		 * @param p_sender The sender
		 * @param p_environment_id Its environment
		 * @param p_is_request True when it makes a request
		 **/
		void learn_reply_route(const AgentId& p_sender, const std::string& p_environment_id, bool p_is_request = false);

		/**
		 * The route learned for a receiver the directory does not know.
		 * @param p_receiver_id The receiver
		 * @return Its route, or nothing
		 **/
		[[nodiscard]] std::optional<ReplyRoute> reply_route(const AgentId& p_receiver_id) const;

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
		 * @param p_options Send options (scope, encoding)
		 * @param p_origin_environment Environment whose agent emitted the message, when this one forwards it
		 * @param p_priority Priority of the envelope, that of the one it forwards (reserved, 0 today)
		 * @return Success, OutboxFull or NotAttached
		 **/
		Result<void> enqueue_message(transport::Endpoint& p_endpoint, const transport::Address& p_address,
									 transport::TargetKind p_target_kind, const std::string& p_target_id,
									 const std::string& p_target_name, bool p_first_only,
									 const std::string& p_sender_id, const std::string& p_sender_name,
									 std::vector<std::uint8_t> p_content, ContentEncoding p_content_encoding,
									 const SendOptions& p_options, const std::string& p_origin_environment = {},
									 std::uint32_t p_priority = 0) const;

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
		 * @param p_options Send options (scope, encoding)
		 * @param p_origin_environment Environment whose agent emitted the message, when this one forwards it
		 * @return Success, a validation error of the content, OutboxFull or NotAttached
		 **/
		Result<void> enqueue_content(transport::Endpoint& p_endpoint, const transport::Address& p_address,
									 transport::TargetKind p_target_kind, const std::string& p_target_id,
									 const std::string& p_target_name, bool p_first_only,
									 const std::string& p_sender_id, const std::string& p_sender_name,
									 const MessageContent& p_content, const SendOptions& p_options,
									 const std::string& p_origin_environment = {}) const;

		//###############################################################
		//	Adapters
		//###############################################################

		/**
		 * Attach an adapter (see Environment::attach()).
		 * @param p_adapter The adapter
		 * @param p_role What its requests to the administration channel may do
		 * @return Its id, or an error
		 **/
		Result<AgentId> attach(std::shared_ptr<Adapter> p_adapter, AdminRole p_role);

		/**
		 * Detach an adapter (see Environment::detach()).
		 * @param p_name The name of the adapter
		 * @return Success, or NotAttached when no adapter has that name
		 **/
		Result<void> detach(const std::string& p_name);

		/**
		 * Queue a message for an adapter of this member, given to it at the turn boundary (any thread).
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the adapter
		 * @param p_content The content, moved into the message
		 * @param p_origin Where a message received through the transport comes from, and the conversation of the message
		 * @return True if an adapter has that id
		 **/
		bool deliver_to_adapter(const AgentId& p_sender_id, const std::string& p_sender_name,
								const AgentId& p_receiver_id, MessageContent& p_content,
								Message::Origin p_origin = {}) const;

		/**
		 * Queue a message for the adapters of a name, or whose name holds a fragment (any thread).
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_name Name, or fragment of name, of the receivers
		 * @param p_content The content, copied for each adapter
		 * @param p_is_fragment If true, every adapter whose name contains p_receiver_name
		 * @param p_first_only If true, the first adapter attached that matches only
		 * @param p_origin Where a message received through the transport comes from, and the conversation of the message
		 * @return True if at least one adapter received it
		 **/
		bool deliver_to_adapters_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
										 const std::string& p_receiver_name, const MessageContent& p_content,
										 bool p_is_fragment, bool p_first_only, Message::Origin p_origin = {}) const;

		/**
		 * True if an adapter of this member has that name.
		 * @param p_name The name
		 * @return True if attached
		 **/
		[[nodiscard]] bool has_named_adapter(const std::string& p_name) const;

		/**
		 * The role an adapter was attached with.
		 * @param p_id Id of the adapter
		 * @return Its role, or nothing when no adapter has that id
		 **/
		[[nodiscard]] std::optional<AdminRole> adapter_role(const AgentId& p_id) const;

		/**
		 * At the turn boundary: announce the adapters attached or detached since the last one, and give each adapter the
		 * messages sent to it, in their order.
		 **/
		void serve_adapters();

		/**
		 * Close and forget every adapter (the end of the host).
		 **/
		void close_adapters();

		//###############################################################
		//	Waiting
		//###############################################################

		/**
		 * Wake the host if it idles (any thread). Inline: an environment wakes at each agent added or removed.
		 **/
		void wake() const {
			if (!m_idle.load()) {
				return;
			}
			{
				const std::lock_guard<std::mutex> l_lock(m_idle_mutex);
				m_wake_pending = true;
			}
			m_idle_condition.notify_one();
		}

		/**
		 * Sleep until a wake, the stop of the host or a deadline.
		 * @param p_deadline The deadline, or nothing
		 * @param p_stop True when the host stops
		 **/
		void wait(std::optional<std::chrono::steady_clock::time_point> p_deadline,
				  const std::atomic<bool>& p_stop) const;

		/**
		 * The nearest deadline of the member: a request from outside, envelopes held behind a missing sequence.
		 * @return The deadline, or nothing
		 **/
		[[nodiscard]] std::optional<std::chrono::steady_clock::time_point> next_deadline() const;
	};
} // namespace cam
