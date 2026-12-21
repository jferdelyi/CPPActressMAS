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

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/Adapter.h>

namespace cam::test {

	/**
	 * An adapter in memory, for the tests of the facade: it keeps what it receives, with the thread it received it on,
	 * and lends its context to the test, which plays the external bus.
	 **/
	class MemoryAdapter final : public cam::Adapter {
	public:
		/**
		 * A message received.
		 **/
		struct Received {
			/**
			 * Its sender.
			 **/
			cam::AgentId m_sender;

			/**
			 * The name of its sender.
			 **/
			std::string m_sender_name;

			/**
			 * Its content as text (a JSON value dumped).
			 **/
			std::string m_text;

			/**
			 * The thread it was received on.
			 **/
			std::thread::id m_thread;
		};

		/**
		 * An adapter of a name.
		 * @param p_name Its name
		 * @param p_refuse True: its open() fails
		 * @param p_echo True: it answers "re:<text>" to the sender of each message, through its context
		 **/
		explicit MemoryAdapter(std::string p_name, const bool p_refuse = false, const bool p_echo = false) :
				m_name(std::move(p_name)),
				m_refuse(p_refuse),
				m_echo(p_echo) {}

		[[nodiscard]] const std::string& name() const override { return m_name; }

		cam::transport::Result<void> open(cam::AdapterContext& p_context) override {
			if (m_refuse) {
				return cam::transport::make_error(cam::transport::ErrorCategory::Transport,
												  cam::transport::ErrorCode::TransportFailure, "the bus refuses");
			}
			m_context = &p_context;
			m_opened.fetch_add(1);
			return {};
		}

		void close() override {
			m_context = nullptr;
			m_closed.fetch_add(1);
		}

		void receive(const cam::MessagePointer& p_message) override {
			{
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_received.push_back({p_message->get_sender(), p_message->get_sender_name(), p_message->to_string(),
									  std::this_thread::get_id()});
			}
			if (cam::AdapterContext* const l_context = m_context.load(); m_echo && l_context) {
				(void) l_context->send(p_message->get_sender(), "re:" + p_message->to_string());
			}
		}

		/**
		 * What it received so far.
		 * @return The messages, in their order
		 **/
		[[nodiscard]] std::vector<Received> received() const {
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			return m_received;
		}

		/**
		 * Its context while it is open.
		 * @return The context, or null
		 **/
		[[nodiscard]] cam::AdapterContext* context() const { return m_context.load(); }

		/**
		 * Number of times it opened.
		 **/
		std::atomic<int> m_opened{0};

		/**
		 * Number of times it closed.
		 **/
		std::atomic<int> m_closed{0};

	private:
		std::string m_name;
		bool m_refuse;
		bool m_echo;
		std::atomic<cam::AdapterContext*> m_context{nullptr};
		mutable std::mutex m_mutex;
		std::vector<Received> m_received;
	};

} // namespace cam::test
