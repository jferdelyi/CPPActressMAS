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

#include <CPPActressMAS/transport/loopback/MachineBus.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <system_error>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace cam::transport {

	namespace {

#if defined(_WIN32)
		using native_socket = SOCKET;
		const native_socket INVALID_NATIVE = INVALID_SOCKET;
		using poll_entry = WSAPOLLFD;
		constexpr short READABLE = POLLRDNORM;

		// Closes a socket
		void close_native(const native_socket p_socket) {
			::closesocket(p_socket);
		}
		// Ends both directions of a socket
		void shutdown_native(const native_socket p_socket) {
			::shutdown(p_socket, SD_BOTH);
		}
		// Waits for the sockets of p_entries, at most p_timeout_ms
		int poll_native(poll_entry* p_entries, const std::size_t p_count, const int p_timeout_ms) {
			return ::WSAPoll(p_entries, static_cast<ULONG>(p_count), p_timeout_ms);
		}
		// Makes a socket nonblocking; false when it fails
		bool set_nonblocking_native(const native_socket p_socket) {
			u_long l_one = 1;
			return ::ioctlsocket(p_socket, FIONBIO, &l_one) == 0;
		}
#else
		using native_socket = int;
		const native_socket INVALID_NATIVE = -1;
		using poll_entry = pollfd;
		constexpr short READABLE = POLLIN;

		// Closes a socket
		void close_native(const native_socket p_socket) {
			::close(p_socket);
		}
		// Ends both directions of a socket
		void shutdown_native(const native_socket p_socket) {
			::shutdown(p_socket, SHUT_RDWR);
		}
		// Waits for the sockets of p_entries, at most p_timeout_ms
		int poll_native(poll_entry* p_entries, const std::size_t p_count, const int p_timeout_ms) {
			return ::poll(p_entries, static_cast<nfds_t>(p_count), p_timeout_ms);
		}
		// Makes a socket nonblocking; false when it fails
		bool set_nonblocking_native(const native_socket p_socket) {
			const int l_flags = ::fcntl(p_socket, F_GETFL, 0);
			// NOLINTNEXTLINE(bugprone-signed-bitwise): the flags of fcntl are an int
			return l_flags >= 0 && ::fcntl(p_socket, F_SETFL, l_flags | O_NONBLOCK) == 0;
		}
#endif

		// A socket as the handle the bus keeps
		std::uintptr_t to_handle(const native_socket p_socket) {
			return static_cast<std::uintptr_t>(p_socket);
		}
		// The socket of a handle the bus keeps
		native_socket to_native(const std::uintptr_t p_handle) {
			return static_cast<native_socket>(p_handle);
		}

		// The first frame of a link: the node id of its sender, as target, and no payload
		constexpr std::uint8_t HELLO = 0xFF;
		// Characters of the node id in the name of a socket file
		constexpr std::size_t SOCKET_NAME_LENGTH = 12;
		// A socket file that refuses connections is removed only once that old: a newcomer between bind and listen refuses
		// for an instant
		constexpr auto STALE_AFTER = std::chrono::seconds(2);
		// The reader sleeps at most that long while nothing comes; close() wakes it at once (wake_reader), and waits that
		// long only when it cannot connect to the listening socket
		constexpr int SLEEP_MS = 50;

		// How long a bus without a transport waits for the next one (MachineBus::park)
		constexpr auto PARKED_FOR = std::chrono::seconds(1);
		// While active, the reader looks at the listening socket once every that many turns: a newcomer is let in even
		// during a steady exchange
		constexpr unsigned LISTENER_EVERY = 256;

		// The error of a rendezvous that cannot be used
		Error invalid_configuration(const std::string& p_message) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, p_message);
		}

#if !defined(_WIN32)
		// Closes a folder to the other users of the machine; a link keeps the rights of what it names. A folder that stays
		// open is refused right after (why_unsafe), which says why
		void close_to_the_others(const std::filesystem::path& p_folder) {
			std::error_code l_error;
			if (!std::filesystem::is_symlink(p_folder, l_error)) {
				std::filesystem::permissions(p_folder, std::filesystem::perms::owner_all,
											 std::filesystem::perm_options::replace, l_error);
			}
		}
