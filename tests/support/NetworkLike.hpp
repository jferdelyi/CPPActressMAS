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
#include <memory>
#include <string>
#include <utility>

#include <CPPActressMAS/transport/Transport.h>

namespace cam::test {

	/**
	 * The loopback of the process, told as a network: what arrives through it comes from the network.
	 **/
	struct NetworkLike final : cam::transport::Transport {
		explicit NetworkLike(std::shared_ptr<Transport> p_inner) : m_inner(std::move(p_inner)) {}
		cam::Result<void> open() override { return m_inner->open(); }
		cam::Result<void> close(const std::chrono::milliseconds p_timeout) override {
			return m_inner->close(p_timeout);
		}
		cam::Result<void> attach(cam::transport::Endpoint& p_endpoint) override { return m_inner->attach(p_endpoint); }
		cam::Result<void> detach(cam::transport::Endpoint& p_endpoint) override { return m_inner->detach(p_endpoint); }
		cam::Result<void> publish(const cam::transport::Endpoint& p_sender, const cam::transport::Address& p_address,
								  const cam::transport::Envelope& p_envelope) override {
			return m_inner->publish(p_sender, p_address, p_envelope);
		}
		[[nodiscard]] cam::transport::Capabilities capabilities() const override {
			cam::transport::Capabilities l_capabilities = m_inner->capabilities();
			l_capabilities.m_machine_only = false;
			return l_capabilities;
		}
		[[nodiscard]] const cam::transport::TransportConfig& config() const override { return m_inner->config(); }
		[[nodiscard]] const std::string& node_id() const override { return m_inner->node_id(); }
		[[nodiscard]] std::shared_ptr<const cam::transport::EnvelopeCodec> codec() const override {
			return m_inner->codec();
		}
		[[nodiscard]] const char* name() const override { return "network-test"; }
		std::shared_ptr<Transport> m_inner;
	};

} // namespace cam::test
