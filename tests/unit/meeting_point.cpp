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
// The transport a URL shares in the process (transport/Facade.h): two Zenoh URLs that name the same namespace and the
// same endpoints share one transport, whatever the order of the endpoints and the empty values of their lists. The
// scheme zenoh is registered on the loopback: no Zenoh library, no network.

#include <doctest/doctest.h>

#include <memory>
#include <string>

#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>

namespace {

	// The loopback, with the configuration of its URL, in place of a Zenoh transport
	cam::transport::Result<std::shared_ptr<cam::transport::Transport>>
	make_test_transport(cam::transport::ParsedUrl& p_url,
						std::shared_ptr<const cam::transport::EnvelopeCodec> p_codec) {
		return std::shared_ptr<cam::transport::Transport>(std::make_shared<cam::transport::LoopbackTransport>(
			std::move(p_url.m_config), cam::transport::LoopbackOptions{}, std::move(p_codec)));
	}

} // namespace

TEST_SUITE("meeting point") {

	TEST_CASE("the empty values of a list of endpoints do not change the transport a URL shares") {
		register_scheme("zenoh", make_test_transport);
		const auto l_first =
			cam::transport::open("zenoh://?listen=tcp/127.0.0.1:7447,tcp/127.0.0.1:7448&ns=unit-point");
		REQUIRE(l_first);
		const auto l_again =
			cam::transport::open("zenoh://?listen=,tcp/127.0.0.1:7448,,tcp/127.0.0.1:7447,&ns=unit-point");
		REQUIRE(l_again);
		CHECK(l_again.value() == l_first.value());
		const auto l_other = cam::transport::open("zenoh://?listen=tcp/127.0.0.1:7449&ns=unit-point");
		REQUIRE(l_other);
		CHECK(l_other.value() != l_first.value());
	}
}