#endif

		// The address of a socket file, if its path fits
		bool make_address(const std::filesystem::path& p_path, sockaddr_un& p_address) {
			const std::string l_path = p_path.string();
			std::memset(&p_address, 0, sizeof p_address);
			p_address.sun_family = AF_UNIX;
			if (l_path.size() >= sizeof p_address.sun_path) {
				return false;
			}
			std::memcpy(p_address.sun_path, l_path.data(), l_path.size());
			return true;
		}

		// A connection to the listening socket of this process, which its reader watches in poll(): the reader wakes at
		// once. Never blocks (a full queue of the listening socket refuses it); invalid when it cannot be made
		native_socket wake_reader(const std::filesystem::path& p_socket_path) {
			sockaddr_un l_address{};
			if (!make_address(p_socket_path, l_address)) {
				return INVALID_NATIVE;
			}
			const native_socket l_socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
			if (l_socket == INVALID_NATIVE) {
				return INVALID_NATIVE;
			}
			if (!set_nonblocking_native(l_socket)) {
				close_native(l_socket);
				return INVALID_NATIVE;
			}
			// Under way (EINPROGRESS, WSAEWOULDBLOCK) is enough: the listening socket becomes readable
			(void) ::connect(l_socket, reinterpret_cast<const sockaddr*>(&l_address), sizeof l_address);
			return l_socket;
		}

		// length (4 bytes, little endian), address kind (1), target length (2), target, payload
		std::vector<std::uint8_t> make_frame(const std::uint8_t p_kind, const std::string& p_target,
											 const std::vector<std::uint8_t>& p_payload) {
			const std::size_t l_rest = 1 + 2 + p_target.size() + p_payload.size();
			std::vector<std::uint8_t> l_frame(4 + l_rest);
			for (std::size_t i = 0; i < 4; i++) {
				l_frame[i] = static_cast<std::uint8_t>(l_rest >> (8 * i));
			}
			l_frame[4] = p_kind;
			l_frame[5] = static_cast<std::uint8_t>(p_target.size());
			l_frame[6] = static_cast<std::uint8_t>(p_target.size() >> 8);
			std::memcpy(l_frame.data() + 7, p_target.data(), p_target.size());
			if (!p_payload.empty()) {
				std::memcpy(l_frame.data() + 7 + p_target.size(), p_payload.data(), p_payload.size());
			}
			return l_frame;
		}

#if defined(_WIN32)
		// Winsock is started once per open bus and stopped with it
		bool start_sockets() {
			WSADATA l_data;
			return ::WSAStartup(MAKEWORD(2, 2), &l_data) == 0;
		}
		// Stops Winsock, started by start_sockets
		void stop_sockets() {
			::WSACleanup();
		}
#else
		// No socket library to start outside Windows
		bool start_sockets() {
			return true;
		}
		// Nothing to stop outside Windows
		void stop_sockets() {}
