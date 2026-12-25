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
#include <utility>
#include <vector>

#include <CPPActressMAS/Adapter.h>

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * Configuration of an MQTT adapter (docs/ADAPTERS.md): the broker of the external bus, and which topics go to which
	 * agent. A topic filter takes the wildcards of MQTT (+ and #).
	 **/
	struct MqttAdapterConfig {
		/**
		 * Host of the broker.
		 **/
		std::string m_host = "127.0.0.1";

		/**
		 * Port of the broker; 0: 1883, or 8883 over TLS.
		 **/
		std::uint16_t m_port = 0;

		/**
		 * User name for the broker; empty: none.
		 **/
		std::string m_username{};

		/**
		 * Password for the broker; empty: none. Sent in clear without m_tls.
		 **/
		std::string m_password{};

		/**
		 * Encrypt the connection and check the broker (TLS).
		 **/
		bool m_tls = false;

		/**
		 * File of the authority that signed the certificate of the broker (PEM); empty: the authorities of the system.
		 * A file given without m_tls is refused, this one or the two below.
		 **/
		std::string m_ca_file{};

		/**
		 * Certificate of the client, for a broker that asks for one (PEM); it needs m_ca_file. Empty: none.
		 **/
		std::string m_certificate_file{};

		/**
		 * Key of that certificate (PEM); empty: none.
		 **/
		std::string m_key_file{};

		/**
		 * Check the certificate of the broker and its name; false trusts any broker, for a trial only.
		 **/
		bool m_verify_peer = true;

		/**
		 * The bus pushes: each message on a topic of the filter (the pattern of the route, MQTT wildcards) goes to the
		 * agent of the name, as {"topic": ..., "payload": ...}, or its payload alone.
		 **/
		std::vector<AdapterRoute> m_push{};

		/**
		 * The bus asks (MQTT 5): each message on a topic of the filter is asked to the agent of the name, as
		 * {"topic": ..., "payload": ...} or its payload alone, and its reply is published on the response topic of the
		 * question, with its correlation data. A question without a response topic is counted and left. A route to
		 * "cam-admin" with the payload alone asks the administration service (docs/ADMIN.md).
		 **/
		std::vector<AdapterRoute> m_ask{};

		/**
		 * How long the reply of an agent is awaited.
		 **/
		std::chrono::milliseconds m_ask_timeout{2000};

		/**
		 * Questions waiting for the one whose reply is awaited, 0 for no bound; one more is not asked, gets no answer,
		 * and is counted refused.
		 **/
		std::size_t m_max_questions = 1024;

		/**
		 * How long the broker is awaited when the adapter opens.
		 **/
		std::chrono::milliseconds m_connect_timeout{5000};
	};

	/**
	 * What an MQTT adapter did, counted since it opened.
	 **/
	struct MqttAdapterStatistics {
		/**
		 * Messages of the bus given to an agent.
		 **/
		std::uint64_t m_pushed = 0;

		/**
		 * Questions of the bus asked to an agent.
		 **/
		std::uint64_t m_asked = 0;

		/**
		 * Replies published on the response topic of their question.
		 **/
		std::uint64_t m_answered = 0;

		/**
		 * Questions left without a reply: no agent of the name, no reply in time, the environment ended.
		 **/
		std::uint64_t m_unanswered = 0;

		/**
		 * Questions without a response topic, left.
		 **/
		std::uint64_t m_no_response_topic = 0;

		/**
		 * Messages of the agents published on the bus.
		 **/
		std::uint64_t m_published = 0;

		/**
		 * What could not go through: a message of an agent that is not {"topic": ..., "payload": ...}, a publication
		 * the broker refused, a message of the bus no agent could take, a question beyond m_max_questions.
		 **/
		std::uint64_t m_refused = 0;
	};

	/**
	 * An adapter between an environment and an MQTT broker (docs/ADAPTERS.md): the bus pushes to the agents (m_push),
	 * asks them through MQTT 5 request and response (m_ask), and the agents act on the bus by sending
	 * {"topic": "...", "payload": ..., "retain": false} to the adapter. A payload is read as JSON when it is JSON, as a
	 * text otherwise; a payload that is a string is published as it is, any other value as compact JSON.
	 **/
	class MqttAdapter final : public Adapter {
	public:
		/**
		 * An adapter, not open yet.
		 * @param p_name Its name in the environment
		 * @param p_config The broker and the topics
		 **/
		MqttAdapter(std::string p_name, MqttAdapterConfig p_config);

		/**
		 * Closes the adapter if open.
		 **/
		~MqttAdapter() override;

		MqttAdapter(const MqttAdapter&) = delete;
		MqttAdapter& operator=(const MqttAdapter&) = delete;

		[[nodiscard]] const std::string& name() const override;

		/**
		 * Connect to the broker and subscribe to the topics of m_push and m_ask.
		 * @param p_context What the adapter may do in its environment
		 * @return Success, or the error of the settings or of the broker (refused, no answer in m_connect_timeout)
		 **/
		transport::Result<void> open(AdapterContext& p_context) override;

		void close() override;

		/**
		 * Publish what an agent sent: {"topic": "...", "payload": ..., "retain": false}, as a JSON value or a JSON text.
		 * @param p_message The message of the agent
		 **/
		void receive(const MessagePointer& p_message) override;

		/**
		 * What the adapter did since it opened.
		 * @return The counters
		 **/
		[[nodiscard]] MqttAdapterStatistics statistics() const;

	private:
		/**
		 * The client of libmosquitto and its threads, in the source.
		 **/
		struct Client;

		/**
		 * Make the client, with its callbacks, its credentials and its certificates.
		 * @return Success, or why it cannot be made
		 **/
		transport::Result<void> make_client();

		/**
		 * Wait until the broker accepts the client and its subscriptions.
		 * @param p_broker The broker, as an error names it
		 * @param p_deadline When to wait no longer
		 * @return Success, or why the broker is not there
		 **/
		transport::Result<void> wait_ready(const std::string& p_broker,
										   std::chrono::steady_clock::time_point p_deadline);

		/**
		 * A message of the bus, on the thread of libmosquitto.
		 * @param p_topic Its topic
		 * @param p_payload Its payload
		 * @param p_length The length of the payload
		 * @param p_response_topic Its response topic (MQTT 5); empty when it has none
		 * @param p_correlation Its correlation data (MQTT 5)
		 **/
		void on_message(const std::string& p_topic, const void* p_payload, int p_length,
						const std::string& p_response_topic, std::vector<std::uint8_t> p_correlation);

		/**
		 * Publish the replies of the agents to the questions of the bus, in their order (a thread of its own: the thread
		 * of libmosquitto never waits for an agent).
		 **/
		void answer_loop();

		/**
		 * Close the connection and stop the threads.
		 **/
		void shutdown();

		/**
		 * Its name.
		 **/
		std::string m_name;

		/**
		 * The broker and the topics.
		 **/
		MqttAdapterConfig m_config;

		/**
		 * The client while open.
		 **/
		std::unique_ptr<Client> m_client;

		/**
		 * The context while open.
		 **/
		std::atomic<AdapterContext*> m_context{nullptr};

		std::atomic<std::uint64_t> m_pushed{0};
		std::atomic<std::uint64_t> m_asked{0};
		std::atomic<std::uint64_t> m_answered{0};
		std::atomic<std::uint64_t> m_unanswered{0};
		std::atomic<std::uint64_t> m_no_response_topic{0};
		std::atomic<std::uint64_t> m_published{0};
		std::atomic<std::uint64_t> m_refused{0};
	};

} // namespace cam
