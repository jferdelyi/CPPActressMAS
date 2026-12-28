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

// The MQTT adapter (docs/ADAPTERS.md) on the broker given by CAM_MQTT_HOST and CAM_MQTT_PORT: the external bus is played
// by a client of libmosquitto. The bus pushes to an agent, asks an agent through MQTT 5 request and response, and an
// agent acts on the bus; the limits are counted. Skips (exit code 77) without a broker.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include <mosquitto.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/mqtt/MqttAdapter.h>

#include "Recorder.hpp"
#include "environment.hpp"
#include "tcp_probe.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;

	std::string g_host;
	std::uint16_t g_port = 0;
	int g_tls_port = 0;  // 0: the broker is not reached over TLS
	std::string g_ca_file;
	std::string g_other_ca_file;
	std::string g_prefix;  // the topics of this process, a random suffix: two runs may share the broker
	cam::test::Recorder g_recorder;

	// The external bus: a client of libmosquitto that publishes, with a response topic and correlation data when asked,
	// and keeps what it receives. Ready once the broker acknowledged the connection: libmosquitto reads what the
	// acknowledgement sets on the thread that publishes.
	class Bus {
	public:
		struct Seen {
			std::string m_topic;
			std::string m_payload;
			std::string m_correlation;
		};

		Bus() {
			mosquitto_lib_init();
			m_handle = mosquitto_new(nullptr, true, this);
			mosquitto_int_option(m_handle, MOSQ_OPT_PROTOCOL_VERSION, MQTT_PROTOCOL_V5);
			mosquitto_connect_v5_callback_set(m_handle, &Bus::on_connect);
			mosquitto_message_v5_callback_set(m_handle, &Bus::on_message);
			mosquitto_subscribe_v5_callback_set(m_handle, &Bus::on_subscribe);
			mosquitto_threaded_set(m_handle, true);
			if (mosquitto_connect_bind_v5(m_handle, g_host.c_str(), g_port, 30, nullptr, nullptr) != MOSQ_ERR_SUCCESS) {
				return;
			}
			m_loop = std::thread([this] { (void) mosquitto_loop_forever(m_handle, -1, 1); });
			std::unique_lock<std::mutex> l_lock(m_mutex);
			m_connected = m_condition.wait_for(l_lock, 5s, [this] { return m_connack; }) && m_connack_reason == 0;
		}

		~Bus() {
			// The loop returns on the disconnection. Its thread is ours: mosquitto_loop_stop does not wait for one that ended by
			// itself, and the client would be destroyed under it
			(void) mosquitto_disconnect_v5(m_handle, 0, nullptr);
			if (m_loop.joinable()) {
				m_loop.join();
			}
			mosquitto_destroy(m_handle);
			mosquitto_lib_cleanup();
		}

		Bus(const Bus&) = delete;
		Bus& operator=(const Bus&) = delete;

		[[nodiscard]] bool connected() const { return m_connected; }

		// Subscribed once the broker acknowledged it
		bool subscribe(const std::string& p_filter) {
			int l_mid = 0;
			if (mosquitto_subscribe_v5(m_handle, &l_mid, p_filter.c_str(), 1, 0, nullptr) != MOSQ_ERR_SUCCESS) {
				return false;
			}
			std::unique_lock<std::mutex> l_lock(m_mutex);
			return m_condition.wait_for(l_lock, 5s, [&] { return m_acknowledged >= l_mid; });
		}

		bool publish(const std::string& p_topic, const std::string& p_payload, const std::string& p_response_topic = {},
					 const std::string& p_correlation = {}) {
			mosquitto_property* l_properties = nullptr;
			if (!p_response_topic.empty()) {
				mosquitto_property_add_string(&l_properties, MQTT_PROP_RESPONSE_TOPIC, p_response_topic.c_str());
			}
			if (!p_correlation.empty()) {
				mosquitto_property_add_binary(&l_properties, MQTT_PROP_CORRELATION_DATA, p_correlation.data(),
											  static_cast<std::uint16_t>(p_correlation.size()));
			}
			const int l_rc =
				mosquitto_publish_v5(m_handle, nullptr, p_topic.c_str(), static_cast<int>(p_payload.size()),
									 p_payload.data(), 1, false, l_properties);
			mosquitto_property_free_all(&l_properties);
			return l_rc == MOSQ_ERR_SUCCESS;
		}

		[[nodiscard]] std::vector<Seen> seen() const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			return m_seen;
		}

		[[nodiscard]] bool has_seen(const std::string& p_topic) const {
			for (const auto& l_seen: seen()) {
				if (l_seen.m_topic == p_topic) {
					return true;
				}
			}
			return false;
		}

	private:
		static void on_connect(struct mosquitto*, void* p_object, const int p_reason, int, const mosquitto_property*) {
			auto& l_bus = *static_cast<Bus*>(p_object);
			const std::lock_guard<std::mutex> l_lock(l_bus.m_mutex);
			l_bus.m_connack = true;
			l_bus.m_connack_reason = p_reason;
			l_bus.m_condition.notify_all();
		}

		static void on_message(struct mosquitto*, void* p_object, const struct mosquitto_message* p_message,
							   const mosquitto_property* p_properties) {
			auto& l_bus = *static_cast<Bus*>(p_object);
			void* l_correlation = nullptr;
			std::uint16_t l_length = 0;
			(void) mosquitto_property_read_binary(p_properties, MQTT_PROP_CORRELATION_DATA, &l_correlation, &l_length,
												  false);
			Seen l_seen{p_message->topic,
						std::string(static_cast<const char*>(p_message->payload),
									static_cast<std::size_t>(p_message->payloadlen)),
						l_correlation ? std::string(static_cast<const char*>(l_correlation), l_length) : std::string()};
			std::free(l_correlation);
			const std::lock_guard<std::mutex> l_lock(l_bus.m_mutex);
			l_bus.m_seen.push_back(std::move(l_seen));
		}

		static void on_subscribe(struct mosquitto*, void* p_object, const int p_mid, int, const int*,
								 const mosquitto_property*) {
			auto& l_bus = *static_cast<Bus*>(p_object);
			const std::lock_guard<std::mutex> l_lock(l_bus.m_mutex);
			l_bus.m_acknowledged = p_mid;
			l_bus.m_condition.notify_all();
		}

		struct mosquitto* m_handle = nullptr;
		std::thread m_loop;  // the network thread
		bool m_connected = false;
		mutable std::mutex m_mutex;
		std::condition_variable m_condition;
		bool m_connack = false;
		int m_connack_reason = -1;
		int m_acknowledged = 0;
		std::vector<Seen> m_seen;
	};

	// Keeps what the bus pushes; answers a question with its state.
	struct Supervisor final : cam::Agent {
		explicit Supervisor(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			const cam::json& l_content = p_message->as_json();
			g_recorder.record(name() + ":" + l_content.dump());
			if (l_content.value("topic", std::string()).find("/question") != std::string::npos) {
				(void) send(p_message->sender(), cam::json{{"etat", "ok"}, {"vu", l_content["payload"]}});
			}
		}
	};

	// Never answers.
	struct Mute final : cam::Agent {
		explicit Mute(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer&) override {}
	};

	// Acts on the bus when told to: an order to the adapter, or a text that is not one.
	struct Actor final : cam::Agent {
		explicit Actor(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			if (p_message->as_text() == "go") {
				(void) send_by_name("bornes", cam::json{{"topic", g_prefix + "/bornes/07/consigne"}, {"payload", 11}});
			} else {
				(void) send_by_name("bornes", std::string("pas un ordre"));
			}
		}
	};

	// What the outside may ask
	void open_requests(cam::Environment& p_site) {
		p_site.answer_by("superviseur", "superviseur");
		p_site.answer_by("muet", "muet");
	}

	// Runs an environment in a thread; stops it and waits for its end when the test case ends, passed or failed.
	struct Started {
		explicit Started(cam::Environment& p_environment) :
				m_environment(p_environment),
				m_thread(&cam::Environment::start, &p_environment) {}
		Started(const Started&) = delete;
		Started& operator=(const Started&) = delete;
		~Started() {
			m_environment.stop();
			m_thread.join();
		}
		cam::Environment& m_environment;
		std::thread m_thread;
	};

	cam::EnvironmentConfig site() {
		return {.m_mode = cam::Mode::Sequential, .m_stop_if_empty = false};
	}

	cam::MqttAdapterConfig bornes() {
		return {.m_host = g_host,
				.m_port = g_port,
				.m_push = {{g_prefix + "/bornes/+/puissance", "superviseur"}},
				.m_ask = {{g_prefix + "/bornes/+/question", "superviseur"}, {g_prefix + "/muet/question", "muet"}},
				.m_ask_timeout = 300ms};
	}

}  // namespace