#endif

		// The folder given by CAM_LOCAL_DIR, empty when it is not set (MSVC deprecates std::getenv: _dupenv_s there)
		std::string given_local_dir() {
#if defined(_MSC_VER)
			char* l_value = nullptr;
			std::size_t l_size = 0;
			if (_dupenv_s(&l_value, &l_size, "CAM_LOCAL_DIR") != 0 || l_value == nullptr) {
				return {};
			}
			std::string l_folder(l_value);
			std::free(l_value);
			return l_folder;
#else
			const char* l_value = std::getenv("CAM_LOCAL_DIR");
			return l_value != nullptr ? l_value : "";
#endif
		}

		// This process, which fork() copies without its threads
		long process_id() {
#if defined(_WIN32)
			return 0;
#else
			return static_cast<long>(::getpid());
#endif
		}

		// The bus that waits for the next transport
		struct Parking {
			std::mutex m_mutex{};
			std::unique_ptr<MachineBus> m_bus{};
			long m_process = 0;  // that parked it: a child made by fork() has neither its reader nor its socket
			bool m_over = false;
		};

		// Never destroyed: an environment may end after the static objects of this file
		Parking& parking() {
			static auto* const s_parking = new Parking();
			// Closes the bus that waits when the program ends
			static const struct Closer {
				~Closer() {
					std::unique_ptr<MachineBus> l_bus;
					const std::lock_guard<std::mutex> l_lock(s_parking->m_mutex);
					s_parking->m_over = true;
					if (s_parking->m_process == process_id()) {
						l_bus.swap(s_parking->m_bus);
					}
				}
			} s_closer;
			return *s_parking;
		}

		// Closes the folder of a namespace to the other users: the machine acts in the administration channel because only
		// its user reaches this folder; an error when another user could still change it
		Result<void> close_rendezvous(const std::filesystem::path& p_folder) {
#if defined(_WIN32)
			// No effect under Windows, where the temporary folder of the user is already closed to the others
			std::error_code l_ignored;
			std::filesystem::permissions(p_folder, std::filesystem::perms::owner_all,
										 std::filesystem::perm_options::replace, l_ignored);
#else
			// The default parent is closed too; one given by CAM_LOCAL_DIR is checked, not changed
			using Place = MachineBus::Place;
			const Place l_parent_place = given_local_dir().empty() ? Place::DefaultParent : Place::GivenParent;
			if (l_parent_place == Place::DefaultParent) {
				close_to_the_others(p_folder.parent_path());
			}
			close_to_the_others(p_folder);
			for (const auto& [l_path, l_place]:
				 {std::pair{p_folder.parent_path(), l_parent_place}, std::pair{p_folder, Place::Namespace}}) {
				if (const std::string l_why = MachineBus::why_unsafe(l_path, l_place); !l_why.empty()) {
					return invalid_configuration("the rendezvous folder " + l_path.string() + " is refused: " + l_why);
				}
			}
#endif
			return {};
		}

	} // namespace

	struct MachineBus::Link {
		native_socket m_socket = INVALID_NATIVE;
		bool m_outgoing = false;              // opened by this process
		std::string m_node;                   // known after its hello; written by the reader under m_links_mutex
		std::vector<std::uint8_t> m_buffer;   // bytes not handed over yet (reader thread only)
		std::size_t m_read_offset = 0;        // first byte of m_buffer not handed over (reader thread only)
		std::mutex m_write_mutex;
		std::atomic<bool> m_alive{true};
	};

	MachineBus::MachineBus(std::string p_namespace, std::string p_node_id,
						   const std::chrono::microseconds p_active_read, const std::size_t p_max_bytes,
						   Handlers p_handlers) :
			m_namespace(std::move(p_namespace)),
			m_node_id(std::move(p_node_id)),
			m_active_read(p_active_read),
			m_max_bytes(p_max_bytes),
			m_handlers(std::move(p_handlers)),
			m_listener(to_handle(INVALID_NATIVE)) {}

	MachineBus::~MachineBus() {
		try {
			close();
		} catch (...) {
			// ignored: a destructor does not throw, and the reader has ended (close)
		}
	}

	std::filesystem::path MachineBus::rendezvous_folder(const std::string& p_namespace) {
		if (const std::string l_folder = given_local_dir(); !l_folder.empty()) {
			return std::filesystem::path(l_folder) / p_namespace;
		}
#if defined(_WIN32)
		std::error_code l_error;
		return std::filesystem::temp_directory_path(l_error) / "cam" / p_namespace;
#else
		return std::filesystem::path("/tmp") / ("cam-" + std::to_string(::getuid())) / p_namespace;
#endif
	}

