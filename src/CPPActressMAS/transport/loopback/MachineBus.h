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
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <CPPActressMAS/transport/Types.h>

/**
 * CPPActressMAS transport layer.
 **/
namespace cam::transport {

	/**
	 * The processes of one machine that share a namespace, linked by local sockets (Unix domain sockets, AF_UNIX on
	 * Windows too): the machine scope of the loopback transport. Each process listens on its socket in a rendezvous
	 * folder, one per user and namespace, and connects to the sockets already there: direct links, no relay. One thread
	 * reads every link; after each message it keeps polling for a while instead of sleeping, because waking a sleeping
	 * thread costs tens of microseconds per message (about 40 on macOS). The end of a link is the end of its process.
	 **/
	class MachineBus final {
	public:
		/**
		 * What the bus hands to its transport, on its reader thread.
		 **/
		struct Handlers {
			/**
			 * A publication of another process: its address and its encoded envelope.
			 **/
			std::function<void(const Address&, std::vector<std::uint8_t>&&)> m_receive{};

			/**
			 * Another process is gone: the node id it announced.
			 **/
			std::function<void(const std::string&)> m_node_lost{};

			/**
			 * What a new link learns first: the retained presences of this process, encoded.
			 **/
			std::function<std::vector<std::pair<Address, std::vector<std::uint8_t>>>()> m_snapshot{};

			/**
			 * Optional, for the tests: called on the writing thread before each write to a link, before its write lock
			 * (a test holds a writer there while the link is lost).
			 **/
			std::function<void()> m_before_write{};
		};

		/**
		 * Create a bus, not open yet.
		 * @param p_namespace The namespace (part of the rendezvous folder)
		 * @param p_node_id The node id of this process in the namespace (announced to the other processes)
		 * @param p_active_read How long the reader keeps polling after a message before it sleeps (0: it always sleeps)
		 * @param p_max_bytes Largest envelope accepted from a link
		 * @param p_handlers What the bus hands to its transport
		 **/
		MachineBus(std::string p_namespace, std::string p_node_id, std::chrono::microseconds p_active_read,
				   std::size_t p_max_bytes, Handlers p_handlers);

		MachineBus(const MachineBus&) = delete;
		MachineBus& operator=(const MachineBus&) = delete;

		/**
		 * Close the bus if open.
		 **/
		~MachineBus();

		/**
		 * Listen in the rendezvous folder, connect to the processes already there, start the reader. Under macOS and Linux,
		 * the folder of the namespace is closed to the other users (mode 700) and its parent is one they cannot write in;
		 * otherwise the bus does not open.
		 * @return Success, or InvalidConfiguration (folder unusable or open to other users, socket path too long) or
		 * TransportFailure
		 **/
		Result<void> open();

		/**
		 * Wake the reader and wait for it to stop, close the links and remove the socket of this process.
		 **/
		void close();

		/**
		 * Keep an open bus that never had a link for the next transport of this process, instead of closing it: its
		 * thread and its socket cost more than a short simulation. It closes by itself after a second, or as soon as
		 * another process comes, which finds nobody here. Never under Windows, where a thread cannot be waited for while
		 * a library is unloaded.
		 * @param p_bus The bus, its handlers never called again; taken on success only
		 * @return True when it is kept, false when it remains to be closed
		 **/
		static bool park(std::unique_ptr<MachineBus>& p_bus);

		/**
		 * Take the bus kept by park(), if it is still open and fits.
		 * @param p_namespace The namespace
		 * @param p_node_id The node id of the new transport: nobody was told the last one
		 * @param p_active_read How long its reader polls after a message
		 * @param p_max_bytes Largest envelope accepted from a link
		 * @param p_handlers What the bus hands to its new transport
		 * @return The bus, open, or null
		 **/
		[[nodiscard]] static std::unique_ptr<MachineBus> take_parked(const std::string& p_namespace,
																	 std::string p_node_id,
																	 std::chrono::microseconds p_active_read,
																	 std::size_t p_max_bytes, Handlers p_handlers);

		/**
		 * Send a publication to the other processes.
		 * @param p_address The destination
		 * @param p_bytes The encoded envelope
		 **/
		void publish(const Address& p_address, const std::vector<std::uint8_t>& p_bytes);

		/**
		 * The rendezvous folder of a namespace: CAM_LOCAL_DIR when set, otherwise /tmp/cam-<user id> (macOS, Linux) or
		 * the temporary folder of the user followed by cam (Windows), then the namespace.
		 * @param p_namespace The namespace
		 * @return The folder
		 **/
		[[nodiscard]] static std::filesystem::path rendezvous_folder(const std::string& p_namespace);

#if !defined(_WIN32)
		/**
		 * What a folder is to the bus.
		 **/
		enum class Place : std::uint8_t {
			DefaultParent,  // /tmp/cam-<user id>
			GivenParent,    // CAM_LOCAL_DIR, the choice of the user, which may be a link
			Namespace       // the folder of the namespace, in one of the two
		};