TEST_CASE("the bus pushes to an agent, asks an agent through MQTT 5, and an agent acts on the bus") {
	g_recorder.clear();
	Bus l_bus;
	REQUIRE(l_bus.connected());
	REQUIRE(l_bus.subscribe(g_prefix + "/bornes/+/consigne"));
	REQUIRE(l_bus.subscribe(g_prefix + "/reponses/#"));
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("superviseur");
	const cam::AgentId l_actor = l_site.add<Actor>("acteur");
	const auto l_adapter = std::make_shared<cam::MqttAdapter>("bornes", bornes());
	REQUIRE(l_site.attach(l_adapter));
	const Started l_started(l_site);
	// Pushes: a JSON payload, then a text
	REQUIRE(l_bus.publish(g_prefix + "/bornes/07/puissance", "42"));
	REQUIRE(l_bus.publish(g_prefix + "/bornes/08/puissance", "bonjour"));
	CHECK(cam::test::wait_until([] { return g_recorder.entries().size() == 2; }, 5s));
	CHECK(g_recorder.contains("superviseur:{\"payload\":42,\"topic\":\"" + g_prefix + "/bornes/07/puissance\"}"));
	CHECK(g_recorder.contains("superviseur:{\"payload\":\"bonjour\",\"topic\":\"" + g_prefix +
							  "/bornes/08/puissance\"}"));
	// Asks: the reply comes back on the response topic with the correlation data of the question
	REQUIRE(l_bus.publish(g_prefix + "/bornes/07/question", "{\"q\":\"etat\"}", g_prefix + "/reponses/1", "c1"));
	CHECK(cam::test::wait_until([&] { return l_bus.has_seen(g_prefix + "/reponses/1"); }, 5s));
	for (const auto& l_seen: l_bus.seen()) {
		if (l_seen.m_topic == g_prefix + "/reponses/1") {
			CHECK(cam::json::parse(l_seen.m_payload) == cam::json{{"etat", "ok"}, {"vu", {{"q", "etat"}}}});
			CHECK(l_seen.m_correlation == "c1");
		}
	}
	// Acts: an order of an agent is published
	REQUIRE(l_site.send(cam::AgentId::generate(), l_actor, std::string("go")));
	CHECK(cam::test::wait_until([&] { return l_bus.has_seen(g_prefix + "/bornes/07/consigne"); }, 5s));
	for (const auto& l_seen: l_bus.seen()) {
		if (l_seen.m_topic == g_prefix + "/bornes/07/consigne") {
			CHECK(l_seen.m_payload == "11");
		}
	}
	const auto l_statistics = l_adapter->statistics();
	CHECK(l_statistics.m_pushed == 2);
	CHECK(l_statistics.m_asked == 1);
	CHECK(l_statistics.m_answered == 1);
	CHECK(l_statistics.m_published == 1);
	CHECK(l_statistics.m_refused == 0);
}