#if !defined(_WIN32)
	std::string MachineBus::why_unsafe(const std::filesystem::path& p_folder, const Place p_place) {
		const bool l_parent = p_place != Place::Namespace;
		struct stat l_stat{};
		// Only a parent that was given may be reached through a link: whoever made another one could point it elsewhere
		if ((p_place == Place::GivenParent ? ::stat(p_folder.c_str(), &l_stat) : ::lstat(p_folder.c_str(), &l_stat)) !=
			0) {
			return std::strerror(errno);
		}
		if (!S_ISDIR(l_stat.st_mode)) {
			return S_ISLNK(l_stat.st_mode) ? "a symbolic link" : "not a folder";
		}
		if (l_stat.st_uid != ::getuid() && !(l_parent && l_stat.st_uid == 0)) {
			return "owned by another user";
		}
		if (l_parent) {
			// NOLINTNEXTLINE(bugprone-signed-bitwise): the modes of a file are signed constants
			const bool l_others_write = (l_stat.st_mode & (S_IWGRP | S_IWOTH)) != 0;
			return l_others_write && (l_stat.st_mode & S_ISVTX) == 0 ? "other users may write in it" : "";
		}
		// NOLINTNEXTLINE(bugprone-signed-bitwise): the modes of a file are signed constants
		return (l_stat.st_mode & (S_IRWXG | S_IRWXO)) != 0 ? "open to other users" : "";
	}
