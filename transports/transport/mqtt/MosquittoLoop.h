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
#include <optional>
#include <string>
#include <thread>

#include <mosquitto.h>

/**
 * Transports of CPPActressMAS.
 **/
namespace cam::transport::detail {

	/**
	 * A libmosquitto client and its network thread, which connects, reads, runs the callbacks and reconnects, as
	 * mosquitto_loop_forever does, for the MQTT transport and the MQTT adapter alike. mosquitto_loop_forever ends only
	 * once the broker closes the connection: with a broker that answers no more, whoever joins it waits for the
	 * keep-alive. This one ends at the latest once a delay is over.
	 *
	 * A connection to an address that never answers blocks in the system, for more than a minute, and nothing interrupts
	 * it. The thread is then left alone with the client: it runs no callback, destroys the client once the system gives
	 * up, and ends.
	 **/
	class MosquittoLoop {
	public:
		/**
		 * How long the broker may take to close the connection after a DISCONNECT.
		 **/
		static constexpr std::chrono::milliseconds CLOSING_DELAY{1000};

		/**
		 * Where and how to connect.
		 **/
		struct Target {
			/**
			 * Name or address of the broker.
			 **/
			std::string m_host;

			/**
			 * Port of the broker.
			 **/
			int m_port = 0;

			/**
			 * Keep-alive of the connection.
			 **/
			std::chrono::seconds m_keep_alive{30};

			/**
			 * Delay before the first reconnection, a second at least; the n-th waits n * n times longer.
			 **/
			std::chrono::seconds m_shortest{1};

			/**
			 * The longest delay between two reconnections.
			 **/
			std::chrono::seconds m_longest{1};
		};

		MosquittoLoop() = default;
		MosquittoLoop(const MosquittoLoop&) = delete;
		MosquittoLoop& operator=(const MosquittoLoop&) = delete;

		/**
		 * Stops the thread without waiting for the broker, and destroys the client.
		 **/
		~MosquittoLoop();

		/**
		 * Takes a client, destroyed with this object, or by the thread if it is left alone.
		 *
		 * @param p_handle The client, with mosquitto_threaded_set
		 **/
		void own(struct mosquitto* p_handle);

		/**
		 * Starts the thread, once, and waits for it to connect; the broker has not answered yet. To stop in every case.
		 *
		 * @param p_target Where and how to connect
		 * @param p_properties MQTT 5 properties of the CONNECT, taken, or nullptr
		 * @param p_deadline When to wait no longer
		 * @return The code of libmosquitto, with its errno in errno; nothing if the address did not answer in time
		 **/
		[[nodiscard]] std::optional<int> connect(Target p_target, mosquitto_property* p_properties,
												 std::chrono::steady_clock::time_point p_deadline);

		/**
		 * The broker accepted the connection: the delays start again from the shortest. To call from a callback of the
		 * client, on the network thread.
		 **/
		void accepted();

		/**
		 * Gives up, from a callback of the client, on the network thread, which then ends; stop() only joins it. A
		 * thread that disconnects reads the socket of the client, which this one closes when the broker refuses or cuts
		 * the connection: libmosquitto guards neither.
		 **/
		void give_up();

		/**
		 * Disconnects and joins the thread, or leaves it if it is connecting: no callback runs after that. Does nothing
		 * the second time, nor if the thread never started.
		 *
		 * @param p_delay How long the broker may take to close the connection
		 **/
		void stop(std::chrono::milliseconds p_delay);

		/**
		 * @return The last error that libmosquitto logged before the broker accepted the connection, or an empty text
		 **/
		[[nodiscard]] std::string last_error() const;

	private:
		/**
		 * The client and what the thread needs, kept by the thread when it is left alone.
		 **/
		struct State;

		/**
		 * Shared with the thread.
		 **/
		std::shared_ptr<State> m_state;

		/**
		 * The network thread.
		 **/
		std::thread m_thread;
	};

} // namespace cam::transport::detail