TEST_CASE("the bus asks the administration service through a route with the payload alone") {
	Bus l_bus;
	REQUIRE(l_bus.connected());
	REQUIRE(l_bus.subscribe(g_prefix + "/admin/reponses/#"));
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("superviseur");
	cam::MqttAdapterConfig l_config = bornes();
	l_config.m_ask.push_back({g_prefix + "/admin", "cam-admin", true});
	const auto l_adapter = std::make_shared<cam::MqttAdapter>("bornes", l_config);
	REQUIRE(l_site.attach(l_adapter));
	const Started l_started(l_site);
	// A tool that knows nothing of CAM but MQTT 5: a request of the administration channel, as a payload
	REQUIRE(l_bus.publish(g_prefix + "/admin", R"({"cam-admin": 1, "op": "agents"})", g_prefix + "/admin/reponses/1",
						  "a1"));
	CHECK(cam::test::wait_until([&] { return l_bus.has_seen(g_prefix + "/admin/reponses/1"); }, 5s));
	for (const auto& l_seen: l_bus.seen()) {
		if (l_seen.m_topic == g_prefix + "/admin/reponses/1") {
			const cam::json l_answer = cam::json::parse(l_seen.m_payload);
			REQUIRE(l_answer.contains("agents"));
			REQUIRE(l_answer["agents"].size() == 1);
			CHECK(l_answer["agents"][0]["name"] == "superviseur");
			CHECK(l_seen.m_correlation == "a1");
		}
	}
	CHECK(l_adapter->statistics().m_answered == 1);
}

