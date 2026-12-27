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

#include "MqttAdapter.h"

#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <future>
#include <mutex>
#include <thread>

#include <mosquitto.h>

#include "../../transport/mqtt/MosquittoLibrary.h"
#include "../../transport/mqtt/MosquittoLoop.h"
#include "../../transport/mqtt/MosquittoTls.h"
#include <CPPActressMAS/util/Identifier.h>

namespace {

	using cam::transport::ErrorCategory;
	using cam::transport::ErrorCode;
	using cam::transport::make_error;

	constexpr int QOS = 1;
	constexpr std::chrono::seconds KEEP_ALIVE{30};
	constexpr std::chrono::seconds RECONNECTION_DELAY{1};

	// A payload in JSON when it is JSON, a text otherwise
	cam::json payload_value(const void* p_payload, const int p_length) {
		const std::string l_text(static_cast<const char*>(p_payload),
								 p_length > 0 ? static_cast<std::size_t>(p_length) : 0);
		cam::json l_value = cam::json::parse(l_text, nullptr, false);
		return l_value.is_discarded() ? cam::json(l_text) : l_value;
	}

	// The bytes of a value on the bus: a string as it is, any other value in compact JSON
	std::string payload_text(const cam::json& p_value) {
		return p_value.is_string() ? p_value.get<std::string>() : p_value.dump();
	}

	// The bytes of the reply of an agent on the bus
	std::string reply_text(const cam::Message& p_reply) {
		return p_reply.kind() == cam::ContentKind::Json ? payload_text(p_reply.as_json()) : p_reply.to_string();
	}

	// True if a topic matches a subscription filter (wildcards + and #)
	bool matches(const std::string& p_filter, const std::string& p_topic) {
		bool l_result = false;
		return mosquitto_topic_matches_sub(p_filter.c_str(), p_topic.c_str(), &l_result) == MOSQ_ERR_SUCCESS &&
			   l_result;
	}

} // namespace

struct cam::MqttAdapter::Client {
	/**
	 * A question of the bus waiting for the reply of its agent.
	 **/
	struct Question {
		std::future<transport::Result<MessagePointer>> m_reply;
		std::string m_response_topic;
		std::vector<std::uint8_t> m_correlation;
	};

	// The loop owns the client
	struct mosquitto* m_handle = nullptr;
	cam::transport::detail::MosquittoLoop m_loop;
	std::thread m_answers;

	std::mutex m_mutex;
	std::condition_variable m_condition;
	// Accepted by the broker at least once: it has a connection to close
	std::atomic<bool> m_connected{false};
	bool m_connack = false;
	int m_connack_reason = -1;
	// The connection was lost before any CONNACK, as when the certificate of the broker is refused
	bool m_lost = false;
	int m_lost_reason = 0;
	int m_subscribe_mid = -1;
	bool m_subscribed = false;

	std::mutex m_questions_mutex;
	std::condition_variable m_questions_condition;
	std::deque<Question> m_questions;
	bool m_stopping = false;

	std::vector<std::string> m_filters;

	static MqttAdapter& self(void* p_object) { return *static_cast<MqttAdapter*>(p_object); }

	// Subscribed again at each connection: the session of the adapter does not survive a gap
	static void on_connect(struct mosquitto* p_handle, void* p_object, const int p_reason, int,
						   const mosquitto_property*) {
		Client& l_client = *self(p_object).m_client;
		l_client.m_connected = p_reason == 0;
		if (p_reason == 0) {
			l_client.m_loop.accepted();
		}
		int l_mid = -1;
		if (p_reason == 0 && !l_client.m_filters.empty()) {
			std::vector<char*> l_filters;
			l_filters.reserve(l_client.m_filters.size());
			for (auto& l_filter: l_client.m_filters) {
				l_filters.push_back(l_filter.data());
			}
			(void) mosquitto_subscribe_multiple(p_handle, &l_mid, static_cast<int>(l_filters.size()), l_filters.data(),
												QOS, 0, nullptr);
		}
		const std::lock_guard<std::mutex> l_lock(l_client.m_mutex);
		if (p_reason != 0 && !l_client.m_connack) {
			l_client.m_loop.give_up(); // open() fails, no other attempt
		}
		l_client.m_connack = true;
		l_client.m_connack_reason = p_reason;
		l_client.m_subscribe_mid = l_mid;
		l_client.m_subscribed = l_client.m_filters.empty();
		l_client.m_condition.notify_all();
	}

