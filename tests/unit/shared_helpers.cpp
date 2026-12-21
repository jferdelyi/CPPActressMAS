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

// The helpers that the codecs, the transports and the environment share: the errors of an invalid envelope and of a
// failed transport, and the clock of the envelopes and of the presence.

#include <doctest/doctest.h>

#include <chrono>
#include <cstdint>
#include <string>

#include <CPPActressMAS/transport/Types.h>
#include <CPPActressMAS/util/Clock.h>

TEST_SUITE("unit") {

	TEST_CASE("an invalid envelope is a validation error that keeps its message") {
		const cam::transport::Error l_error = cam::transport::invalid_envelope("truncated header");
		CHECK(l_error.m_category == cam::transport::ErrorCategory::Validation);
		CHECK(l_error.m_code == cam::transport::ErrorCode::InvalidEnvelope);
		CHECK(l_error.m_message == "truncated header");
		CHECK(l_error.m_native == 0);
	}

	TEST_CASE("a failed transport is a transport error that keeps its message and its native code") {
		const cam::transport::Error l_error = cam::transport::transport_failure("connection refused", 111);
		CHECK(l_error.m_category == cam::transport::ErrorCategory::Transport);
		CHECK(l_error.m_code == cam::transport::ErrorCode::TransportFailure);
		CHECK(l_error.m_message == "connection refused");
		CHECK(l_error.m_native == 111);
		CHECK(cam::transport::transport_failure("closed").m_native == 0);
	}

	TEST_CASE("the clock gives the milliseconds of the system clock since the Unix epoch") {
		const auto l_read = [] {
			return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
												  std::chrono::system_clock::now().time_since_epoch())
												  .count());
		};
		const std::uint64_t l_before = l_read();
		const std::uint64_t l_now = cam::now_ms();
		const std::uint64_t l_after = l_read();
		CHECK(l_before <= l_now);
		CHECK(l_now <= l_after);
	}
}