TEST_CASE("a question without a response topic, a question left unanswered and an order that is not one are counted") {
	g_recorder.clear();
	Bus l_bus;
	REQUIRE(l_bus.connected());
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("superviseur");
	l_site.add<Mute>("muet");
	const cam::AgentId l_actor = l_site.add<Actor>("acteur");
	const auto l_adapter = std::make_shared<cam::MqttAdapter>("bornes", bornes());
	REQUIRE(l_site.attach(l_adapter));
	const Started l_started(l_site);
	REQUIRE(l_bus.publish(g_prefix + "/bornes/09/question", "{\"q\":\"etat\"}"));  // no response topic
	REQUIRE(l_bus.publish(g_prefix + "/muet/question", "?", g_prefix + "/reponses/2", "c2"));
	REQUIRE(l_site.send(cam::AgentId::generate(), l_actor, std::string("autre chose")));
	CHECK(cam::test::wait_until(
		[&] {
			const auto l_statistics = l_adapter->statistics();
			return l_statistics.m_no_response_topic == 1 && l_statistics.m_unanswered == 1 &&
				   l_statistics.m_refused == 1;
		},
		5s));
	const auto l_statistics = l_adapter->statistics();
	CHECK(l_statistics.m_no_response_topic == 1);
	CHECK(l_statistics.m_unanswered == 1);
	CHECK(l_statistics.m_refused == 1);
	CHECK(l_statistics.m_answered == 0);
	CHECK(l_statistics.m_published == 0);
}

TEST_CASE("offline, a push to a request nobody answers is refused and counted") {
	Bus l_bus;
	REQUIRE(l_bus.connected());
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("superviseur");
	cam::MqttAdapterConfig l_config = bornes();
	l_config.m_push.push_back({g_prefix + "/personne", "personne"});
	const auto l_adapter = std::make_shared<cam::MqttAdapter>("bornes", l_config);
	REQUIRE(l_site.attach(l_adapter));
	const Started l_started(l_site);
	REQUIRE(l_bus.publish(g_prefix + "/personne", "42"));
	CHECK(cam::test::wait_until([&] { return l_adapter->statistics().m_refused == 1; }, 5s));
	CHECK(l_adapter->statistics().m_pushed == 0);
}

TEST_CASE("a question beyond the queue of the adapter is not asked, and counted") {
	Bus l_bus;
	REQUIRE(l_bus.connected());
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Mute>("muet");
	cam::MqttAdapterConfig l_config = bornes();
	l_config.m_max_questions = 1;
	l_config.m_ask_timeout = 1500ms;
	const auto l_adapter = std::make_shared<cam::MqttAdapter>("bornes", l_config);
	REQUIRE(l_site.attach(l_adapter));
	const Started l_started(l_site);
	// The first question is awaited, the second waits its turn, the third is not asked
	REQUIRE(l_bus.publish(g_prefix + "/muet/question", "1", g_prefix + "/reponses/1", "q1"));
	REQUIRE(cam::test::wait_until([&] { return l_adapter->statistics().m_asked == 1; }, 5s));
	std::this_thread::sleep_for(100ms);  // taken from the queue by the thread that awaits the replies
	REQUIRE(l_bus.publish(g_prefix + "/muet/question", "2", g_prefix + "/reponses/2", "q2"));
	REQUIRE(l_bus.publish(g_prefix + "/muet/question", "3", g_prefix + "/reponses/3", "q3"));
	CHECK(cam::test::wait_until([&] { return l_adapter->statistics().m_refused == 1; }, 5s));
	CHECK(l_adapter->statistics().m_asked == 2);
}

