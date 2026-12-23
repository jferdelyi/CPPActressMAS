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

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/transport/Types.h>

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * A route of an adapter: what arrives on a pattern of its bus (an MQTT topic filter, an HTTP path) goes to the agent
	 * of a name, or to the administration service of the environment by the name "cam-admin" (docs/ADAPTERS.md).
	 **/
	struct AdapterRoute {
		/**
		 * The pattern of the bus (its own syntax: MQTT wildcards, HTTP path parameters).
		 **/
		std::string m_pattern;

		/**
		 * The name of the agent.
		 **/
		std::string m_agent;

		/**
		 * True: the agent receives the payload alone, as it came; false: wrapped with where it came from
		 * ({"topic", "payload"} for MQTT, {"path", "payload"} for HTTP).
		 **/
		bool m_payload_only = false;
	};

	/**
	 * What an adapter may do in its environment: send and ask as the outside of the agents does, under its own id and
	 * name, so that the replies of the agents come back to it. Callable from any thread (the threads of the external bus).
	 **/
	class AdapterContext {
	public:
		/**
		 * Destructor.
		 **/
		virtual ~AdapterContext() = default;

		/**
		 * The id of the adapter in its environment, announced as the id of an agent.
		 * @return The id
		 * @snippet usages/adapter.cpp context_id
		 **/
		[[nodiscard]] virtual const AgentId& id() const = 0;

		/**
		 * The name of the adapter in its environment.
		 * @return The name
		 * @snippet usages/adapter.cpp adapter
		 **/
		[[nodiscard]] virtual const std::string& name() const = 0;

		/**
		 * Send a message to an agent (or an adapter) by id, here or in another environment.
		 * @param p_receiver_id The receiver
		 * @param p_content The content (text, JSON value or bytes)
		 * @return Success, or UnknownDestination when no environment hosts the receiver
		 * @snippet usages/adapter.cpp context_id
		 **/
		virtual transport::Result<void> send(const AgentId& p_receiver_id, MessageContent p_content) = 0;

		/**
		 * Send a message to the first agent (or adapter) of a name in each environment, as Agent::send_by_name does: here
		 * and, once the environment is connected, in the others.
		 * @param p_receiver_name The name
		 * @param p_content The content (text, JSON value or bytes)
		 * @return Success; offline, UnknownDestination when no agent nor adapter has the name (the environment knows
		 *         them all; the send of an agent drops such a message instead); or the error of the network
		 * @snippet usages/adapter.cpp context
		 **/
		virtual transport::Result<void> send_by_name(const std::string& p_receiver_name, MessageContent p_content) = 0;

		/**
		 * Ask an agent and get its reply (Environment::ask).
		 * @param p_receiver_id The agent asked
		 * @param p_content The content of the request
		 * @param p_timeout How long the reply is awaited
		 * @return The reply, or an error (UnknownDestination, Timeout, Cancelled)
		 * @snippet usages/adapter.cpp context_id
		 **/
		[[nodiscard]] virtual std::future<transport::Result<MessagePointer>>
		ask(const AgentId& p_receiver_id, MessageContent p_content, std::chrono::milliseconds p_timeout) = 0;

		/**
		 * Ask the first agent of a name and get its reply (Environment::ask_by_name).
		 * @param p_receiver_name The name of the agent asked
		 * @param p_content The content of the request
		 * @param p_timeout How long the reply is awaited
		 * @return The reply, or an error (UnknownDestination, NotConnected, Timeout, Cancelled)
		 * @snippet usages/adapter.cpp context
		 **/
		[[nodiscard]] virtual std::future<transport::Result<MessagePointer>>
		ask_by_name(const std::string& p_receiver_name, MessageContent p_content,
					std::chrono::milliseconds p_timeout) = 0;
	};

	/**
	 * A bridge between an environment and an external bus (MQTT, REST, Modbus, OPC UA...), attached to an environment
	 * with or without agents, or to a cam::Client (docs/ADAPTERS.md). It has the id and the name of an agent, but neither
	 * turns nor behavior: the external bus pushes and asks through its context, the agents act on the bus by sending to
	 * it. It is announced as an agent (reachable through the network), does not count as one, and receives no broadcast.
	 * @snippet 11-adapter/Supervisor.hpp supervisor
	 * @snippet 11-adapter/mqtt.cpp mqtt
	 **/
	class Adapter {
	public:
		/**
		 * Destructor.
		 **/
		virtual ~Adapter() = default;

		/**
		 * The name of the adapter in its environment, unique among its adapters.
		 * @return The name
		 * @snippet usages/adapter.cpp adapter
		 **/
		[[nodiscard]] virtual const std::string& name() const = 0;

		/**
		 * Open the adapter when it is attached: connect to the external bus, keep the context to send and ask.
		 * @param p_context What the adapter may do in its environment, valid until close()
		 * @return Success, or the error that keeps it from being attached
		 * @snippet usages/adapter.cpp adapter
		 **/
		virtual transport::Result<void> open(AdapterContext& p_context) = 0;

		/**
		 * Close the adapter when it is detached or its environment ends: the context is not used any more.
		 * @snippet usages/adapter.cpp adapter
		 **/
		virtual void close() = 0;

		/**
		 * A message sent to the adapter, by id, name or fragment, here or from another environment. Called at the turn
		 * boundary (or when an idle environment wakes), on the thread of the environment, in the order the messages were
		 * sent: it must not block (an external bus that writes slowly queues the write).
		 * @param p_message The message
		 * @snippet usages/adapter.cpp adapter
		 **/
		virtual void receive(const MessagePointer& p_message) = 0;
	};

} // namespace cam