	// Before any CONNACK, open() waits: a broker that cuts the connection will not answer, so open() fails at once
	static void on_disconnect(struct mosquitto*, void* p_object, const int p_reason, const mosquitto_property*) {
		Client& l_client = *self(p_object).m_client;
		const std::lock_guard<std::mutex> l_lock(l_client.m_mutex);
		if (!l_client.m_connack) {
			l_client.m_loop.give_up();
			l_client.m_lost = true;
			l_client.m_lost_reason = p_reason;
			l_client.m_condition.notify_all();
		}
	}

	static void on_subscribe(struct mosquitto*, void* p_object, const int p_mid, int, const int*,
							 const mosquitto_property*) {
		Client& l_client = *self(p_object).m_client;
		const std::lock_guard<std::mutex> l_lock(l_client.m_mutex);
		if (p_mid == l_client.m_subscribe_mid) {
			l_client.m_subscribed = true;
			l_client.m_condition.notify_all();
		}
	}

	static void on_message(struct mosquitto*, void* p_object, const struct mosquitto_message* p_message,
						   const mosquitto_property* p_properties) {
		if (!p_message || !p_message->topic) {
			return;
		}
		char* l_response_topic = nullptr;
		void* l_correlation = nullptr;
		std::uint16_t l_correlation_length = 0;
		(void) mosquitto_property_read_string(p_properties, MQTT_PROP_RESPONSE_TOPIC, &l_response_topic, false);
		(void) mosquitto_property_read_binary(p_properties, MQTT_PROP_CORRELATION_DATA, &l_correlation,
											  &l_correlation_length, false);
		std::vector<std::uint8_t> l_data;
		if (l_correlation) {
			const auto* l_bytes = static_cast<const std::uint8_t*>(l_correlation);
			l_data.assign(l_bytes, l_bytes + l_correlation_length);
		}
		const std::string l_response(l_response_topic ? l_response_topic : "");
		std::free(l_response_topic);
		std::free(l_correlation);
		self(p_object).on_message(p_message->topic, p_message->payload, p_message->payloadlen, l_response,
								  std::move(l_data));
	}
};

cam::MqttAdapter::MqttAdapter(std::string p_name, MqttAdapterConfig p_config) :
		m_name(std::move(p_name)),
		m_config(std::move(p_config)) {}

cam::MqttAdapter::~MqttAdapter() {
	shutdown();
}

const std::string& cam::MqttAdapter::name() const {
	return m_name;
}

cam::transport::Result<void> cam::MqttAdapter::open(AdapterContext& p_context) {
	if (m_client) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "MQTT adapter already open");
	}
	if (!m_config.m_tls &&
		!(m_config.m_ca_file.empty() && m_config.m_certificate_file.empty() && m_config.m_key_file.empty())) {
		return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
						  "a certificate is given and m_tls is off: the connection would be in clear");
	}
	if (auto l_made = make_client(); !l_made) {
		m_client.reset();
		return l_made;
	}
	const int l_default_port = m_config.m_tls ? 8883 : 1883;
	const int l_port = m_config.m_port != 0 ? m_config.m_port : l_default_port;
	const std::string l_broker = m_config.m_host + ":" + std::to_string(l_port);
	// The context before the first message: a message may arrive as soon as the subscription is acknowledged
	m_context = &p_context;
	const auto l_deadline = std::chrono::steady_clock::now() + m_config.m_connect_timeout;
	const auto l_rc = m_client->m_loop.connect({.m_host = m_config.m_host,
												.m_port = l_port,
												.m_keep_alive = KEEP_ALIVE,
												.m_shortest = RECONNECTION_DELAY,
												.m_longest = RECONNECTION_DELAY},
											   nullptr, l_deadline);
	if (l_rc && *l_rc != MOSQ_ERR_SUCCESS) {
		auto l_error = transport::detail::library_error("connection to " + l_broker + " failed", *l_rc);
		shutdown();
		return l_error;
	}
	if (auto l_ready = wait_ready(l_broker, l_deadline); !l_ready) {
		shutdown();
		return l_ready;
	}
	m_client->m_answers = std::thread(&MqttAdapter::answer_loop, this);
	return {};
}

