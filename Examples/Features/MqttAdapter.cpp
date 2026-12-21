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

// C++ feature example (no C# original): an MQTT adapter (docs/ADAPTERS.md) between a site of charging stations on an
// MQTT broker and a supervisor agent. The stations push their power, the supervisor lowers the setpoint of a station
// that draws too much (the agent acts on the bus), and an operator asks the supervisor for the state of the site through
// MQTT 5 request and response. The stations and the operator are played by a client of libmosquitto of this program.
//   MqttAdapter [host port]   the broker; by default CAM_MQTT_HOST and CAM_MQTT_PORT, else 127.0.0.1 1883
// Exits with 77 when no broker answers.

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>

#include <mosquitto.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/mqtt/MqttAdapter.h>

namespace {

	using namespace std::chrono_literals;

	std::string g_site;  // the topics of this run

	// Lowers the setpoint of a station that draws more than 40 kW; answers the state of the site.
	class Supervisor final : public cam::Agent {
		private:
			int m_stations_seen = 0;

		public:
			explicit Supervisor(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				const json& l_content = p_message->as_json();
				const std::string l_topic = l_content["topic"].get<std::string>();
				if (l_topic.ends_with("/power")) {
					// site/<run>/stations/<id>/power
					const std::string l_station = l_topic.substr(0, l_topic.size() - std::string("/power").size());
					++m_stations_seen;
					if (l_content["payload"].get<double>() > 40.0) {
						(void) send_by_name("stations", json{{"topic", l_station + "/setpoint"}, {"payload", 32}});
					}
				} else if (l_topic.ends_with("/state")) {
					(void) send(p_message->get_sender(), json{{"stations", m_stations_seen}, {"state", "supervised"}});
				}
			}
	};

	// The stations and the operator: a client of libmosquitto that publishes and keeps what it receives.
	class Field {
		private:
			struct mosquitto* m_handle = nullptr;
			std::mutex m_mutex;
			std::condition_variable m_condition;
			std::string m_setpoint;
			std::string m_answer;
			bool m_connected = false;
			int m_subscribed = 0;

			static void on_connect(struct mosquitto*, void* p_object, int, int, const mosquitto_property*) {
				auto& l_field = *static_cast<Field*>(p_object);
				const std::lock_guard<std::mutex> l_lock(l_field.m_mutex);
				l_field.m_connected = true;
				l_field.m_condition.notify_all();
			}

			static void on_message(struct mosquitto*, void* p_object, const struct mosquitto_message* p_message,
								   const mosquitto_property*) {
				auto& l_field = *static_cast<Field*>(p_object);
				const std::string l_topic = p_message->topic;
				const std::string l_payload(static_cast<const char*>(p_message->payload),
											static_cast<std::size_t>(p_message->payloadlen));
				const std::lock_guard<std::mutex> l_lock(l_field.m_mutex);
				(l_topic.ends_with("/setpoint") ? l_field.m_setpoint : l_field.m_answer) = l_payload;
				l_field.m_condition.notify_all();
			}

			static void on_subscribe(struct mosquitto*, void* p_object, int, int, const int*,
									 const mosquitto_property*) {
				auto& l_field = *static_cast<Field*>(p_object);
				const std::lock_guard<std::mutex> l_lock(l_field.m_mutex);
				++l_field.m_subscribed;
				l_field.m_condition.notify_all();
			}

		public:
			Field(const std::string& p_host, const int p_port) {
				mosquitto_lib_init();
				m_handle = mosquitto_new(nullptr, true, this);
				mosquitto_int_option(m_handle, MOSQ_OPT_PROTOCOL_VERSION, MQTT_PROTOCOL_V5);
				mosquitto_connect_v5_callback_set(m_handle, &Field::on_connect);
				mosquitto_message_v5_callback_set(m_handle, &Field::on_message);
				mosquitto_subscribe_v5_callback_set(m_handle, &Field::on_subscribe);
				(void) mosquitto_connect_bind_v5(m_handle, p_host.c_str(), p_port, 30, nullptr, nullptr);
				(void) mosquitto_loop_start(m_handle);
				// Subscribed once the broker acknowledged the connection: libmosquitto reads what the acknowledgement sets on the
				// thread that subscribes
				std::unique_lock<std::mutex> l_lock(m_mutex);
				(void) m_condition.wait_for(l_lock, 5s, [this] { return m_connected; });
				l_lock.unlock();
				(void) mosquitto_subscribe_v5(m_handle, nullptr, (g_site + "/stations/+/setpoint").c_str(), 1, 0,
											  nullptr);
				(void) mosquitto_subscribe_v5(m_handle, nullptr, (g_site + "/operator/answers").c_str(), 1, 0, nullptr);
				l_lock.lock();
				(void) m_condition.wait_for(l_lock, 5s, [this] { return m_subscribed == 2; });
			}

