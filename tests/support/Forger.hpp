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
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include <doctest/doctest.h>

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/util/Identifier.h>

/**
 * CPPActressMAS test support.
 **/
namespace cam::test {

	/**
	 * A program that writes its own envelopes and reads them as they come, announced as a client of a namespace of the
	 * loopback: what a program that respects nothing may send, and what a network shows.
	 **/
	class Forger final {
	public:
		/**
		 * Join a namespace.
		 * @param p_namespace The namespace
		 **/
		explicit Forger(const std::string& p_namespace) : m_endpoint(generate_uuid(), {.m_name = "forger"}) {
			const auto l_loopback = transport::open("loopback://" + p_namespace);
			REQUIRE(l_loopback);
			REQUIRE(m_endpoint.attach(l_loopback.value()));
			transport::Presence l_presence;
			l_presence.m_node_id = l_loopback.value()->node_id();
			l_presence.m_environment_id = m_endpoint.environment_id();
			l_presence.m_environment_name = "forger";
			l_presence.m_namespace = p_namespace;
			l_presence.m_online = true;
			l_presence.m_kind = PresenceKind::Client;
			transport::Envelope l_hello = m_endpoint.make_envelope(transport::EnvelopeKind::Presence);
			l_hello.m_payload = l_presence;
			REQUIRE(
				m_endpoint.enqueue(m_endpoint.address(transport::AddressKind::EnvPresence, m_endpoint.environment_id()),
								   std::move(l_hello)));
			(void) m_endpoint.flush_outbox();
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
		}

		/**
		 * Leave.
		 **/
		~Forger() { (void) m_endpoint.detach(); }

		/**
		 * Its endpoint, which makes the envelopes.
		 * @return The endpoint
		 **/
		[[nodiscard]] transport::Endpoint& endpoint() { return m_endpoint; }

		/**
		 * Send an envelope as it is.
		 * @param p_environment_id The environment it goes to
		 * @param p_envelope The envelope
		 **/
		void send(const std::string& p_environment_id, transport::Envelope p_envelope) {
			REQUIRE(m_endpoint.enqueue(m_endpoint.address(transport::AddressKind::EnvIn, p_environment_id),
									   std::move(p_envelope)));
			(void) m_endpoint.flush_outbox();
		}

		/**
		 * Make a request, and wait for its answer.
		 * @param p_environment_id The environment asked
		 * @param p_request The name of the request
		 * @param p_text What comes with it
		 * @param p_step What to do between two looks: a turn of the environments the test runs itself
		 * @return The envelope of the answer, or nothing after five seconds
		 **/
		template<typename F>
		std::optional<transport::Envelope> ask(const std::string& p_environment_id, const std::string& p_request,
											   const std::string& p_text, F&& p_step) {
			transport::Envelope l_request = m_endpoint.make_envelope(transport::EnvelopeKind::Message);
			const std::string l_address = AgentId::generate().str();
			l_request.m_sender_agent = l_address;
			l_request.m_target_kind = transport::TargetKind::Environment;
			l_request.m_target_id = p_environment_id;
			l_request.m_target_name = p_request;
			l_request.m_content_encoding = ContentEncoding::Text;
			l_request.m_content.assign(p_text.begin(), p_text.end());
			send(p_environment_id, std::move(l_request));
			const auto l_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
			while (std::chrono::steady_clock::now() < l_deadline) {
				p_step();
				for (auto& l_envelope: m_endpoint.drain()) {
					if (l_envelope.m_target_id == l_address) {
						return std::move(l_envelope);
					}
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			return std::nullopt;
		}

	private:
		transport::Endpoint m_endpoint;
	};

} // namespace cam::test
