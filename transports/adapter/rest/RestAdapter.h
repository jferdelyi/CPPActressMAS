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
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <CPPActressMAS/Adapter.h>

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * Configuration of a REST adapter (docs/ADAPTERS.md): where it listens, and which HTTP paths go to which agent. A
	 * path is exact, or takes :name segments (/v1/stations/:id/power).
	 **/
	struct RestAdapterConfig {
		/**
		 * Address it listens on: the machine only by default. Any other one needs m_client_ca_file, m_token or
		 * m_allow_anonymous.
		 **/
		std::string m_host = "127.0.0.1";

		/**
		 * Port it listens on; 0: a free port, read by RestAdapter::port().
		 **/
		std::uint16_t m_port = 8080;

		/**
		 * Certificate it shows (PEM): it then serves HTTPS, and nothing in clear. Empty: HTTP, which anyone on the way
		 * reads, token included.
		 **/
		std::string m_certificate_file{};

		/**
		 * Private key of m_certificate_file (PEM).
		 **/
		std::string m_key_file{};

		/**
		 * HTTPS: the authority that signs its clients (PEM). One without a certificate of this authority is refused before
		 * it asks anything. Empty: none is asked.
		 **/
		std::string m_client_ca_file{};

		/**
		 * Token that each request carries (Authorization: Bearer <token>), answered 401 otherwise. Empty: none is asked,
		 * and the pages of other sites, which a browser of the machine may show, are answered 403.
		 **/
		std::string m_token{};

		/**
		 * Without a token, serve anyone: listen beyond the machine, and answer the pages of any site.
		 **/
		bool m_allow_anonymous = false;

		/**
		 * The bus pushes: a POST on the path of the route goes to the agent of the name, as {"path": ..., "payload": ...},
		 * or its payload alone; answered 202.
		 **/
		std::vector<AdapterRoute> m_push{};

		/**
		 * The bus asks: a GET or a POST on the path of the route is asked to the agent of the name, as
		 * {"path": ..., "payload": ...} or its payload alone; the reply of the agent is the body of the answer. A route
		 * to "cam-admin" with the payload alone asks the administration service (docs/ADMIN.md).
		 **/
		std::vector<AdapterRoute> m_ask{};

		/**
		 * How long the reply of an agent is awaited.
		 **/
		std::chrono::milliseconds m_ask_timeout{2000};

		/**
		 * Threads that serve the requests; a question holds one until its reply or its deadline.
		 **/
		std::size_t m_threads = 4;

		/**
		 * Requests accepted and waiting for a thread, 0 for no bound; one more is turned away, its connection closed
		 * without an answer, and counted refused.
		 **/
		std::size_t m_max_queued = 1024;

		/**
		 * Largest body of a request, in bytes; a larger one is answered 413.
		 **/
		std::size_t m_max_body = std::size_t{1024} * 1024;
	};

	/**
	 * What a REST adapter did, counted since it opened.
	 **/
	struct RestAdapterStatistics {
		/**
		 * Requests of the bus given to an agent.
		 **/
		std::uint64_t m_pushed = 0;

		/**
		 * Questions of the bus asked to an agent.
		 **/
		std::uint64_t m_asked = 0;

		/**
		 * Replies sent back as the answer of their question.
		 **/
		std::uint64_t m_answered = 0;

		/**
		 * Questions left without a reply: no agent of the name, no reply in time, the environment ended.
		 **/
		std::uint64_t m_unanswered = 0;

		/**
		 * Values set by the agents on a path.
		 **/
		std::uint64_t m_set = 0;

		/**
		 * Values read by a GET of their path.
		 **/
		std::uint64_t m_read = 0;

		/**
		 * What could not go through: a message of an agent that is not {"path": "/...", "payload": ...}, a request of the
		 * bus no agent could take, without the token or from the page of another site, a request beyond m_max_queued.
		 **/
		std::uint64_t m_refused = 0;
	};

	/**
	 * An adapter between an environment and HTTP clients (docs/ADAPTERS.md): the bus pushes to the agents (m_push), asks
	 * them (m_ask), and the agents act by sending {"path": "/...", "payload": ...} to the adapter: the value of that
	 * path, read by a GET. A body is read as JSON when it is JSON, as a text otherwise; the parameters of a GET are a
	 * JSON object of strings. It is served by cpp-httplib, whose server ignores SIGPIPE for the whole process (Linux,
	 * macOS).
	 **/
	class RestAdapter final : public Adapter {
	public:
		/**
		 * An adapter, not open yet.
		 * @param p_name Its name in the environment
		 * @param p_config Where it listens and the paths
		 **/
		RestAdapter(std::string p_name, RestAdapterConfig p_config);

		/**
		 * Closes the adapter if open.
		 **/
		~RestAdapter() override;

		RestAdapter(const RestAdapter&) = delete;
		RestAdapter& operator=(const RestAdapter&) = delete;

		[[nodiscard]] const std::string& name() const override;

		/**
		 * Listen on m_host:m_port, a port no other server holds.
		 * @param p_context What the adapter may do in its environment
		 * @return Success, InvalidConfiguration when it would listen beyond the machine without checking who asks, or
		 * when its certificates cannot be used, NotSupported when it was built without HTTPS and one is given, or
		 * TransportFailure when the address cannot be listened on
		 **/
		Result<void> open(AdapterContext& p_context) override;

		/**
		 * Stop listening; the requests in progress end first (a question waiting for its reply gets 503).
		 **/
		void close() override;

		/**
		 * Keep what an agent sent as the value of its path: {"path": "/...", "payload": ...}, as a JSON value or a JSON
		 * text.
		 * @param p_message The message of the agent
		 **/
		void receive(const MessagePointer& p_message) override;

		/**
		 * The port it listens on while open (the one chosen for m_port 0).
		 * @return The port; 0 when closed
		 **/
		[[nodiscard]] std::uint16_t port() const;

		/**
		 * What the adapter did since it opened.
		 * @return The counters
		 **/
		[[nodiscard]] RestAdapterStatistics statistics() const;

	private:
		/**
		 * The server of cpp-httplib and its thread, in the source.
		 **/
		struct Server;

		/**
		 * Stop the server and wait for its thread.
		 **/
		void shutdown();

		/**
		 * Its name.
		 **/
		std::string m_name;

		/**
		 * Where it listens and the paths.
		 **/
		RestAdapterConfig m_config;

		/**
		 * The server while open.
		 **/
		std::unique_ptr<Server> m_server;

		/**
		 * The context while open.
		 **/
		std::atomic<AdapterContext*> m_context{nullptr};

		/**
		 * The port while open.
		 **/
		std::atomic<std::uint16_t> m_port{0};

		std::atomic<std::uint64_t> m_pushed{0};
		std::atomic<std::uint64_t> m_asked{0};
		std::atomic<std::uint64_t> m_answered{0};
		std::atomic<std::uint64_t> m_unanswered{0};
		std::atomic<std::uint64_t> m_set{0};
		std::atomic<std::uint64_t> m_read{0};
		std::atomic<std::uint64_t> m_refused{0};
	};

} // namespace cam
