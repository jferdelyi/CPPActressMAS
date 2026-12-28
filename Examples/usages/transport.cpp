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

// A transport of one's own, from end to end: each passage is quoted by the reference (Transport.h, PresenceCache.h,
// Worker.h, Endpoint.h, Facade.h). The transports of transports/ are the complete ones.

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Environment.h>
#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/Transport.h>
#include <CPPActressMAS/transport/network/PresenceCache.h>
#include <CPPActressMAS/transport/network/Worker.h>
#include <CPPActressMAS/util/Identifier.h>

namespace {

	using namespace std::chrono_literals;
	using namespace cam;
	using namespace cam::transport;

	using Bytes = std::vector<std::uint8_t>;

	// The network of this file: whoever listens hears everything, its own words included, as on the radio
	class Air {
		private:
			std::mutex m_mutex;
			std::map<const void*, std::function<void(const std::string&, const Bytes&)>> m_listeners;

		public:
			void listen(const void* p_who, std::function<void(const std::string&, const Bytes&)> p_hear) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_listeners[p_who] = std::move(p_hear);
			}

			void leave(const void* p_who) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_listeners.erase(p_who);
			}

			void say(const std::string& p_key, const Bytes& p_bytes) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				for (const auto& [l_who, l_hear]: m_listeners) {
					l_hear(p_key, p_bytes);
				}
			}
	};

	//! [describe]
	// Carries the envelopes of its environments over the radio
	class RadioTransport final : public Transport {
		private:
			Air& m_air;
			TransportConfig m_config;
			std::shared_ptr<const EnvelopeCodec> m_codec;
			std::string m_node_id = cam::generate_uuid();
			std::atomic<bool> m_open{false};
			EndpointRegistry m_registry;  // the environments attached here
			PresenceCache m_presences;    // who is there, here and elsewhere
			Worker m_worker;              // the thread that handles what is heard

		public:
			RadioTransport(Air& p_air, TransportConfig p_config, std::shared_ptr<const EnvelopeCodec> p_codec) :
					m_air(p_air),
					m_config(std::move(p_config)),
					m_codec(std::move(p_codec)) {}
			~RadioTransport() override { (void) close(0ms); }

			[[nodiscard]] const char* name() const override { return "radio"; }
			[[nodiscard]] const std::string& node_id() const override { return m_node_id; }
			[[nodiscard]] const TransportConfig& config() const override { return m_config; }
			[[nodiscard]] std::shared_ptr<const EnvelopeCodec> codec() const override { return m_codec; }

			// Only what is true of this network
			[[nodiscard]] Capabilities capabilities() const override {
				return {.m_pubsub = true, .m_ordered_per_sender = true, .m_thread_safe_publish = true};
			}
			[[nodiscard]] bool is_connected() const override { return m_open; }
			//! [describe]

			//! [open]
			// The radio calls on the thread of whoever speaks: the work is left to the thread of this transport
			Result<void> open() override {
				if (!is_valid_namespace(m_config.m_namespace)) {
					return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "invalid namespace");
				}
				m_worker.start();
				m_air.listen(this, [this](const std::string& p_key, const Bytes& p_bytes) {
					m_worker.post([this, l_key = p_key, l_bytes = p_bytes] { hear(l_key, l_bytes); });
				});
				m_open = true;
				return {};
			}

			// Nothing arrives any more once it returns
			Result<void> close(std::chrono::milliseconds) override {
				m_open = false;
				m_air.leave(this);
				m_worker.stop();
				return {};
			}
			//! [open]

			//! [attach]
			// An environment comes: it learns who is already there
			Result<void> attach(Endpoint& p_endpoint) override {
				if (!m_open) {
					return make_error(ErrorCategory::State, ErrorCode::NotConnected, "the radio is off");
				}
				if (!m_registry.add(p_endpoint)) {
					return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "already attached");
				}
				m_presences.replay(p_endpoint);
				p_endpoint.push_event(TransportEvent::Connected);
				return {};
			}

			// It leaves: once remove() returns, nothing is being delivered to it
			Result<void> detach(Endpoint& p_endpoint) override {
				if (!m_registry.remove(p_endpoint)) {
					return make_error(ErrorCategory::State, ErrorCode::NotAttached, "not attached");
				}
				m_presences.forget(p_endpoint.environment_id());
				return {};
			}
			//! [attach]

			//! [publish]
			// First the environments of this transport, in memory; then the network, if somebody else is concerned
			Result<void> publish(const Endpoint& p_sender, const Address& p_address,
								 const Envelope& p_envelope) override {
				if (!m_open) {
					return make_error(ErrorCategory::State, ErrorCode::NotConnected, "the radio is off");
				}
				m_presences.remember(p_address, p_envelope);
				if (!m_registry.deliver_locally(&p_sender, p_address, p_envelope).m_needs_network) {
					return {};
				}
				return say(p_address, p_envelope);
			}

		private:
			Result<void> say(const Address& p_address, const Envelope& p_envelope) {
				const Result<Bytes> l_bytes = m_codec->encode(p_envelope);
				if (!l_bytes) {
					return l_bytes.error();
				}
				m_air.say(p_address.to_key(), l_bytes.value());
				return {};
			}
			//! [publish]

			//! [receive]
			// Something was heard, on the thread of this transport
			void hear(const std::string& p_key, Bytes p_bytes) {
				const std::optional<Address> l_address = Address::parse(p_key);
				if (!l_address || l_address->m_namespace != m_config.m_namespace) {
					return;  // not for us
				}
				if (l_address->m_kind != AddressKind::EnvPresence && l_address->m_kind != AddressKind::AllIn) {
					// For one environment: here or not. It decodes the bytes itself, at its turn boundary
					m_registry.with(l_address->m_target,
									[&](Endpoint& p_endpoint) { p_endpoint.deliver(*l_address, std::move(p_bytes)); });
					return;
				}
				const Result<Envelope> l_envelope = m_codec->decode(p_bytes, m_config.m_max_envelope_bytes);
				if (!l_envelope || m_registry.is_local(l_envelope.value().m_sender_environment)) {
					return;  // unreadable, or our own words
				}
				const bool l_is_new =
					l_address->m_kind == AddressKind::EnvPresence && !m_presences.find(l_address->m_target);
				m_presences.remember(*l_address, l_envelope.value());
				m_registry.deliver_locally(nullptr, *l_address, l_envelope.value());
				if (l_is_new) {
					introduce();
				}
			}

			// Somebody new: it has not heard our environments, which spoke before it came
			void introduce() {
				m_registry.for_each(nullptr, [this](const Endpoint& p_endpoint) {
					if (const auto l_presence = m_presences.find(p_endpoint.environment_id()); l_presence) {
						(void) say({AddressKind::EnvPresence, m_config.m_namespace, p_endpoint.environment_id()},
								   *l_presence);
					}
				});
			}
			//! [receive]
	};

	class Caller final : public cam::Agent {
		public:
			std::atomic<bool> m_has_answer{false};

			explicit Caller(const std::string& p_name) : Agent(p_name) {}

			void setup() override { (void) broadcast("anybody there?", {.m_scope = Scope::Network}); }

			void action(const cam::MessagePointer& p_message) override {
				if (p_message->as_text() == "loud and clear") {
					m_has_answer = true;
				}
			}
	};

	class Operator final : public cam::Agent {
		public:
			explicit Operator(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				(void) send(p_message->sender(), "loud and clear");
			}
	};

	bool wait_until(const std::function<bool()>& p_condition) {
		const auto l_until = std::chrono::steady_clock::now() + 10s;
		while (!p_condition()) {
			if (std::chrono::steady_clock::now() > l_until) {
				return false;
			}
			std::this_thread::sleep_for(2ms);
		}
		return true;
	}

} // namespace

