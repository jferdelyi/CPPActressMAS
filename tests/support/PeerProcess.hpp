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

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#define CAM_PEER_POPEN _popen
#define CAM_PEER_PCLOSE _pclose
#else
#include <csignal>
#include <sys/types.h>
#include <sys/wait.h>
#define CAM_PEER_POPEN popen
#define CAM_PEER_PCLOSE pclose
#endif

#include "wait_until.hpp"

namespace cam::test {

	/**
	 * Another process started by a test (popen), most often the test program itself in a peer mode: its output, error
	 * output included, is read line by line in a thread, and the test waits for lines with a deadline. The process ends
	 * by itself (its own deadline) or is killed; the destructor waits for its end.
	 **/
	class PeerProcess {
	public:
		/**
		 * Start a command; started() says whether it could.
		 * @param p_command The command, for the shell
		 **/
		explicit PeerProcess(const std::string& p_command) :
				m_pipe(CAM_PEER_POPEN(shell_line(p_command).c_str(), "r")),
				m_started(m_pipe != nullptr) {
			if (m_pipe) {
				m_reader = std::thread([this] { read(); });
			}
		}

		PeerProcess(const PeerProcess&) = delete;
		PeerProcess& operator=(const PeerProcess&) = delete;

		~PeerProcess() { (void) finish(); }

		/**
		 * @return True when the command could be started
		 **/
		[[nodiscard]] bool started() const { return m_started; }

		/**
		 * @return The lines read so far
		 **/
		[[nodiscard]] std::vector<std::string> lines() const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			return m_lines;
		}

		/**
		 * What the process wrote, for the message of a check that fails: a report of a sanitizer is there and nowhere else.
		 * @return The lines read so far, in one text
		 **/
		[[nodiscard]] std::string output() const {
			std::string l_output = "output of the process:\n";
			for (const std::string& l_line: lines()) {
				l_output += l_line + "\n";
			}
			return l_output;
		}

		/**
		 * @param p_line A whole line
		 * @return How many times it was read
		 **/
		[[nodiscard]] long count(const std::string& p_line) const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			return static_cast<long>(std::count(m_lines.begin(), m_lines.end(), p_line));
		}

		/**
		 * Wait for a line.
		 * @param p_line A whole line
		 * @param p_timeout The deadline
		 * @return True if it was read before the deadline
		 **/
		[[nodiscard]] bool wait_for(const std::string& p_line, const std::chrono::milliseconds p_timeout) const {
			return wait_until([&] { return count(p_line) > 0; }, p_timeout);
		}

		/**
		 * Wait for a line that starts with a prefix.
		 * @param p_prefix The prefix
		 * @param p_timeout The deadline
		 * @return The rest of the first such line, or nothing at the deadline
		 **/
		[[nodiscard]] std::optional<std::string> wait_for_prefix(const std::string& p_prefix,
																 const std::chrono::milliseconds p_timeout) const {
			std::optional<std::string> l_rest;
			(void) wait_until(
				[&] {
					const std::lock_guard<std::mutex> l_lock(m_mutex);
					for (const auto& l_line: m_lines) {
						if (l_line.rfind(p_prefix, 0) == 0) {
							l_rest = l_line.substr(p_prefix.size());
							return true;
						}
					}
					return false;
				},
				p_timeout);
			return l_rest;
		}

		/**
		 * Kill a process by its id (SIGKILL), as a crash would end it; not on Windows.
		 * @param p_pid The process id
		 * @return True if the signal was sent
		 **/
		static bool kill(const long p_pid) {
#if defined(_WIN32)
			(void) p_pid;
			return false;
#else
			return p_pid > 0 && ::kill(static_cast<pid_t>(p_pid), SIGKILL) == 0;
#endif
		}

		/**
		 * Wait for the end of the process and of its output.
		 * @return Its exit code, or -1 (not started, killed)
		 **/
		int finish() {
			if (!m_pipe) {
				return m_status;
			}
			if (m_reader.joinable()) {
				m_reader.join();
			}
			const int l_status = CAM_PEER_PCLOSE(m_pipe);
			m_pipe = nullptr;
#if defined(_WIN32)
			m_status = l_status;
#else
			m_status = WIFEXITED(l_status) ? WEXITSTATUS(l_status) : -1;
#endif
			return m_status;
		}

	private:
		// The line given to the shell, error output included. Under Windows, cmd.exe drops the first and the last quote of
		// a line that holds more than two: the line goes in one more pair, so that "program" ... "path" arrives whole.
		static std::string shell_line(const std::string& p_command) {
#if defined(_WIN32)
			return "\"" + p_command + " 2>&1\"";
#else
			return p_command + " 2>&1";
#endif
		}

		void read() {
			char l_buffer[4096];
			std::string l_line;
			while (std::fgets(l_buffer, sizeof l_buffer, m_pipe)) {
				l_line += l_buffer;
				if (l_line.back() != '\n') {
					continue;  // a line longer than the buffer: the rest comes next
				}
				l_line.pop_back();
				if (!l_line.empty() && l_line.back() == '\r') {
					l_line.pop_back();
				}
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_lines.push_back(std::move(l_line));
				l_line.clear();
			}
			if (!l_line.empty()) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_lines.push_back(std::move(l_line));
			}
		}

		std::FILE* m_pipe;
		bool m_started;
		std::thread m_reader;
		mutable std::mutex m_mutex;
		std::vector<std::string> m_lines;
		int m_status = -1;
	};

} // namespace cam::test