TEST_CASE("an adapter whose broker does not answer is not attached") {
	cam::Environment l_site(site());
	open_requests(l_site);
	cam::MqttAdapterConfig l_config = bornes();
	l_config.m_port = 1;  // nothing listens there
	l_config.m_connect_timeout = 1s;
	const auto l_attached = l_site.attach(std::make_shared<cam::MqttAdapter>("bornes", l_config));
	REQUIRE_FALSE(l_attached);
	CHECK(l_attached.error().m_category == cam::ErrorCategory::Transport);
}

TEST_CASE("over TLS, the adapter checks the certificate of the broker against the authority given") {
	if (g_tls_port == 0) {
		MESSAGE("skipped: CAM_MQTT_TLS_PORT, CAM_MQTT_CA_FILE and CAM_MQTT_OTHER_CA_FILE not set");
		return;
	}
	g_recorder.clear();
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("superviseur");
	cam::MqttAdapterConfig l_config = bornes();
	l_config.m_port = static_cast<std::uint16_t>(g_tls_port);
	l_config.m_tls = true;
	SUBCASE("the authority that signed it: the bus pushes") {
		l_config.m_ca_file = g_ca_file;
		Bus l_bus;
		REQUIRE(l_bus.connected());
		REQUIRE(l_site.attach(std::make_shared<cam::MqttAdapter>("bornes", l_config)));
		const Started l_started(l_site);
		REQUIRE(l_bus.publish(g_prefix + "/bornes/07/puissance", "42"));
		CHECK(cam::test::wait_until([] { return g_recorder.entries().size() == 1; }, 5s));
	}
	SUBCASE("another authority: refused at once, which says why") {
		l_config.m_ca_file = g_other_ca_file;
		l_config.m_connect_timeout = 20s;
		const auto l_start = std::chrono::steady_clock::now();
		const auto l_attached = l_site.attach(std::make_shared<cam::MqttAdapter>("bornes", l_config));
		CHECK(std::chrono::steady_clock::now() - l_start < 5s);
		REQUIRE_FALSE(l_attached);
		INFO(l_attached.error().m_message);
		CHECK(l_attached.error().m_message.find("certificate") != std::string::npos);
	}
	SUBCASE("the check off: accepted, encrypted but trusting anyone") {
		l_config.m_ca_file = g_other_ca_file;
		l_config.m_verify_peer = false;
		CHECK(l_site.attach(std::make_shared<cam::MqttAdapter>("bornes", l_config)));
	}
}

int main(int argc, char** argv) {
	const auto l_host = cam::test::environment_variable("CAM_MQTT_HOST");
	const auto l_port = cam::test::environment_variable("CAM_MQTT_PORT");
	if (!l_host || !l_port) {
		std::cout << "SKIP: CAM_MQTT_HOST and CAM_MQTT_PORT are not set; the MQTT tests need a broker\n";
		return 77;
	}
	if (!cam::test::tcp_port_open(*l_host, std::atoi(l_port->c_str()), 2s)) {
		std::cout << "SKIP: no broker answers on " << *l_host << ":" << *l_port << "\n";
		return 77;
	}
	g_host = *l_host;
	g_port = static_cast<std::uint16_t>(std::atoi(l_port->c_str()));
	const auto l_tls_port = cam::test::environment_variable("CAM_MQTT_TLS_PORT");
	const auto l_ca_file = cam::test::environment_variable("CAM_MQTT_CA_FILE");
	const auto l_other_ca_file = cam::test::environment_variable("CAM_MQTT_OTHER_CA_FILE");
	if (l_tls_port && l_ca_file && l_other_ca_file) {
		g_tls_port = std::atoi(l_tls_port->c_str());
		g_ca_file = *l_ca_file;
		g_other_ca_file = *l_other_ca_file;
	}
	std::random_device l_device;  // unseeded: a name that no other run has
	g_prefix = "cam-test-adapter-" + std::to_string(l_device() % 1000000);
	doctest::Context l_context(argc, argv);
	return l_context.run();
}
