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
#include <future>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Adapter.h>
#include <CPPActressMAS/NetworkConfig.h>
#include <CPPActressMAS/detail/Member.h>

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * A program that talks to environments without hosting agents: a tool, a console, a gateway that only relays. It joins
	 * a namespace when built and leaves it when destroyed; in between, it asks the environments, from any thread. It
	 * reaches what an environment opened: the requests it declared (Environment::answer), its public agents
	 * (Environment::make_public), and nothing else.
	 * A client is a member of the namespace, not an environment: it announces itself as a client, has no agent, no turn and
	 * no administration channel, and no list of environments shows it; its replies and its adapters are reached all the
	 * same. Inside, its member of the namespace (detail/Member.h) and the thread that serves it. A program that hosts agents
	 * keeps its environment and asks through it.
	 **/
	class Client final {
	public:
		/**
		 * Join a namespace: through its network (connected here), or, without a protocol, through the loopback of the
		 * machine in that namespace.
		 * @param p_network The network; its namespace is the one joined (default without one)
		 * @param p_endpoint The name of the client and the settings of its endpoint
		 * @throws TransportError when the network cannot be joined
		 * @snippet 10-admin/main.cpp join
		 **/
		explicit Client(NetworkConfig p_network = {}, EndpointConfig p_endpoint = {});

		/**
		 * Not copied.
		 **/
		Client(const Client&) = delete;

		/**
		 * Not copied.
		 **/
		Client& operator=(const Client&) = delete;

		/**
		 * Leave the namespace; the requests still waiting end with Cancelled.
		 **/
		~Client();

		/**
		 * The id of the client in the namespace.
		 * @return The id
		 * @snippet usages/adapter.cpp client_id
		 **/
		[[nodiscard]] const std::string& id() const;

		/**
		 * The environments the client knows in its namespace, offline ones included; the other clients are left out.
		 * @return The environments
		 * @snippet 10-admin/main.cpp client
		 **/
		[[nodiscard]] std::vector<EnvironmentInfo> environments() const;

		/**
		 * Waits for an environment to be online.
		 * @param p_name The name of the environment
		 * @param p_timeout How long to wait at most
		 * @return Its id, or nothing after the delay
		 * @snippet 10-admin/main.cpp client
		 **/
		[[nodiscard]] std::optional<std::string> wait_for_environment(const std::string& p_name,
																	  std::chrono::milliseconds p_timeout) const;

		/**
		 * Ask an environment one of the requests it answers (Environment::answer, Environment::answer_by), or one of its
		 * public agents by its name (Environment::make_public).
		 * @param p_environment The environment, by its name or its id
		 * @param p_request The name of the request
		 * @param p_content What comes with it: a text, a JSON value, bytes, a type of the program (Content)
		 * @param p_timeout How long the answer is awaited
		 * @return The answer; or UnknownDestination when the environment is unknown or does not answer that request,
		 *         Timeout, Cancelled
		 * @snippet 06-ask/main.cpp client
		 * @snippet usages/adapter.cpp client
		 **/
		[[nodiscard]] FutureReply ask(const std::string& p_environment, const std::string& p_request, Content p_content,
									  std::chrono::milliseconds p_timeout) const;

		/**
		 * Ask an environment through the administration channel (Environment::ask_environment, docs/ADMIN.md).
		 * @param p_environment_id The environment asked (one of environments())
		 * @param p_request The request
		 * @param p_timeout How long the answer is awaited
		 * @param p_options Send options (the encoding of the request; the answer takes it)
		 * @return The answer, or UnknownDestination (a client among them), Timeout, Cancelled
		 * @snippet 10-admin/main.cpp ask
		 **/
		[[nodiscard]] FutureReply ask_environment(const std::string& p_environment_id, json p_request,
												  std::chrono::milliseconds p_timeout,
												  const SendOptions& p_options = {}) const;

		/**
		 * Attach an adapter (Environment::attach, docs/ADAPTERS.md): a gateway between an external bus and the
		 * environments of the namespace, without agents of its own. A client answers no request and has no administration
		 * service: the adapter names the environment it asks (AdapterRoute::m_environment).
		 * @param p_adapter The adapter
		 * @return Its id, or InvalidConfiguration, AlreadyExists, or the error of its open()
		 * @snippet usages/adapter.cpp client_adapter
		 **/
		Result<AgentId> attach(std::shared_ptr<Adapter> p_adapter);

		/**
		 * Detach an adapter (Environment::detach).
		 * @param p_name The name of the adapter
		 * @return Success, or NotAttached
		 * @snippet usages/adapter.cpp client_adapter
		 **/
		Result<void> detach(const std::string& p_name);

	private:
		/**
		 * What its member of the namespace asks of the client, relayed: no agent, no migration, no handler.
		 **/
		class Host final : public MemberHost {
		public:
			/**
			 * Constructor.
			 * @param p_client The client relayed to
			 **/
			explicit Host(Client& p_client) : m_client(p_client) {}

			/**
			 * Relayed to Client::apply_envelope().
			 **/
			void apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from) override {
				m_client.apply_envelope(std::move(p_envelope), p_from);
			}

			/**
			 * A client announces no agent: its presence lists its adapters only.
			 **/
			void list_present_agents(std::vector<std::pair<std::string, std::string>>&) const override {}

			/**
			 * Nothing of a client ends with its transports but its requests, which the member keeps.
			 **/
			void before_detach() override {}

			/**
			 * Relayed to Client::send().
			 **/
			Result<void> adapter_send(const AgentId& p_adapter_id, const std::string& p_adapter_name,
									  const AgentId& p_receiver_id, MessageContent p_content) override {
				return m_client.send(p_adapter_id, p_adapter_name, p_receiver_id, std::move(p_content), {});
			}

			/**
			 * A client answers no request: its adapters name the environment they ask.
			 **/
			Result<void> adapter_tell(const AgentId&, const std::string&, AdminRole, const std::string&,
									  MessageContent) override;

			/**
			 * A client answers no request: its adapters name the environment they ask.
			 **/
			FutureReply adapter_ask(AdminRole, const std::string&, MessageContent, std::chrono::milliseconds) override;

			/**
			 * A client has no agent.
			 **/
			bool is_question(const AgentId&) const override { return false; }

			/**
			 * A client has no agent.
			 **/
			bool is_public(const AgentId&) const override { return false; }

			/**
			 * A client has no handler.
			 **/
			void on_transport_event(TransportEvent) override {}

			/**
			 * A client has no handler.
			 **/
			void on_environment_joined(const EnvironmentInfo&) override {}

			/**
			 * A client has no handler.
			 **/
			void on_environment_left(const EnvironmentInfo&) override {}

			/**
			 * A client has no handler: a failed publication is counted by its endpoint.
			 **/
			void on_delivery_failure(const Error&) override {}

		private:
			/**
			 * The client relayed to.
			 **/
			Client& m_client;
		};

		/**
		 * Serve the member until the client ends: what the transports delivered, the requests that expire, the adapters,
		 * what leaves; then wait for what arrives (its thread).
		 **/
		void run();

		/**
		 * Apply a message received from the transport: a reply to a request, or a message to an adapter. What only an
		 * environment takes (a request of the administration channel, an agent on the move) is counted as rejected,
		 * without an answer.
		 * @param p_envelope The envelope
		 * @param p_from The endpoint it came through
		 **/
		void apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from);

		/**
		 * Send by id: an adapter of the client, the reply address of a request, or an agent of an environment.
		 * @param p_sender_id Id of the sender
		 * @param p_sender_name Name of the sender; empty when unknown
		 * @param p_receiver_id Id of the receiver
		 * @param p_content The content
		 * @param p_options Send options
		 * @return Success, or the error of the send
		 **/
		Result<void> send(const AgentId& p_sender_id, const std::string& p_sender_name, const AgentId& p_receiver_id,
						  MessageContent p_content, const SendOptions& p_options) const;

		/**
		 * Guards the endpoints of the member: swapped under the exclusive lock, read by the sends under the shared one.
		 **/
		mutable std::shared_mutex m_guard;

		/**
		 * The relay its member of the namespace calls.
		 **/
		Host m_host;

		/**
		 * Its member of the namespace: its id, its endpoints, its requests, its adapters, its wait.
		 **/
		Member m_member;

		/**
		 * Set by the destructor: the thread ends.
		 **/
		std::atomic<bool> m_stop_requested{false};

		/**
		 * Its thread.
		 **/
		std::thread m_thread;
	};

} // namespace cam
