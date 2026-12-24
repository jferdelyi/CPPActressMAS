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
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

struct mosquitto;

/**
 * Transports of CPPActressMAS.
 **/
namespace cam::transport::detail {

	/**
	 * The network thread of a libmosquitto client: reads, runs the callbacks and reconnects, as mosquitto_loop_forever
	 * does, for the MQTT transport and the MQTT adapter alike. mosquitto_loop_forever ends only once the broker closes
	 * the connection: with a broker that answers no more, whoever joins it waits for the keep-alive. This one ends at
	 * the latest once a delay is over.
	 **/
	class MosquittoLoop {
	public:
		/**
		 * How long the broker may take to close the connection after a DISCONNECT.
		 **/
		static constexpr std::chrono::milliseconds CLOSING_DELAY{1000};

		MosquittoLoop() = default;
		MosquittoLoop(const MosquittoLoop&) = delete;
		MosquittoLoop& operator=(const MosquittoLoop&) = delete;

		/**
		 * Stops the thread without waiting for the broker.
		 **/
		~MosquittoLoop();

		/**
		 * Starts the thread, once, on a client already connecting (mosquitto_connect_bind_v5, mosquitto_threaded_set).
		 *
		 * @param p_handle The client, destroyed after stop() only
		 * @param p_shortest Delay before the first reconnection, a second at least; the n-th waits n * n times longer
		 * @param p_longest The longest delay between two reconnections
		 **/
		void start(struct mosquitto* p_handle, std::chrono::seconds p_shortest, std::chrono::seconds p_longest);

		/**
		 * The broker accepted the connection: the delays start again from the shortest. To call from a callback of the
		 * client, on the network thread.
		 **/
		void accepted() { m_attempts = 0; }

		/**
		 * Gives up, from a callback of the client, on the network thread, which then ends; stop() only joins it. A
		 * thread that disconnects reads the socket of the client, which this one closes when the broker refuses or cuts
		 * the connection: libmosquitto guards neither.
		 **/
		void give_up();

		/**
		 * Disconnects and joins the thread: no callback runs after that. Does nothing the second time, nor if the
		 * thread never started.
		 *
		 * @param p_delay How long the broker may take to close the connection
		 **/
		void stop(std::chrono::milliseconds p_delay);

	private:
		/**
		 * The body of the thread.
		 **/
		void run();

		/**
		 * @return How long the client may wait for the network now, nothing once the thread has to end
		 **/
		[[nodiscard]] std::optional<std::chrono::milliseconds> patience();

		/**
		 * Waits before a reconnection, then connects again, until it succeeds.
		 *
		 * @return False if the thread has to end
		 **/
		[[nodiscard]] bool reconnect();

		/**
		 * The client of libmosquitto.
		 **/
		struct mosquitto* m_handle = nullptr;

		/**
		 * Delay before the first reconnection.
		 **/
		std::chrono::seconds m_shortest{1};

		/**
		 * The longest delay between two reconnections.
		 **/
		std::chrono::seconds m_longest{1};

		/**
		 * Reconnections tried since the broker accepted the last one; the network thread only.
		 **/
		std::chrono::seconds::rep m_attempts = 0;

		/**
		 * Guards the end below.
		 **/
		std::mutex m_mutex;

		/**
		 * Wakes the thread that waits before a reconnection.
		 **/
		std::condition_variable m_condition;

		/**
		 * When the thread ends at the latest, once it has to.
		 **/
		std::optional<std::chrono::steady_clock::time_point> m_end;

		/**
		 * The network thread.
		 **/
		std::thread m_thread;
	};

} // namespace cam::transport::detail
