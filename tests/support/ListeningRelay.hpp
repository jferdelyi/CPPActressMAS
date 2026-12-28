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

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace cam::test {

	/**
	 * Somebody on the way (POSIX): relays TCP connections between a port of 127.0.0.1 and another one, and keeps every
	 * byte that goes through, as whoever listens to the network would.
	 **/
	class ListeningRelay {
	public:
		/**
		 * Listens on a free port.
		 * @param p_target The port of 127.0.0.1 the connections go to
		 **/
		explicit ListeningRelay(const std::uint16_t p_target) : m_target(p_target) {
			m_listener = ::socket(AF_INET, SOCK_STREAM, 0);
			sockaddr_in l_address = local(0);
			socklen_t l_length = sizeof(l_address);
			if (m_listener >= 0 && ::bind(m_listener, reinterpret_cast<sockaddr*>(&l_address), l_length) == 0 &&
				::listen(m_listener, 4) == 0 &&
				::getsockname(m_listener, reinterpret_cast<sockaddr*>(&l_address), &l_length) == 0) {
				m_port = ntohs(l_address.sin_port);
				m_thread = std::thread(&ListeningRelay::run, this);
			}
		}

		ListeningRelay(const ListeningRelay&) = delete;
		ListeningRelay& operator=(const ListeningRelay&) = delete;

		~ListeningRelay() {
			m_stop = true;
			if (m_thread.joinable()) {
				m_thread.join();
			}
			if (m_listener >= 0) {
				::close(m_listener);
			}
		}

		/**
		 * @return The port it listens on, 0 if it could not listen
		 **/
		[[nodiscard]] std::uint16_t port() const { return m_port; }

		/**
		 * @return The bytes that went through, both ways
		 **/
		[[nodiscard]] std::string heard() const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			return m_heard;
		}

	private:
		// An address of the machine
		static sockaddr_in local(const std::uint16_t p_port) {
			sockaddr_in l_address{};
			l_address.sin_family = AF_INET;
			l_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			l_address.sin_port = htons(p_port);
			return l_address;
		}

		// Copies what one side sent to the other; false once either side is gone
		bool forward(const int p_from, const int p_to) {
			char l_buffer[16384];
			const ssize_t l_read = ::recv(p_from, l_buffer, sizeof(l_buffer), 0);
			if (l_read <= 0) {
				return false;
			}
			{
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_heard.append(l_buffer, static_cast<std::size_t>(l_read));
			}
			for (ssize_t l_done = 0; l_done < l_read;) {
				const ssize_t l_sent = ::send(p_to, l_buffer + l_done, static_cast<std::size_t>(l_read - l_done), 0);
				if (l_sent <= 0) {
					return false;
				}
				l_done += l_sent;
			}
			return true;
		}

		// Takes a connection and opens the one it goes to
		void accept_one(std::vector<pollfd>& p_sockets) const {
			const int l_from = ::accept(m_listener, nullptr, nullptr);
			const int l_to = ::socket(AF_INET, SOCK_STREAM, 0);
			const sockaddr_in l_address = local(m_target);
			if (l_from >= 0 && l_to >= 0 &&
				::connect(l_to, reinterpret_cast<const sockaddr*>(&l_address), sizeof(l_address)) == 0) {
				p_sockets.push_back({l_from, POLLIN, 0});
				p_sockets.push_back({l_to, POLLIN, 0});
				return;
			}
			::close(l_from);
			::close(l_to);
		}

		// The listener first, then the two sides of each connection
		void run() {
			std::vector<pollfd> l_sockets{{m_listener, POLLIN, 0}};
			while (!m_stop) {
				if (::poll(l_sockets.data(), static_cast<nfds_t>(l_sockets.size()), 20) <= 0) {
					continue;
				}
				for (std::size_t i = 1; i + 1 < l_sockets.size();) {
					const int l_from = l_sockets[i].fd;
					const int l_to = l_sockets[i + 1].fd;
					if ((l_sockets[i].revents == 0 || forward(l_from, l_to)) &&
						(l_sockets[i + 1].revents == 0 || forward(l_to, l_from))) {
						i += 2;
						continue;
					}
					::close(l_from);
					::close(l_to);
					const auto l_pair = l_sockets.begin() + static_cast<std::ptrdiff_t>(i);
					l_sockets.erase(l_pair, l_pair + 2);
				}
				if (l_sockets.front().revents != 0) {
					accept_one(l_sockets);
				}
			}
			for (std::size_t i = 1; i < l_sockets.size(); i++) {
				::close(l_sockets[i].fd);
			}
		}

		std::uint16_t m_target;
		std::uint16_t m_port = 0;
		int m_listener = -1;
		std::atomic<bool> m_stop{false};
		std::thread m_thread;
		mutable std::mutex m_mutex;
		std::string m_heard;
	};

} // namespace cam::test
