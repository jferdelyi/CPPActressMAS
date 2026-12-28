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

// The supervisor of main.cpp, unchanged, behind an MQTT adapter (docs/ADAPTERS.md) instead of a REST one. The stations
// push their power on a broker, the supervisor lowers the setpoint of a station that draws too much (it publishes on the
// bus), and an operator asks the state of the site through MQTT 5 request and response. The stations and the operator
// are played by a client of libmosquitto, in this program.
//   AdapterMqtt [host port]   the broker; by default CAM_MQTT_HOST and CAM_MQTT_PORT, else 127.0.0.1 1883
// Exits with 77 when no broker answers.

#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <system_error>
#include <thread>

#include <mosquitto.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/mqtt/MqttAdapter.h>

#include "Supervisor.hpp"

namespace {

	using namespace std::chrono_literals;

	std::string g_site;  // the topics of this run

	// The stations and the operator: a client of libmosquitto that publishes and keeps what it receives.
	class Field {
		private:
			struct mosquitto* m_handle = nullptr;
			std::thread m_loop;  // the network thread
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
				(void) mosquitto_threaded_set(m_handle, true);
				m_loop = std::thread([this] { (void) mosquitto_loop_forever(m_handle, -1, 1); });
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
				// The loop returns on the disconnection. Its thread is ours: mosquitto_loop_stop does not wait for one that ended
				// by itself, and the client would be destroyed under it
				(void) mosquitto_disconnect_v5(m_handle, 0, nullptr);
				m_loop.join();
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
	const std::string l_port_text = argc > 2 ? argv[2] : (l_env_port ? l_env_port : "1883");
	std::uint16_t l_port = 0;
	const char* const l_end = l_port_text.data() + l_port_text.size();
	if (const auto l_read = std::from_chars(l_port_text.data(), l_end, l_port);
		l_read.ec != std::errc() || l_read.ptr != l_end) {
		std::cout << "not a port: " << l_port_text << std::endl;
		return 1;
	}
	std::random_device l_device;
	g_site = "site/run-" + std::to_string(l_device() % 1000000);

	cam::Environment l_site({.m_stop_if_empty = false});
	l_site.add<site::Supervisor>("supervisor", "stations", "topic");

	//! [mqtt]
	l_site.answer_by("power", "supervisor");
	l_site.answer_by("state", "supervisor");
	// The same supervisor: only the adapter changes, and the key of its messages ("topic")
	const auto l_stations = std::make_shared<cam::MqttAdapter>(
		"stations", cam::MqttAdapterConfig{.m_host = l_host,
										   .m_port = l_port,
										   .m_push = {{g_site + "/stations/+/power", "power"}},
										   .m_ask = {{g_site + "/operator/state", "state"}}});
	if (const auto l_attached = l_site.attach(l_stations); !l_attached) {
		std::cout << "SKIP: no broker answers on " << l_host << ":" << l_port << " (" << l_attached.error().m_message
				  << ")" << std::endl;
		return 77;
	}
	//! [mqtt]
	cam::Run l_simulation = l_site.start_in_background();

	Field l_field(l_host, l_port);
	l_field.publish(g_site + "/stations/07/power", "48.5");  // too much
	l_field.publish(g_site + "/stations/08/power", "22");
	std::this_thread::sleep_for(200ms);  // both powers seen before the question
	l_field.publish(g_site + "/operator/state", "{}", g_site + "/operator/answers");
	const auto [l_setpoint, l_answer] = l_field.wait(5s);

	l_site.stop();
	l_simulation.wait();
	std::cout << "station 07 setpoint: " << l_setpoint << std::endl;
	std::cout << "operator answer: " << l_answer << std::endl;
	const auto l_statistics = l_stations->statistics();
	std::cout << l_statistics.m_pushed << " pushed, " << l_statistics.m_answered << " answered, "
			  << l_statistics.m_published << " published" << std::endl;
	return l_setpoint == "32" && !l_answer.empty() ? 0 : 1;
}
