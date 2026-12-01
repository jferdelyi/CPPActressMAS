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

#include <chrono>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "Environment.h"

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * A program that talks to agents without hosting any: a tool, a console, a gateway that only relays. It joins a
	 * namespace when built and leaves it when destroyed; in between, it asks agents and environments, from any thread.
	 * Inside, an environment with no agent that idles on its own thread (EnvironmentConfig::m_stop_if_empty false):
	 * nothing more. A program that hosts agents keeps its environment and asks through it.
	 **/
	class Client final {
	public:
		/**
		 * Join a namespace: through its network (connected here), or, without a protocol, through the loopback of the
		 * machine in that namespace.
		 * @param p_network The network; its namespace is the one joined (default without one)
		 * @param p_endpoint The name of the client and the settings of its endpoint
		 * @throws transport::TransportError when the network cannot be joined
		 **/
		explicit Client(NetworkConfig p_network = {}, transport::EndpointConfig p_endpoint = {});

		Client(const Client&) = delete;
		Client& operator=(const Client&) = delete;

		/**
		 * Leave the namespace; the requests still waiting end with Cancelled.
		 **/
		~Client();

		/**
		 * The id of the client in the namespace (the environment inside).
		 * @return The id
		 **/
		[[nodiscard]] const std::string& get_id() const;

		/**
		 * The environments the client knows in its namespace, offline ones included.
		 * @return The environments
		 **/
		[[nodiscard]] std::vector<transport::EnvironmentInfo> environments() const;

		/**
		 * Ask an agent and get its reply (Environment::ask).
		 * @param p_receiver_id The agent asked
		 * @param p_content The content of the request
		 * @param p_timeout How long the reply is awaited
		 * @param p_options Send options
		 * @return The reply, or UnknownDestination, Timeout, Cancelled
		 **/
		[[nodiscard]] std::future<transport::Result<MessagePointer>> ask(const AgentId& p_receiver_id, MessageContent p_content,
																		 std::chrono::milliseconds p_timeout,
																		 const transport::SendOptions& p_options = {}) const;

		/**
		 * Ask the first agent of a name and get its reply (Environment::ask_by_name).
		 * @param p_receiver_name The name of the agent asked
		 * @param p_content The content of the request
		 * @param p_timeout How long the reply is awaited
		 * @param p_options Send options (the network scope reaches the other environments)
		 * @return The reply, or UnknownDestination, NotConnected, Timeout, Cancelled
		 **/
		[[nodiscard]] std::future<transport::Result<MessagePointer>> ask_by_name(const std::string& p_receiver_name, MessageContent p_content,
																				 std::chrono::milliseconds p_timeout,
																				 const transport::SendOptions& p_options = {}) const;

		/**
		 * Ask an environment through the administration channel (Environment::ask_environment, docs/ADMIN.md).
		 * @param p_environment_id The environment asked (one of environments())
		 * @param p_request The request
		 * @param p_timeout How long the answer is awaited
		 * @param p_options Send options (the encoding of the request; the answer takes it)
		 * @return The answer, or UnknownDestination, Timeout, Cancelled
		 **/
		[[nodiscard]] std::future<transport::Result<MessagePointer>> ask_environment(const std::string& p_environment_id, json p_request,
																					 std::chrono::milliseconds p_timeout,
																					 const transport::SendOptions& p_options = {}) const;

		/**
		 * Attach an adapter (Environment::attach, docs/ADAPTERS.md): a gateway between an external bus and the agents of
		 * the namespace, without agents of its own.
		 * @param p_adapter The adapter
		 * @return Its id, or InvalidConfiguration, AlreadyExists, or the error of its open()
		 **/
		transport::Result<AgentId> attach(std::shared_ptr<Adapter> p_adapter);

		/**
		 * Detach an adapter (Environment::detach).
		 * @param p_name The name of the adapter
		 * @return Success, or NotAttached
		 **/
		transport::Result<void> detach(const std::string& p_name);

	private:
		/**
		 * The environment inside: no agent, idle until something arrives.
		 **/
		Environment m_environment;

		/**
		 * Its thread.
		 **/
		std::thread m_thread;
	};

} // namespace cam
