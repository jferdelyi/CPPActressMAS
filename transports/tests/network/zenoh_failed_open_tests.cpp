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

// An opening of the Zenoh transport that fails while a message is being read: the memory runs out for the thread that
// opens, and nothing of the session may be left at work. Two sessions, on 127.0.0.1. This program replaces operator new.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <new>
#include <thread>
#include <utility>

#include <CPPActressMAS/transport/Endpoint.h>
#include <transport/zenoh/ZenohTransport.h>

namespace {

	using namespace std::chrono_literals;
	using cam::transport::Address;
	using cam::transport::AddressKind;
	using cam::transport::Envelope;

	// Messages being read, by a thread of Zenoh
	std::atomic<int> s_reading{0};

	// True on the thread whose memory runs out once a message is being read
	thread_local bool s_short = false;

	// Reads a message slowly, and keeps nothing of it.
	struct SlowCodec final : cam::transport::EnvelopeCodec {
		[[nodiscard]] std::uint8_t id() const override { return 200; }
		[[nodiscard]] std::uint8_t version_major() const override { return 1; }
		[[nodiscard]] const char* name() const override { return "slow"; }
		[[nodiscard]] cam::Result<std::vector<std::uint8_t>> encode(const Envelope&) const override {
			return std::vector<std::uint8_t>{1, 2, 3};
		}
		[[nodiscard]] cam::Result<Envelope> decode(std::span<const std::uint8_t>, std::size_t) const override {
			++s_reading;
			std::this_thread::sleep_for(200ms);
			--s_reading;
			return cam::make_error(cam::ErrorCategory::Validation, cam::ErrorCode::InvalidEnvelope, "not read");
		}
	};

	cam::transport::TransportConfig config() {
		cam::transport::TransportConfig l_config;
		l_config.m_namespace = "cam-test-short";
		l_config.m_connect_timeout = 10s;
		return l_config;
	}

}  // namespace

void* operator new(const std::size_t p_size) {
	if (s_short) {
		std::this_thread::sleep_for(5ms);  // the time for a message to come between two declarations
		if (s_reading.load() > 0) {
			throw std::bad_alloc();
		}
	}
	if (void* const l_memory = std::malloc(p_size ? p_size : 1)) {
		return l_memory;
	}
	throw std::bad_alloc();
}

void operator delete(void* p_memory) noexcept {
	std::free(p_memory);
}

void operator delete(void* p_memory, std::size_t) noexcept {
	std::free(p_memory);
}

TEST_CASE("an opening that fails waits for the messages being read, and the same transport opens after") {
	const auto l_codec = std::make_shared<SlowCodec>();
	cam::transport::ZenohOptions l_listen;
	l_listen.m_listen = {"tcp/127.0.0.1:17491"};
	cam::transport::ZenohTransport l_other(config(), l_listen, l_codec);
	REQUIRE(l_other.open());
	std::atomic<bool> l_done{false};
	std::thread l_talker([&] {
		const cam::transport::Endpoint l_sender("talker", {});
		const Address l_address{AddressKind::EnvPresence, "cam-test-short", "talker"};
		while (!l_done.load()) {
			(void) l_other.publish(l_sender, l_address, Envelope{});
			std::this_thread::sleep_for(2ms);
		}
	});

	cam::transport::ZenohOptions l_connect;
	l_connect.m_connect = {"tcp/127.0.0.1:17491"};
	cam::transport::ZenohTransport l_transport(config(), l_connect, l_codec);
	bool l_failed = false;
	s_short = true;
	try {
		(void) l_transport.open();
	} catch (const std::bad_alloc&) { l_failed = true; }
	s_short = false;
	const int l_reading = s_reading.load();
	const bool l_quiet = [] {
		// Nothing of the failed session reads any more
		for (int i = 0; i < 50; i++) {
			if (s_reading.load() > 0) {
				return false;
			}
			std::this_thread::sleep_for(10ms);
		}
		return true;
	}();
	l_done = true;
	l_talker.join();
	CHECK(l_failed);
	CHECK(l_reading == 0);
	CHECK(l_quiet);
	CHECK(l_transport.session_id().empty());
	CHECK(l_transport.open());
	CHECK(l_transport.close(0ms));
	CHECK(l_other.close(0ms));
}