#endif

	Result<void> MachineBus::open() {
		if (m_open) {
			return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "machine bus already open");
		}
		const std::filesystem::path l_folder = rendezvous_folder(m_namespace);
		std::error_code l_error;
		std::filesystem::create_directories(l_folder, l_error);
		if (l_error) {
			return invalid_configuration("cannot create the rendezvous folder " + l_folder.string() + ": " +
										 l_error.message());
		}
		if (const auto l_closed = close_rendezvous(l_folder); !l_closed) {
			return l_closed;
		}
		m_socket_path = l_folder / (m_node_id.substr(0, SOCKET_NAME_LENGTH) + ".sock");
		sockaddr_un l_address{};
		if (!make_address(m_socket_path, l_address)) {
			return invalid_configuration("socket path too long for the machine bus: " + m_socket_path.string() +
										 " (set CAM_LOCAL_DIR to a shorter folder)");
		}
		if (!start_sockets()) {
			return make_error(ErrorCategory::Transport, ErrorCode::TransportFailure,
							  "cannot start the sockets of the machine bus");
		}
		const native_socket l_listener = ::socket(AF_UNIX, SOCK_STREAM, 0);
		if (l_listener == INVALID_NATIVE) {
			stop_sockets();
			return make_error(ErrorCategory::Transport, ErrorCode::TransportFailure,
							  "cannot create the socket of the machine bus");
		}
		// The name comes from the node, new at each opening: a file already there is rare, and removed only then
		const auto l_bind = [&] {
			return ::bind(l_listener, reinterpret_cast<const sockaddr*>(&l_address), sizeof l_address) == 0;
		};
		if ((!l_bind() && !(std::filesystem::remove(m_socket_path, l_error) && l_bind())) ||
			::listen(l_listener, 16) != 0) {
			close_native(l_listener);
			stop_sockets();
			return make_error(ErrorCategory::Transport, ErrorCode::TransportFailure,
							  "cannot listen on " + m_socket_path.string());
		}
		m_listener = to_handle(l_listener);
		m_open = true;
		// The processes already there: connect to each; a socket that refuses for a while is left by a dead process
		for (const auto& l_entry: std::filesystem::directory_iterator(l_folder, l_error)) {
			const std::filesystem::path& l_path = l_entry.path();
			if (l_path.extension() != ".sock" || l_path == m_socket_path) {
				continue;
			}
			sockaddr_un l_peer{};
			if (!make_address(l_path, l_peer)) {
				continue;
			}
			const native_socket l_socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
			if (l_socket == INVALID_NATIVE) {
				continue;
			}
			if (::connect(l_socket, reinterpret_cast<const sockaddr*>(&l_peer), sizeof l_peer) != 0) {
				close_native(l_socket);
				std::error_code l_ignored;
				const auto l_written = std::filesystem::last_write_time(l_path, l_ignored);
				if (!l_ignored && std::filesystem::file_time_type::clock::now() - l_written > STALE_AFTER) {
					std::filesystem::remove(l_path, l_ignored);
				}
				continue;
			}
			auto l_link = std::make_shared<Link>();
			l_link->m_socket = l_socket;
			l_link->m_outgoing = true;
			add_link(l_link);
		}
		m_reader = std::thread([this] { read_loop(); });
		return {};
	}

	void MachineBus::close() {
		if (!m_open.exchange(false)) {
			return;
		}
		// The reader may sleep in poll() for SLEEP_MS: woken, it sees the bus closed at once
		native_socket l_waking = INVALID_NATIVE;
		try {
			l_waking = wake_reader(m_socket_path);
		} catch (...) {
			// ignored: the reader wakes by itself within SLEEP_MS
		}
		// Before the wait, the reader leaving meanwhile: nobody finds this process any more
		std::error_code l_ignored;
		std::filesystem::remove(m_socket_path, l_ignored);
		if (m_reader.joinable()) {
			m_reader.join();
		}
		if (l_waking != INVALID_NATIVE) {
			close_native(l_waking);
		}
		std::vector<std::shared_ptr<Link>> l_links;
		{
			const std::lock_guard<std::mutex> l_lock(m_links_mutex);
			l_links.swap(m_links);
		}
		for (const auto& l_link: l_links) {
			close_link(*l_link);
		}
		if (!m_retired) {
			close_native(to_native(m_listener));
			m_listener = to_handle(INVALID_NATIVE);
		}
		stop_sockets();
	}

	void MachineBus::publish(const Address& p_address, const std::vector<std::uint8_t>& p_bytes) {
		if (!m_open) {
			return;
		}
		const auto l_frame = make_frame(static_cast<std::uint8_t>(p_address.m_kind), p_address.m_target, p_bytes);
		std::vector<std::shared_ptr<Link>> l_links;
		{
			const std::lock_guard<std::mutex> l_lock(m_links_mutex);
			l_links = m_links;
		}
		for (const auto& l_link: l_links) {
			if (l_link->m_alive) {
				send_frame(*l_link, l_frame);
			}
		}
	}

	bool MachineBus::has_links() const {
		const std::lock_guard<std::mutex> l_lock(m_links_mutex);
		return !m_links.empty();
	}

	std::vector<std::string> MachineBus::linked_nodes() const {
		std::vector<std::string> l_nodes;
		const std::lock_guard<std::mutex> l_lock(m_links_mutex);
		for (const auto& l_link: m_links) {
			if (l_link->m_alive && !l_link->m_node.empty() &&
				std::find(l_nodes.begin(), l_nodes.end(), l_link->m_node) == l_nodes.end()) {
				l_nodes.push_back(l_link->m_node);
			}
		}
		return l_nodes;
	}

	void MachineBus::close_link(Link& p_link) {
		p_link.m_alive = false;
		shutdown_native(p_link.m_socket);  // a writer blocked on it returns
		const std::lock_guard<std::mutex> l_lock(p_link.m_write_mutex);
		close_native(p_link.m_socket);
		p_link.m_socket = INVALID_NATIVE;
	}

	void MachineBus::send_frame(Link& p_link, const std::vector<std::uint8_t>& p_frame) const {
		if (m_handlers.m_before_write) {
			m_handlers.m_before_write();
		}
		const std::lock_guard<std::mutex> l_lock(p_link.m_write_mutex);
		// A link is closed under this lock (close_link): once closed, its descriptor may be another file's
		if (!p_link.m_alive || p_link.m_socket == INVALID_NATIVE) {
			return;
		}
		std::size_t l_done = 0;
		while (l_done < p_frame.size()) {
#if defined(_WIN32)
			const int l_sent = ::send(p_link.m_socket, reinterpret_cast<const char*>(p_frame.data() + l_done),
									  static_cast<int>(p_frame.size() - l_done), 0);
#elif defined(MSG_NOSIGNAL)
			// A write on a link whose other end is gone returns an error instead of raising SIGPIPE (Linux)
			const auto l_sent = ::send(p_link.m_socket, p_frame.data() + l_done, p_frame.size() - l_done, MSG_NOSIGNAL);
#else
			const auto l_sent = ::send(p_link.m_socket, p_frame.data() + l_done, p_frame.size() - l_done, 0);
#endif
			if (l_sent <= 0) {
				p_link.m_alive = false;  // the reader sees the end of the link and forgets it
				return;
			}
			l_done += static_cast<std::size_t>(l_sent);
		}
	}

	void MachineBus::add_link(const std::shared_ptr<Link>& p_link) {
#if defined(SO_NOSIGPIPE)
		// A write on a link whose other end is gone returns an error instead of raising SIGPIPE (macOS)
		const int l_one = 1;
		setsockopt(p_link->m_socket, SOL_SOCKET, SO_NOSIGPIPE, &l_one, sizeof(l_one));
#endif
		{
			const std::lock_guard<std::mutex> l_lock(m_links_mutex);
			m_links.push_back(p_link);
			m_links_version.fetch_add(1, std::memory_order_release);
		}
		send_frame(*p_link, make_frame(HELLO, m_node_id, {}));
		if (m_handlers.m_snapshot) {
			for (const auto& [l_address, l_bytes]: m_handlers.m_snapshot()) {
				send_frame(*p_link,
						   make_frame(static_cast<std::uint8_t>(l_address.m_kind), l_address.m_target, l_bytes));
			}
		}
	}

	bool MachineBus::welcome(const bool p_someone) {
		const std::lock_guard<std::mutex> l_lock(m_use_mutex);
		if (!m_parked) {
			if (p_someone) {
				accept_link();
			}
			return true;
		}
		if (!p_someone && std::chrono::steady_clock::now() < m_parked_until) {
			return true;
		}
		// The newcomer sees its connection end, as if this process had just left
		m_retired = true;
		std::error_code l_ignored;
		std::filesystem::remove(m_socket_path, l_ignored);
		close_native(to_native(m_listener));
		m_listener = to_handle(INVALID_NATIVE);
		return false;
	}

	bool MachineBus::park(std::unique_ptr<MachineBus>& p_bus) {
#if defined(_WIN32)
		return false;
#else
		Parking& l_parking = parking();
		const std::lock_guard<std::mutex> l_lock(l_parking.m_mutex);
		if (l_parking.m_over || l_parking.m_bus) {
			return false;
		}
		{
			const std::lock_guard<std::mutex> l_use(p_bus->m_use_mutex);
			if (!p_bus->m_open || p_bus->m_links_version.load(std::memory_order_acquire) != 0) {
				return false;
			}
			p_bus->m_handlers = {};
			p_bus->m_parked = true;
			p_bus->m_parked_until = std::chrono::steady_clock::now() + PARKED_FOR;
		}
		l_parking.m_bus = std::move(p_bus);
		l_parking.m_process = process_id();
		return true;
#endif
	}

	std::unique_ptr<MachineBus> MachineBus::take_parked(const std::string& p_namespace, std::string p_node_id,
														const std::chrono::microseconds p_active_read,
														const std::size_t p_max_bytes, Handlers p_handlers) {
		std::unique_ptr<MachineBus> l_bus;
		{
			Parking& l_parking = parking();
			const std::lock_guard<std::mutex> l_lock(l_parking.m_mutex);
			if (l_parking.m_process == process_id()) {
				l_bus = std::move(l_parking.m_bus);
			}
		}
		if (!l_bus) {
			return nullptr;
		}
		std::error_code l_ignored;
		const bool l_fits = l_bus->m_active_read == p_active_read && l_bus->m_max_bytes == p_max_bytes &&
							l_bus->m_socket_path.parent_path() == rendezvous_folder(p_namespace) &&
							std::filesystem::exists(l_bus->m_socket_path, l_ignored);
		{
			const std::lock_guard<std::mutex> l_use(l_bus->m_use_mutex);
			if (l_fits && !l_bus->m_retired) {
				l_bus->m_handlers = std::move(p_handlers);
				l_bus->m_node_id = std::move(p_node_id);
				l_bus->m_parked = false;
				return l_bus;
			}
		}
		return nullptr;  // closed here, the lock released
	}

	void MachineBus::accept_link() {
		const native_socket l_socket = ::accept(to_native(m_listener), nullptr, nullptr);
		if (l_socket == INVALID_NATIVE) {
			return;
		}
		auto l_link = std::make_shared<Link>();
		l_link->m_socket = l_socket;
		add_link(l_link);
	}

	void MachineBus::lose_link(const std::shared_ptr<Link>& p_link) {
		p_link->m_alive = false;
		bool l_last = !p_link->m_node.empty();
		{
			const std::lock_guard<std::mutex> l_lock(m_links_mutex);
			m_links.erase(std::remove(m_links.begin(), m_links.end(), p_link), m_links.end());
			m_links_version.fetch_add(1, std::memory_order_release);
			for (const auto& l_other: m_links) {
				if (l_other->m_alive && l_other->m_node == p_link->m_node) {
					l_last = false;
				}
			}
		}
		close_link(*p_link);
		if (l_last && m_handlers.m_node_lost) {
			m_handlers.m_node_lost(p_link->m_node);
		}
	}

	void MachineBus::on_hello(const std::shared_ptr<Link>& p_link, const std::string& p_node) {
		std::shared_ptr<Link> l_extra;
		{
			// The node of a link changes under this lock: linked_nodes() reads it from any thread
			const std::lock_guard<std::mutex> l_lock(m_links_mutex);
			p_link->m_node = p_node;
			for (const auto& l_other: m_links) {
				if (l_other != p_link && l_other->m_alive && l_other->m_node == p_node) {
					// Both processes connected to each other at once: keep the link opened by the smaller node id
					const bool l_keep_outgoing = m_node_id < p_node;
					l_extra = (p_link->m_outgoing == l_keep_outgoing) ? l_other : p_link;
					break;
				}
			}
			if (l_extra) {
				l_extra->m_node.clear();  // its end is not the end of the process
			}
		}
		if (l_extra) {
			l_extra->m_alive = false;
			shutdown_native(l_extra->m_socket);
		}
	}

	bool MachineBus::take_frame(const std::shared_ptr<Link>& p_link, const std::span<const std::uint8_t> p_frame) {
		const std::uint8_t l_kind = p_frame[0];
		const std::size_t l_target_size =
			static_cast<std::size_t>(p_frame[1]) | (static_cast<std::size_t>(p_frame[2]) << 8);
		if (3 + l_target_size > p_frame.size()) {
			return false;
		}
		std::string l_target(reinterpret_cast<const char*>(p_frame.data() + 3), l_target_size);
		const auto l_content = p_frame.subspan(3 + l_target_size);
		std::vector<std::uint8_t> l_payload(l_content.begin(), l_content.end());
		if (l_kind == HELLO) {
			on_hello(p_link, l_target);
		} else if (l_kind <= static_cast<std::uint8_t>(AddressKind::NodePresence) && m_handlers.m_receive) {
			m_handlers.m_receive(Address{static_cast<AddressKind>(l_kind), m_namespace, std::move(l_target)},
								 std::move(l_payload));
		}
		return true;
	}

	bool MachineBus::take_frames(const std::shared_ptr<Link>& p_link) {
		std::vector<std::uint8_t>& l_buffer = p_link->m_buffer;
		while (l_buffer.size() - p_link->m_read_offset >= 4) {
			const std::uint8_t* l_head = l_buffer.data() + p_link->m_read_offset;
			std::size_t l_size = 0;
			for (std::size_t i = 0; i < 4; i++) {
				l_size |= static_cast<std::size_t>(l_head[i]) << (8 * i);
			}
			if (l_size < 3 || l_size > m_max_bytes + 1024) {
				return false;  // not a frame of this bus
			}
			if (l_buffer.size() - p_link->m_read_offset < 4 + l_size) {
				break;  // the rest comes next
			}
			p_link->m_read_offset += 4 + l_size;
			if (!take_frame(p_link, {l_head + 4, l_size})) {
				return false;
			}
		}
		if (p_link->m_read_offset == l_buffer.size()) {
			l_buffer.clear();
			p_link->m_read_offset = 0;
		} else if (p_link->m_read_offset > l_buffer.size() / 2) {
			l_buffer.erase(l_buffer.begin(), l_buffer.begin() + static_cast<std::ptrdiff_t>(p_link->m_read_offset));
			p_link->m_read_offset = 0;
		}
		return true;
	}

	MachineBus::Read MachineBus::read_link(const std::shared_ptr<Link>& p_link, const bool p_wait) {
		std::uint8_t l_chunk[65536];
#if defined(_WIN32)
		if (!p_wait) {
			// No MSG_DONTWAIT under Windows: ask how many bytes wait
			u_long l_waiting = 0;
			if (::ioctlsocket(p_link->m_socket, FIONREAD, &l_waiting) != 0) {
				return Read::Closed;
			}
			if (l_waiting == 0) {
				return Read::Nothing;
			}
		}
		const int l_read =
			::recv(p_link->m_socket, reinterpret_cast<char*>(l_chunk), static_cast<int>(sizeof l_chunk), 0);
#else
		const auto l_read = ::recv(p_link->m_socket, l_chunk, sizeof l_chunk, p_wait ? 0 : MSG_DONTWAIT);
		if (l_read < 0 && !p_wait && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return Read::Nothing;
		}
#endif
		if (l_read <= 0 || !p_link->m_alive) {
			return Read::Closed;
		}
		std::vector<std::uint8_t>& l_buffer = p_link->m_buffer;
		l_buffer.insert(l_buffer.end(), l_chunk, l_chunk + l_read);
		return take_frames(p_link) ? Read::Data : Read::Closed;
	}

	void MachineBus::read_loop() {
		auto l_last = std::chrono::steady_clock::now() - m_active_read;  // asleep until a first message
		std::vector<poll_entry> l_entries;
		std::vector<std::shared_ptr<Link>> l_links;
		std::uint64_t l_version = m_links_version.load(std::memory_order_acquire) + 1;  // copy at the first turn
		unsigned l_turn = 0;
		while (m_open) {
			if (const auto l_now = m_links_version.load(std::memory_order_acquire); l_now != l_version) {
				const std::lock_guard<std::mutex> l_lock(m_links_mutex);
				l_links = m_links;
				l_version = m_links_version.load(std::memory_order_relaxed);
			}
			// Active after a message: read what waits on each link without sleeping, as cheaply as possible (a poll costs
			// several microseconds under macOS, measured on 2026-11-30)
			if (std::chrono::steady_clock::now() - l_last < m_active_read) {
				if (++l_turn % LISTENER_EVERY == 0) {
					poll_entry l_listener{};
					l_listener.fd = to_native(m_listener);
					l_listener.events = READABLE;
					// NOLINTNEXTLINE(bugprone-signed-bitwise): the events of poll are a short
					if (poll_native(&l_listener, 1, 0) > 0 && (l_listener.revents & READABLE)) {
						accept_link();
					}
				}
				for (const auto& l_link: l_links) {
					const Read l_read = read_link(l_link, false);
					if (l_read == Read::Data) {
						l_last = std::chrono::steady_clock::now();
					} else if (l_read == Read::Closed) {
						lose_link(l_link);
					}
				}
				continue;
			}
			// Asleep until something comes on a link or on the listening socket
			l_entries.assign(1 + l_links.size(), poll_entry{});
			l_entries[0].fd = to_native(m_listener);
			l_entries[0].events = READABLE;
			for (std::size_t i = 0; i < l_links.size(); i++) {
				l_entries[1 + i].fd = l_links[i]->m_socket;
				l_entries[1 + i].events = READABLE;
			}
			if (poll_native(l_entries.data(), l_entries.size(), SLEEP_MS) <= 0) {
				if (!welcome(false)) {
					return;
				}
				continue;
			}
			if (!m_open) {
				break;  // woken by close(): its connection is not a process, never accepted
			}
			// NOLINTNEXTLINE(bugprone-signed-bitwise): the events of poll are a short
			if ((l_entries[0].revents & READABLE) && !welcome(true)) {
				return;
			}
			for (std::size_t i = 0; i < l_links.size(); i++) {
				if (l_entries[1 + i].revents == 0) {
					continue;
				}
				if (read_link(l_links[i], true) == Read::Data) {
					l_last = std::chrono::steady_clock::now();
				} else {
					lose_link(l_links[i]);
				}
			}
		}
	}

} // namespace cam::transport
