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

#include "MosquittoLoop.h"

#include <algorithm>
#include <cerrno>

#include <mosquitto.h>

namespace cam::transport::detail {

	namespace {

		// The longest wait for the network, the default one of mosquitto_loop
		constexpr std::chrono::milliseconds LONGEST_WAIT{1000};

		// The errors after which mosquitto_loop_forever does not reconnect either; EPROTO is an error of OpenSSL
		bool is_final(const int p_rc, const int p_errno) {
			switch (p_rc) {
				case MOSQ_ERR_NOMEM:
				case MOSQ_ERR_PROTOCOL:
				case MOSQ_ERR_INVAL:
				case MOSQ_ERR_NOT_FOUND:
				case MOSQ_ERR_TLS:
				case MOSQ_ERR_PAYLOAD_SIZE:
				case MOSQ_ERR_NOT_SUPPORTED:
				case MOSQ_ERR_AUTH:
				case MOSQ_ERR_ACL_DENIED:
				case MOSQ_ERR_UNKNOWN:
				case MOSQ_ERR_EAI:
				case MOSQ_ERR_PROXY: return true;
				default: return p_errno == EPROTO;
			}
		}

	} // namespace

	MosquittoLoop::~MosquittoLoop() {
		stop(std::chrono::milliseconds(0));
	}

	void MosquittoLoop::start(struct mosquitto* const p_handle, const std::chrono::seconds p_shortest,
							  const std::chrono::seconds p_longest) {
		m_handle = p_handle;
		m_shortest = std::max(p_shortest, std::chrono::seconds(1));
		m_longest = std::max(p_longest, std::chrono::seconds(1));
		m_thread = std::thread(&MosquittoLoop::run, this);
	}

	void MosquittoLoop::give_up() {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		m_end = std::chrono::steady_clock::now();
	}

	void MosquittoLoop::stop(const std::chrono::milliseconds p_delay) {
		if (!m_thread.joinable()) {
			return;
		}
		std::unique_lock<std::mutex> l_lock(m_mutex);
		const bool l_ending = m_end.has_value();
		if (!l_ending) {
			m_end = std::chrono::steady_clock::now() + p_delay;
		}
		l_lock.unlock();
		if (!l_ending) {
			m_condition.notify_all();
			(void) mosquitto_disconnect_v5(m_handle, 0, nullptr);  // wakes the client if it waits for the network
		}
		m_thread.join();
	}

	std::optional<std::chrono::milliseconds> MosquittoLoop::patience() {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		if (!m_end) {
			return LONGEST_WAIT;
		}
		const auto l_left = std::chrono::ceil<std::chrono::milliseconds>(*m_end - std::chrono::steady_clock::now());
		if (l_left.count() <= 0) {
			return std::nullopt;
		}
		return std::min(l_left, LONGEST_WAIT);
	}

	void MosquittoLoop::run() {
		while (const auto l_patience = patience()) {
			const int l_rc = mosquitto_loop(m_handle, static_cast<int>(l_patience->count()), 1);
			const int l_errno = errno;
			if (l_rc != MOSQ_ERR_SUCCESS && (is_final(l_rc, l_errno) || !reconnect())) {
				return;
			}
		}
	}

	bool MosquittoLoop::reconnect() {
		do {
			const auto l_delay = std::min(m_shortest * (m_attempts + 1) * (m_attempts + 1), m_longest);
			if (l_delay < m_longest) {
				++m_attempts;
			}
			std::unique_lock<std::mutex> l_lock(m_mutex);
			if (m_condition.wait_for(l_lock, l_delay, [this] { return m_end.has_value(); })) {
				return false;
			}
		} while (mosquitto_reconnect(m_handle) != MOSQ_ERR_SUCCESS);
		// A stop asked while it connected: libmosquitto forgot the DISCONNECT, the broker would never close
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		return !m_end.has_value();
	}

} // namespace cam::transport::detail