cam::transport::Result<void> cam::MqttAdapter::make_client() {
	transport::detail::ensure_mosquitto_library();
	m_client = std::make_unique<Client>();
	for (const auto& l_routes: {&m_config.m_push, &m_config.m_ask}) {
		for (const AdapterRoute& l_route: *l_routes) {
			m_client->m_filters.push_back(l_route.m_pattern);
		}
	}
	const std::string l_client_id = "cam-adapter-" + generate_uuid();
	struct mosquitto* const l_handle = mosquitto_new(l_client_id.c_str(), true, this);
	if (!l_handle) {
		return transport::transport_failure("MQTT client creation failed");
	}
	m_client->m_handle = l_handle;
	m_client->m_loop.own(l_handle);
	mosquitto_int_option(l_handle, MOSQ_OPT_PROTOCOL_VERSION, MQTT_PROTOCOL_V5);
	mosquitto_int_option(l_handle, MOSQ_OPT_TCP_NODELAY, 1);
	mosquitto_connect_v5_callback_set(l_handle, &Client::on_connect);
	mosquitto_disconnect_v5_callback_set(l_handle, &Client::on_disconnect);
	mosquitto_subscribe_v5_callback_set(l_handle, &Client::on_subscribe);
	mosquitto_message_v5_callback_set(l_handle, &Client::on_message);
	if (!m_config.m_username.empty()) {
		mosquitto_username_pw_set(l_handle, m_config.m_username.c_str(),
								  m_config.m_password.empty() ? nullptr : m_config.m_password.c_str());
	}
	mosquitto_threaded_set(l_handle, true);
	return m_config.m_tls
			   ? transport::detail::configure_tls(l_handle, {.m_ca_file = m_config.m_ca_file,
															 .m_certificate_file = m_config.m_certificate_file,
															 .m_key_file = m_config.m_key_file,
															 .m_verify_peer = m_config.m_verify_peer})
			   : transport::Result<void>{};
}

cam::transport::Result<void> cam::MqttAdapter::wait_ready(const std::string& p_broker,
														  const std::chrono::steady_clock::time_point p_deadline) {
	std::unique_lock<std::mutex> l_lock(m_client->m_mutex);
	const bool l_answered = m_client->m_condition.wait_until(l_lock, p_deadline, [this] {
		return m_client->m_lost || (m_client->m_connack && (m_client->m_connack_reason != 0 || m_client->m_subscribed));
	});
	if (!l_answered) {
		return make_error(ErrorCategory::Transport, ErrorCode::Timeout, "no answer from the broker " + p_broker);
	}
	if (m_client->m_lost) {
		const std::string l_error = m_client->m_loop.last_error();
		return transport::transport_failure("connection to " + p_broker + " lost before the broker answered" +
												(l_error.empty() ? std::string() : ": " + l_error),
											m_client->m_lost_reason);
	}
	if (const int l_reason = m_client->m_connack_reason; l_reason != 0) {
		return transport::transport_failure(
			std::string("connection refused by the broker: ") + mosquitto_reason_string(l_reason), l_reason);
	}
	return {};
}

void cam::MqttAdapter::close() {
	shutdown();
}

void cam::MqttAdapter::shutdown() {
	m_context = nullptr;
	if (!m_client) {
		return;
	}
	{
		const std::lock_guard<std::mutex> l_lock(m_client->m_questions_mutex);
		m_client->m_stopping = true;
	}
	m_client->m_questions_condition.notify_all();
	if (m_client->m_answers.joinable()) {
		m_client->m_answers.join();
	}
	m_client->m_loop.stop(m_client->m_connected ? transport::detail::MosquittoLoop::CLOSING_DELAY
												: std::chrono::milliseconds(0));
	m_client.reset();
}