		/**
		 * Why a folder of the rendezvous could be changed by another user. The folder of the namespace is a folder of the
		 * user, closed to the others; its parent is the user's, or root's and sticky (/tmp), and no one else writes in it.
		 * @param p_folder The folder
		 * @param p_place What it is to the bus
		 * @return The reason, empty when no other user can change it
		 **/
		[[nodiscard]] static std::string why_unsafe(const std::filesystem::path& p_folder, Place p_place);
#endif

		/**
		 * Whether another process is linked: without one, publish() has nobody to write to.
		 * @return True with one link at least
		 **/
		[[nodiscard]] bool has_links() const;

		/**
		 * The node ids of the processes linked now.
		 * @return The node ids, one per process (a link without its hello yet is left out)
		 **/
		[[nodiscard]] std::vector<std::string> linked_nodes() const;

	private:
		struct Link;

		/**
		 * Accept a link from a newcomer (reader thread).
		 **/
		void accept_link();

		/**
		 * Register a link and send it the hello and the snapshot.
		 * @param p_link The link
		 **/
		void add_link(const std::shared_ptr<Link>& p_link);

		/**
		 * Forget a link; when it was the last one to its process, that process is gone.
		 * @param p_link The link
		 **/
		void lose_link(const std::shared_ptr<Link>& p_link);

		/**
		 * What a read on a link gave.
		 **/
		enum class Read : std::uint8_t {
			Data,     ///< bytes came and their complete frames were handed over
			Nothing,  ///< nothing waiting (a read that does not wait)
			Closed    ///< the link is closed or broken
		};

		/**
		 * Read what a link holds and hand over its complete frames (reader thread).
		 * @param p_link The link
		 * @param p_wait True when the poll said the link is readable; false to read only what already waits
		 * @return What the read gave
		 **/
		Read read_link(const std::shared_ptr<Link>& p_link, bool p_wait);

		/**
		 * Hand over the complete frames a link holds, and keep the start of the next one (reader thread).
		 * @param p_link The link
		 * @return False when it holds something else than a frame of this bus
		 **/
		bool take_frames(const std::shared_ptr<Link>& p_link);

		/**
		 * Hand over a frame: the hello of its process, or a publication (reader thread).
		 * @param p_link The link
		 * @param p_frame The frame, without its size
		 * @return False when it is not a frame of this bus
		 **/
		bool take_frame(const std::shared_ptr<Link>& p_link, std::span<const std::uint8_t> p_frame);

		/**
		 * The hello of a link names its process; of two links between the same processes, the one opened by the smaller
		 * node id stays.
		 * @param p_link The link
		 * @param p_node The node id it announced
		 **/
		void on_hello(const std::shared_ptr<Link>& p_link, const std::string& p_node);

		/**
		 * Someone connects, or the reader wakes for nothing: accept, or retire a parked bus (reader thread).
		 * @param p_someone Whether a connection waits on the listening socket
		 * @return False when the bus is retired: the reader ends
		 **/
		bool welcome(bool p_someone);

		/**
		 * The reader: polls the listening socket and every link.
		 **/
		void read_loop();

		/**
		 * Close the socket of a link, under its write lock: a writer that saw the link alive never writes to a
		 * descriptor that another file or socket took since.
		 * @param p_link The link
		 **/
		static void close_link(Link& p_link);

		/**
		 * Write a frame on one link.
		 * @param p_link The link
		 * @param p_frame The frame
		 **/
		void send_frame(Link& p_link, const std::vector<std::uint8_t>& p_frame) const;

		/**
		 * Namespace.
		 **/
		std::string m_namespace;

		/**
		 * Node id of this process.
		 **/
		std::string m_node_id;

		/**
		 * How long the reader keeps polling after a message.
		 **/
		std::chrono::microseconds m_active_read;

		/**
		 * Largest envelope accepted.
		 **/
		std::size_t m_max_bytes;

		/**
		 * What the bus hands to its transport.
		 **/
		Handlers m_handlers;

		/**
		 * Socket file of this process.
		 **/
		std::filesystem::path m_socket_path;

		/**
		 * Listening socket (native handle), or the invalid value.
		 **/
		std::uintptr_t m_listener;

		/**
		 * True between open() and close().
		 **/
		std::atomic<bool> m_open{false};

		/**
		 * Held while a link is accepted, and to park the bus or take it: the reader calls no handler of a transport that
		 * left. Guards m_handlers of a bus without a link, m_parked, m_parked_until and m_retired.
		 **/
		std::mutex m_use_mutex;

		/**
		 * True while no transport uses the bus.
		 **/
		bool m_parked = false;

		/**
		 * When a parked bus closes by itself.
		 **/
		std::chrono::steady_clock::time_point m_parked_until;

		/**
		 * True once the reader closed a parked bus.
		 **/
		bool m_retired = false;

		/**
		 * The reader.
		 **/
		std::thread m_reader;

		/**
		 * Guards m_links.
		 **/
		mutable std::mutex m_links_mutex;

		/**
		 * The live links.
		 **/
		std::vector<std::shared_ptr<Link>> m_links;

		/**
		 * Changes with m_links: the reader copies the links only when they changed, so that its polling loop takes no
		 * lock a publisher may wait on (a thread asleep on a lock costs a wake up, as one asleep in recv).
		 **/
		std::atomic<std::uint64_t> m_links_version{0};
	};

} // namespace cam::transport
