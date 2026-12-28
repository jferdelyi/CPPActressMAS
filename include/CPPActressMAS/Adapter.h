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
	 * A route of an adapter: what arrives on a pattern of its bus (an MQTT topic filter, an HTTP path) becomes a request
	 * to the environment (Environment::answer), or to its administration service by the name "cam-admin"
	 * (docs/ADAPTERS.md).
	 **/
	struct AdapterRoute {
		/**
		 * The pattern of the bus (its own syntax: MQTT wildcards, HTTP path parameters).
		 **/
		std::string m_pattern;

		/**
		 * The name of the request, one that the environment answers.
		 **/
		std::string m_request;

		/**
		 * True: the request carries the payload alone, as it came; false: wrapped with where it came from
		 * ({"topic", "payload"} for MQTT, {"path", "payload"} for HTTP).
		 **/
		bool m_payload_only = false;

		/**
		 * The environment asked, by its name or its id: needed when the adapter is attached to a client. Empty: the one
		 * the adapter is attached to.
		 **/
		std::string m_environment{};
	};

	/**
	 * What an adapter may do: make the requests an environment answers (Environment::answer), and write back to an agent
	 * that wrote to it, under its own id and name. Callable from any thread (the threads of the external bus).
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
		 * Write back to an agent that wrote to the adapter, by its id, here or in another environment. An environment
		 * refuses what an adapter of a client sends to a private agent that never wrote to it.
		 * @param p_receiver_id The receiver
		 * @param p_content What to send: a text, a JSON value, bytes, a type of the program (Content)
		 * @return Success, or UnknownDestination when no environment hosts the receiver
		 * @snippet usages/adapter.cpp context_id
		 **/
		virtual Result<void> send(const AgentId& p_receiver_id, Content p_content) = 0;

		/**
		 * Make a request without waiting for an answer: an order, a measure to pass on.
		 * @param p_request The name of the request, one that the environment answers
		 * @param p_content What comes with it: a text, a JSON value, bytes, a type of the program (Content)
		 * @param p_environment The environment, by its name or its id; empty: the one the adapter is attached to
		 * @return Success; UnknownDestination when that environment is unknown, or when the one of the adapter does not
		 *         answer that request (another one counts it as rejected); or the error of the network
		 * @snippet usages/adapter.cpp context
		 **/
		virtual Result<void> tell(const std::string& p_request, Content p_content,
								  const std::string& p_environment = {}) = 0;

		/**
		 * Make a request and get its answer.
		 * @param p_request The name of the request, one that the environment answers
		 * @param p_content What comes with it
		 * @param p_timeout How long the answer is awaited
		 * @param p_environment The environment, by its name or its id; empty: the one the adapter is attached to
		 * @return The answer, or an error (UnknownDestination, Timeout, Cancelled)
		 * @snippet usages/adapter.cpp context
		 **/
		[[nodiscard]] virtual FutureReply ask(const std::string& p_request, Content p_content,
											  std::chrono::milliseconds p_timeout,
											  const std::string& p_environment = {}) = 0;
	};

	/**
	 * A bridge between an environment and an external bus (MQTT, REST, Modbus, OPC UA...), attached to an environment
	 * with or without agents, or to a cam::Client (docs/ADAPTERS.md). It has the id and the name of an agent, but neither
	 * turns nor behavior: the external bus makes requests through its context, the agents act on the bus by sending to it. It is announced as an agent (reachable through the network), does not count as one, and receives no broadcast.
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
		virtual Result<void> open(AdapterContext& p_context) = 0;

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