void cam::MqttAdapter::on_message(const std::string& p_topic, const void* p_payload, const int p_length,
								  const std::string& p_response_topic, std::vector<std::uint8_t> p_correlation) {
	AdapterContext* const l_context = m_context.load();
	if (!l_context) {
		return;
	}
	// Wrapped with its topic, or the payload alone (a text stays a text)
	const auto l_content = [&](const AdapterRoute& p_route) {
		cam::json l_payload = payload_value(p_payload, p_length);
		if (p_route.m_payload_only) {
			return l_payload.is_string() ? MessageContent(l_payload.get<std::string>())
										 : MessageContent(std::make_shared<const cam::json>(std::move(l_payload)));
		}
		return MessageContent(
			std::make_shared<const cam::json>(cam::json{{"topic", p_topic}, {"payload", std::move(l_payload)}}));
	};
	// A question first: a topic of both lists is asked
	for (const AdapterRoute& l_route: m_config.m_ask) {
		if (!matches(l_route.m_pattern, p_topic)) {
			continue;
		}
		if (p_response_topic.empty()) {
			m_no_response_topic.fetch_add(1);
			return;
		}
		// Not asked beyond the bound: only this thread, the one of the network, adds to the questions
		if (m_config.m_max_questions != 0) {
			const std::lock_guard<std::mutex> l_lock(m_client->m_questions_mutex);
			if (m_client->m_questions.size() >= m_config.m_max_questions) {
				m_refused.fetch_add(1);
				return;
			}
		}
		Client::Question l_question{l_context->ask_by_name(l_route.m_agent, l_content(l_route), m_config.m_ask_timeout),
									p_response_topic, std::move(p_correlation)};
		m_asked.fetch_add(1);
		{
			const std::lock_guard<std::mutex> l_lock(m_client->m_questions_mutex);
			m_client->m_questions.push_back(std::move(l_question));
		}
		m_client->m_questions_condition.notify_one();
		return;
	}
	for (const AdapterRoute& l_route: m_config.m_push) {
		if (!matches(l_route.m_pattern, p_topic)) {
			continue;
		}
		if (l_context->send_by_name(l_route.m_agent, l_content(l_route))) {
			m_pushed.fetch_add(1);
		} else {
			m_refused.fetch_add(1);
		}
		return;
	}
}

void cam::MqttAdapter::answer_loop() {
	while (true) {
		Client::Question l_question;
		{
			std::unique_lock<std::mutex> l_lock(m_client->m_questions_mutex);
			m_client->m_questions_condition.wait(
				l_lock, [this] { return m_client->m_stopping || !m_client->m_questions.empty(); });
			if (m_client->m_stopping) {
				return;  // the questions left wait no more: their replies are dropped
			}
			l_question = std::move(m_client->m_questions.front());
			m_client->m_questions.pop_front();
		}
		// The reply comes by the deadline of the request; a stop does not wait for it
		while (l_question.m_reply.wait_for(std::chrono::milliseconds(20)) != std::future_status::ready) {
			const std::lock_guard<std::mutex> l_lock(m_client->m_questions_mutex);
			if (m_client->m_stopping) {
				return;
			}
		}
		const auto l_reply = l_question.m_reply.get();
		if (!l_reply) {
			m_unanswered.fetch_add(1);
			continue;
		}
		const std::string l_text = reply_text(*l_reply.value());
		mosquitto_property* l_properties = nullptr;
		if (!l_question.m_correlation.empty()) {
			mosquitto_property_add_binary(&l_properties, MQTT_PROP_CORRELATION_DATA, l_question.m_correlation.data(),
										  static_cast<std::uint16_t>(l_question.m_correlation.size()));
		}
		const int l_rc = mosquitto_publish_v5(m_client->m_handle, nullptr, l_question.m_response_topic.c_str(),
											  static_cast<int>(l_text.size()), l_text.data(), QOS, false, l_properties);
		mosquitto_property_free_all(&l_properties);
		if (l_rc == MOSQ_ERR_SUCCESS) {
			m_answered.fetch_add(1);
		} else {
			m_refused.fetch_add(1);
		}
	}
}

void cam::MqttAdapter::receive(const MessagePointer& p_message) {
	// {"topic": "...", "payload": ..., "retain": false}, as a JSON value or a JSON text
	cam::json l_order = p_message->kind() == ContentKind::Json
							? p_message->as_json()
							: cam::json::parse(p_message->to_string(), nullptr, false);
	if (!m_client || l_order.is_discarded() || !l_order.is_object() || !l_order.contains("topic") ||
		!l_order["topic"].is_string()) {
		m_refused.fetch_add(1);
		return;
	}
	const std::string l_topic = l_order["topic"].get<std::string>();
	const std::string l_text = l_order.contains("payload") ? payload_text(l_order["payload"]) : std::string();
	const bool l_retain = l_order.value("retain", false);
	const int l_rc = mosquitto_publish_v5(m_client->m_handle, nullptr, l_topic.c_str(), static_cast<int>(l_text.size()),
										  l_text.data(), QOS, l_retain, nullptr);
	if (l_rc == MOSQ_ERR_SUCCESS) {
		m_published.fetch_add(1);
	} else {
		m_refused.fetch_add(1);
	}
}

cam::MqttAdapterStatistics cam::MqttAdapter::statistics() const {
	return {m_pushed.load(),    m_asked.load(),  m_answered.load(), m_unanswered.load(), m_no_response_topic.load(),
			m_published.load(), m_refused.load()};
}