			~Field() {
				// The loop returns on the disconnection: never cancelled, a loop cancelled while it writes leaves a mutex locked
				(void) mosquitto_disconnect_v5(m_handle, 0, nullptr);
				(void) mosquitto_loop_stop(m_handle, false);
				mosquitto_destroy(m_handle);
				mosquitto_lib_cleanup();
			}

			Field(const Field&) = delete;
			Field& operator=(const Field&) = delete;

			void publish(const std::string& p_topic, const std::string& p_payload,
						 const std::string& p_response_topic = {}) {
				mosquitto_property* l_properties = nullptr;
				if (!p_response_topic.empty()) {
					mosquitto_property_add_string(&l_properties, MQTT_PROP_RESPONSE_TOPIC, p_response_topic.c_str());
				}
				(void) mosquitto_publish_v5(m_handle, nullptr, p_topic.c_str(), static_cast<int>(p_payload.size()),
											p_payload.data(), 1, false, l_properties);
				mosquitto_property_free_all(&l_properties);
			}

			// What came back, once both came or after the delay
			std::pair<std::string, std::string> wait(const std::chrono::milliseconds p_delay) {
				std::unique_lock<std::mutex> l_lock(m_mutex);
				(void) m_condition.wait_for(l_lock, p_delay,
											[this] { return !m_setpoint.empty() && !m_answer.empty(); });
				return {m_setpoint, m_answer};
			}
	};

}  // namespace

int main(int argc, char** argv) {
	const char* l_env_host = std::getenv("CAM_MQTT_HOST");
	const char* l_env_port = std::getenv("CAM_MQTT_PORT");
	const std::string l_host = argc > 2 ? argv[1] : (l_env_host ? l_env_host : "127.0.0.1");
	const int l_port = argc > 2 ? std::atoi(argv[2]) : (l_env_port ? std::atoi(l_env_port) : 1883);
	std::random_device l_device;
	g_site = "site/run-" + std::to_string(l_device() % 1000000);

	// The site: a supervisor, and the adapter between it and the broker
	cam::Environment l_site({.m_mode = cam::EnvironmentMasMode::Sequential, .m_stop_if_empty = false});
	l_site.add<Supervisor>("supervisor");
	const auto l_stations = std::make_shared<cam::MqttAdapter>(
		"stations", cam::MqttAdapterConfig{
						.m_host = l_host,
						.m_port = static_cast<std::uint16_t>(l_port),
						.m_push = {{g_site + "/stations/+/power", "supervisor"}},  // the stations push their power
						.m_ask = {{g_site + "/operator/state", "supervisor"}}});  // the operator asks (MQTT 5)
	if (const auto l_attached = l_site.attach(l_stations); !l_attached) {
		std::cout << "SKIP: no broker answers on " << l_host << ":" << l_port << " (" << l_attached.error().m_message
				  << ")" << std::endl;
		return 77;
	}
	std::thread l_simulation(&cam::Environment::start, &l_site);

	Field l_field(l_host, l_port);
	l_field.publish(g_site + "/stations/07/power", "48.5");  // too much
	l_field.publish(g_site + "/stations/08/power", "22");
	std::this_thread::sleep_for(200ms);  // both powers seen before the question
	l_field.publish(g_site + "/operator/state", "{}", g_site + "/operator/answers");
	const auto [l_setpoint, l_answer] = l_field.wait(5s);

	l_site.stop();
	l_simulation.join();
	std::cout << "station 07 setpoint: " << l_setpoint << std::endl;
	std::cout << "operator answer: " << l_answer << std::endl;
	const auto l_statistics = l_stations->statistics();
	std::cout << l_statistics.m_pushed << " pushed, " << l_statistics.m_answered << " answered, "
			  << l_statistics.m_published << " published" << std::endl;
	return l_setpoint == "32" && !l_answer.empty() ? 0 : 1;
}
