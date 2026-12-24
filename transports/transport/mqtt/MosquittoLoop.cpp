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
#include <condition_variable>
#include <mutex>
#include <utility>

#include "../ThreadSanitizer.h"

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

		// On macOS, a new thread takes the errno of an ended one, at the same address. ThreadSanitizer sees the order of
		// the two when the first was joined, not when it was left alone: this object carries it
		char s_ended = 0;

		struct FreeProperties {
			void operator()(mosquitto_property* p_properties) const { mosquitto_property_free_all(&p_properties); }
		};

	} // namespace

	struct MosquittoLoop::State {
		explicit State(struct mosquitto* const p_handle) : m_handle(p_handle) {}
		State(const State&) = delete;
		State& operator=(const State&) = delete;
		~State() { mosquitto_destroy(m_handle); }

		struct mosquitto* const m_handle;
		Target m_target;

		// Reconnections tried since the broker accepted the last one; the network thread only
		std::chrono::seconds::rep m_attempts = 0;

		// Guards what follows
		std::mutex m_mutex;
		std::condition_variable m_condition;

		// When the thread ends at the latest, once it has to
		std::optional<std::chrono::steady_clock::time_point> m_end;

		// The thread is in a connection, which nothing interrupts
		bool m_connecting = false;

		// The first connection: its code and its errno
		std::optional<int> m_connected;
		int m_errno = 0;

		std::string m_last_error;

		// The state of the network thread that runs. The log does not go through the object given to mosquitto_new: a
		// thread left alone still logs, when that object may be gone
		static thread_local State* s_current;

		static void on_log(struct mosquitto*, void*, const int p_level, const char* const p_text) {
			if (p_level == MOSQ_LOG_ERR && p_text && s_current) {
				const std::lock_guard<std::mutex> l_lock(s_current->m_mutex);
				s_current->m_last_error = p_text;
			}
		}

		// The body of the thread
		void run(const mosquitto_property* const p_properties) {
			s_current = this;
			if (!connect(p_properties)) {
				return;
			}
			while (const auto l_patience = patience()) {
				const int l_rc = mosquitto_loop(m_handle, static_cast<int>(l_patience->count()), 1);
				const int l_errno = errno;
				if (l_rc != MOSQ_ERR_SUCCESS && (is_final(l_rc, l_errno) || !reconnect())) {
					return;
				}
			}
		}

		// The first connection; false if the thread has to end
		bool connect(const mosquitto_property* const p_properties) {
			const int l_rc =
				mosquitto_connect_bind_v5(m_handle, m_target.m_host.c_str(), m_target.m_port,
										  static_cast<int>(m_target.m_keep_alive.count()), nullptr, p_properties);
			const int l_errno = errno;
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			m_connecting = false;
			m_connected = l_rc;
			m_errno = l_errno;
			m_condition.notify_all();
			return l_rc == MOSQ_ERR_SUCCESS && !m_end;
		}

		// How long the client may wait for the network now, nothing once the thread has to end
		std::optional<std::chrono::milliseconds> patience() {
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

		// Waits before a reconnection, then connects again, until it succeeds; false if the thread has to end
		bool reconnect() {
			std::unique_lock<std::mutex> l_lock(m_mutex);
			int l_rc = MOSQ_ERR_SUCCESS;
			do {
				const auto l_delay =
					std::min(m_target.m_shortest * (m_attempts + 1) * (m_attempts + 1), m_target.m_longest);
				if (l_delay < m_target.m_longest) {
					++m_attempts;
				}
				if (m_condition.wait_for(l_lock, l_delay, [this] { return m_end.has_value(); })) {
					return false;
				}
				m_connecting = true;
				l_lock.unlock();
				l_rc = mosquitto_reconnect(m_handle);
				l_lock.lock();
				m_connecting = false;
			} while (l_rc != MOSQ_ERR_SUCCESS && !m_end);
			// A stop asked while it connected: the thread was left alone
			return !m_end.has_value();
		}
	};

	thread_local MosquittoLoop::State* MosquittoLoop::State::s_current = nullptr;

	MosquittoLoop::~MosquittoLoop() {
		stop(std::chrono::milliseconds(0));
	}

	void MosquittoLoop::own(struct mosquitto* const p_handle) {
		m_state = std::make_shared<State>(p_handle);
	}

	std::optional<int> MosquittoLoop::connect(Target p_target, mosquitto_property* const p_properties,
											  const std::chrono::steady_clock::time_point p_deadline) {
		std::unique_ptr<mosquitto_property, FreeProperties> l_properties(p_properties);
		m_state->m_target = std::move(p_target);
		m_state->m_target.m_shortest = std::max(m_state->m_target.m_shortest, std::chrono::seconds(1));
		m_state->m_target.m_longest = std::max(m_state->m_target.m_longest, std::chrono::seconds(1));
		m_state->m_connecting = true;
		// The errors of the library while it connects: the reason of a failure, a refused certificate for one
		mosquitto_log_callback_set(m_state->m_handle, &State::on_log);
		m_thread = std::thread([l_state = m_state, l_owned = std::move(l_properties)]() mutable {
			thread_sanitizer_acquire(&s_ended);
			l_state->run(l_owned.get());
			l_state.reset(); // the last one to hold the client destroys it: this thread, if it was left alone
			thread_sanitizer_release(&s_ended);
		});
		std::unique_lock<std::mutex> l_lock(m_state->m_mutex);
		if (!m_state->m_condition.wait_until(l_lock, p_deadline, [this] { return m_state->m_connected.has_value(); })) {
			return std::nullopt;
		}
		errno = m_state->m_errno;
		return m_state->m_connected;
	}

	void MosquittoLoop::accepted() {
		m_state->m_attempts = 0;
		mosquitto_log_callback_set(m_state->m_handle, nullptr);  // the library formats every line of its log for it
	}

	void MosquittoLoop::give_up() {
		const std::lock_guard<std::mutex> l_lock(m_state->m_mutex);
		m_state->m_end = std::chrono::steady_clock::now();
	}

	void MosquittoLoop::stop(const std::chrono::milliseconds p_delay) {
		if (!m_thread.joinable()) {
			return;
		}
		std::unique_lock<std::mutex> l_lock(m_state->m_mutex);
		const bool l_ending = m_state->m_end.has_value();
		if (!l_ending) {
			m_state->m_end = std::chrono::steady_clock::now() + p_delay;
		}
		if (m_state->m_connecting) {
			m_thread.detach(); // it ends by itself, with the client, once the system gives up
			return;
		}
		// Ended already, on a first connection that failed: nothing to disconnect
		const bool l_failed = m_state->m_connected.value_or(MOSQ_ERR_SUCCESS) != MOSQ_ERR_SUCCESS;
		l_lock.unlock();
		if (!l_ending && !l_failed) {
			m_state->m_condition.notify_all();
			// Wakes the client if it waits for the network
			(void) mosquitto_disconnect_v5(m_state->m_handle, 0, nullptr);
		}
		m_thread.join();
	}

	std::string MosquittoLoop::last_error() const {
		const std::lock_guard<std::mutex> l_lock(m_state->m_mutex);
		return m_state->m_last_error;
	}

} // namespace cam::transport::detail