TEST_CASE("two environments joined by a transport of one's own") {
	Air l_air;
	//! [register]
	// Now a URL can name it: radio://host:port/namespace
	register_scheme(
		"radio",
		[&l_air](ParsedUrl& p_url, std::shared_ptr<const EnvelopeCodec> p_codec) -> Result<std::shared_ptr<Transport>> {
			return std::shared_ptr<Transport>(
				std::make_shared<RadioTransport>(l_air, std::move(p_url.m_config), std::move(p_codec)));
		});
	const std::vector<std::string> l_schemes = schemes();  // what this program can open
	CHECK(std::find(l_schemes.begin(), l_schemes.end(), "radio") != l_schemes.end());
	//! [register]

	//! [connect]
	// One transport each here, as in two programs; open() would give both environments the same one
	const auto l_first = open_unshared("radio://tower:1/usages-radio");
	const auto l_second = open_unshared("radio://tower:1/usages-radio");
	REQUIRE(l_first);
	REQUIRE(l_second);

	cam::Environment l_ship({.m_network = {.m_namespace = "usages-radio"}, .m_stop_if_empty = false});
	cam::Environment l_harbour({.m_network = {.m_namespace = "usages-radio"}, .m_stop_if_empty = false});
	REQUIRE(l_ship.connect(l_first.value()));
	REQUIRE(l_harbour.connect(l_second.value()));
	//! [connect]
	CHECK(std::string(l_first.value()->name()) == "radio");
	CHECK(l_first.value()->node_id() != l_second.value()->node_id());

	l_harbour.add<Operator>("operator");
	cam::Run l_harbour_run = l_harbour.start_in_background();
	cam::Run l_ship_run = l_ship.start_in_background();
	CHECK(wait_until([&] { return l_ship.environments().size() == 1; }));
	CHECK(wait_until([&] { return l_harbour.environments().size() == 1; }));

	const auto l_caller = std::make_shared<Caller>("caller");
	l_ship.add(l_caller);
	CHECK(wait_until([&] { return l_caller->m_has_answer.load(); }));

	l_ship.stop();
	l_harbour.stop();
	l_ship_run.wait();
	l_harbour_run.wait();
	(void) l_ship.disconnect();
	(void) l_harbour.disconnect();
	// The scheme outlives this test: it no longer refers to its radio
	register_scheme("radio",
					[](ParsedUrl&, const std::shared_ptr<const EnvelopeCodec>&) -> Result<std::shared_ptr<Transport>> {
						return transport_failure("no radio");
					});
}

TEST_CASE("the presences, for a transport that keeps them itself") {
	//! [fold]
	// The last presence of each environment, by its id, given to whoever comes later
	std::map<std::string, Envelope> l_presences;
	Envelope l_site;
	l_site.m_kind = EnvelopeKind::Presence;
	Presence l_presence;
	l_presence.m_environment_id = "site";
	l_site.m_payload = l_presence;
	l_presences["site"] = l_site;

	// An agent is added there: the presence kept has to name it
	Envelope l_event;
	l_event.m_kind = EnvelopeKind::Directory;
	l_event.m_sender_environment = "site";
	DirectoryEvent l_added;
	l_added.m_agent_id = "a1";
	l_added.m_agent_name = "ada";
	l_added.m_environment_id = "site";
	l_event.m_payload = l_added;
	fold_directory(l_presences, l_event);
	CHECK(std::get<Presence>(l_presences["site"].m_payload).m_agents.size() == 1);
	//! [fold]
}
