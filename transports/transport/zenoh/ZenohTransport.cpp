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

#include "ZenohTransport.h"

#include <chrono>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

#include <zenoh.hxx>

#include <CPPActressMAS/detail/Certificates.h>
#include <CPPActressMAS/util/Clock.h>
#include <CPPActressMAS/util/Identifier.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/transport/codec/ProtobufCodec.h>
#include "../ThreadSanitizer.h"

namespace cam::transport {

	namespace {

		/**
		 * zenoh-c hands our closures to its Rust threads with a synchronisation ThreadSanitizer cannot see (the
		 * runtime is not instrumented): these two calls tell it that what a thread wrote before handing a
		 * closure over happens before the callbacks that follow. They compile to nothing without the sanitizer.
		 **/
		void release_to_callbacks(void* p_sync) {
			detail::thread_sanitizer_release(p_sync);
		}

		void acquire_from_declarer(void* p_sync) {
			detail::thread_sanitizer_acquire(p_sync);
		}

		/**
		 * What zenoh-cpp calls just before it frees a closure. It marks the two ways of the closure it goes with: zenoh-cpp
		 * stores it last in the object it allocates, before the hand-over, so all that the closure holds happens before its
		 * callbacks, even one that runs before the declaration returns; and zenoh-c frees a closure once its last callback
		 * is over, so what the callbacks did, up to the end of their CallbackGuard, happens before that. Only the address of
		 * the counter is used, never its value.
		 **/
		class ClosureEnd {
		public:
			explicit ClosureEnd(void* p_sync) : m_sync(p_sync) {}
			ClosureEnd(const ClosureEnd& p_other) : m_sync(p_other.m_sync) { release_to_callbacks(m_sync); }
			ClosureEnd& operator=(const ClosureEnd&) = delete;
			~ClosureEnd() = default;
			void operator()() const { acquire_from_declarer(m_sync); }

		private:
			void* m_sync;
		};

		ClosureEnd acquire_from_callbacks(void* p_sync) {
			return ClosureEnd(p_sync);
		}

		// JSON5 array of strings for the endpoints of the configuration.
		std::string json_array(const std::vector<std::string>& p_values) {
			return json(p_values).dump();
		}

		// True for an endpoint that only this machine reaches: tcp/127.0.0.1:7447, tls/localhost:7447, tcp/[::1]:7447
		bool is_of_the_machine(const std::string& p_endpoint) {
			const std::string l_address = p_endpoint.substr(p_endpoint.find('/') + 1);
			const std::string l_host = l_address.substr(0, l_address.rfind(':'));
			// 127.example.org is a name, which anyone may own: digits and dots only
			return l_host == "localhost" || l_host == "[::1]" ||
				   (l_host.starts_with("127.") && l_host.find_first_not_of("0123456789.") == std::string::npos);
		}

		// Why the certificates of a configuration cannot be used, or nothing. Each program shows its own and asks for
		// the one of the others: a part of them would leave a program that nobody checked.
		std::string certificates_error(const TransportConfig& p_config) {
			if (!p_config.m_verify_peer) {
				return "zenoh always checks the certificates: m_verify_peer cannot be false";
			}
			for (const auto& [l_what, l_file]:
				 {std::pair{"the authority (m_ca_file, ca=)", &p_config.m_ca_file},
				  std::pair{"the certificate (m_certificate_file, cert=)", &p_config.m_certificate_file},
				  std::pair{"the key (m_key_file, key=)", &p_config.m_key_file}}) {
				if (l_file->empty()) {
					return std::string("zenoh with certificates needs three files: ") + l_what + " is missing";
				}
				if (!std::ifstream(*l_file)) {
					return "cannot read " + *l_file;
				}
			}
			return {};
		}

		// How the endpoints of a configuration begin: encrypted with certificates, in clear without
		std::string scheme_of(const TransportConfig& p_config) {
			return detail::has_certificates(p_config) ? "tls" : "tcp";
		}

		// The first endpoint that is not of the scheme of the configuration, or nothing: nothing in clear beside what is
		// encrypted, and nothing that looks encrypted without the files.
		std::string endpoints_error(const ZenohOptions& p_options, const bool p_encrypted) {
			for (const auto* l_endpoints: {&p_options.m_connect, &p_options.m_listen}) {
				for (const std::string& l_endpoint: *l_endpoints) {
					if (p_encrypted != l_endpoint.starts_with("tls/")) {
						return (p_encrypted ? "with certificates, a zenoh endpoint is tls/host:port: "
											: "a tls/ endpoint needs certificates: ") +
							   l_endpoint;
					}
				}
			}
			return {};
		}

		// Why a session cannot open with this configuration, or nothing.
		std::string configuration_error(const TransportConfig& p_config, const ZenohOptions& p_options) {
			if (!is_valid_namespace(p_config.m_namespace)) {
				return "invalid namespace";
			}
			if (p_options.m_mode != "peer" && p_options.m_mode != "client") {
				return "zenoh mode must be peer or client";
			}
			if (p_options.m_connect.empty() && p_options.m_listen.empty() && !p_options.m_multicast_scouting) {
				return "zenoh needs an endpoint: zenoh://host:port, ?listen=tcp/host:port or ?scouting=multicast";
			}
			const bool l_encrypted = detail::has_certificates(p_config);
			if (l_encrypted) {
				if (std::string l_error = certificates_error(p_config); !l_error.empty()) {
					return l_error;
				}
			}
			return endpoints_error(p_options, l_encrypted);
		}

		// Where the others may link to a peer that names no place to listen. Two peers that meet at a third one link to
		// each other directly, so each needs one: on the machine when all it reaches is there, everywhere otherwise.
		std::string default_listen(const ZenohOptions& p_options, const std::string& p_scheme) {
			const bool l_machine =
				!p_options.m_multicast_scouting && !p_options.m_connect.empty() &&
				std::all_of(p_options.m_connect.begin(), p_options.m_connect.end(), is_of_the_machine);
			if (!l_machine) {
				return p_scheme + "/[::]:0";
			}
			return p_scheme +
				   (p_options.m_connect.front().find("/[::1]") != std::string::npos ? "/[::1]:0" : "/127.0.0.1:0");
		}

		// The certificates of a session: both ends of every link show theirs, signed by the authority. The authority is
		// what is trusted, not the name in a certificate: a peer is reached at an address that no name says.
		void set_certificates(::zenoh::Config& p_config, const TransportConfig& p_files) {
			const std::string l_tls = "transport/link/tls/";
			p_config.insert_json5(l_tls + "root_ca_certificate", json(p_files.m_ca_file).dump());
			p_config.insert_json5(l_tls + "enable_mtls", "true");
			p_config.insert_json5(l_tls + "verify_name_on_connect", "false");
			for (const std::string l_end: {"listen", "connect"}) {
				p_config.insert_json5(l_tls + l_end + "_certificate", json(p_files.m_certificate_file).dump());
				p_config.insert_json5(l_tls + l_end + "_private_key", json(p_files.m_key_file).dump());
			}
		}

		// What Zenoh is given to open a session
		::zenoh::Config session_config(const TransportConfig& p_config, const ZenohOptions& p_options) {
			::zenoh::Config l_config = ::zenoh::Config::create_default();
			l_config.insert_json5("mode", "\"" + p_options.m_mode + "\"");
			l_config.insert_json5("scouting/multicast/enabled", p_options.m_multicast_scouting ? "true" : "false");
			if (!p_options.m_connect.empty()) {
				l_config.insert_json5("connect/endpoints", json_array(p_options.m_connect));
			}
			if (!p_options.m_listen.empty()) {
				l_config.insert_json5("listen/endpoints", json_array(p_options.m_listen));
			}
			if (detail::has_certificates(p_config)) {
				set_certificates(l_config, p_config);
			}
			return l_config;
		}

		// The bytes of a Zenoh payload
		std::vector<std::uint8_t> to_vector(const ::zenoh::Bytes& p_bytes) {
			return p_bytes.as_vector();
		}

		::zenoh::Session::PutOptions put_options() {
			::zenoh::Session::PutOptions l_options;
			l_options.congestion_control = Z_CONGESTION_CONTROL_BLOCK;
			l_options.priority = Z_PRIORITY_DATA;
			l_options.allowed_destination = Z_LOCALITY_REMOTE;
			return l_options;
		}

		::zenoh::Session::SubscriberOptions remote_only() {
			::zenoh::Session::SubscriberOptions l_options;
			l_options.allowed_origin = Z_LOCALITY_REMOTE;
			return l_options;
		}

		// The liveliness of what is already there, then its changes.
		::zenoh::Session::LivelinessSubscriberOptions with_history() {
			::zenoh::Session::LivelinessSubscriberOptions l_options;
			l_options.history = true;
			return l_options;
		}

		// Every answer to a question of another node.
		::zenoh::Session::QueryableOptions complete_to_remote() {
			::zenoh::Session::QueryableOptions l_options;
			l_options.complete = true;
			l_options.allowed_origin = Z_LOCALITY_REMOTE;
			return l_options;
		}

	} // namespace

	/**
	 * The Zenoh session and the declarations alive with it (private: no Zenoh type in the header).
	 * Subscribers, queryables and tokens are RAII objects: their destruction undeclares them.
	 **/
	struct ZenohTransport::Node {
		/**
		 * Declarations of one attached endpoint.
		 **/
		struct Handles {
			/**
			 * Subscribers of its keys.
			 **/
			std::vector<::zenoh::Subscriber<void>> m_subscribers;

			/**
			 * Queryable that serves its presence to the newcomers.
			 **/
			std::optional<::zenoh::Queryable<void>> m_queryable;

			/**
			 * Liveliness token of the environment.
			 **/
			std::optional<::zenoh::LivelinessToken> m_token;
		};

		/**
		 * The session.
		 **/
		::zenoh::Session m_session;

		/**
		 * Subscribers of the shared keys of the namespace.
		 **/
		std::vector<::zenoh::Subscriber<void>> m_shared;

		/**
		 * Subscriber of the liveliness tokens of the namespace.
		 **/
		std::optional<::zenoh::Subscriber<void>> m_liveliness;

		/**
		 * Liveliness token of this node.
		 **/
		std::optional<::zenoh::LivelinessToken> m_node_token;

		/**
		 * Guards m_endpoints.
		 **/
		std::mutex m_mutex;

		/**
		 * Declarations of each attached endpoint, by environment id.
		 **/
		std::map<std::string, Handles> m_endpoints;

		/**
		 * Open the session.
		 * @param p_config The Zenoh configuration
		 * @throw ::zenoh::ZException If the session does not open
		 **/
		explicit Node(::zenoh::Config&& p_config) : m_session(::zenoh::Session::open(std::move(p_config))) {}
	};

	ZenohTransport::CallbackGuard::CallbackGuard(std::atomic<int>& p_counter) : m_counter(p_counter) {
		acquire_from_declarer(&m_counter);
		++m_counter;
	}

	ZenohTransport::ZenohTransport(TransportConfig p_config, ZenohOptions p_options,
								   std::shared_ptr<const EnvelopeCodec> p_codec) :
			m_config(std::move(p_config)),
			m_options(std::move(p_options)),
			m_codec(p_codec ? std::move(p_codec) : std::make_shared<ProtobufCodec>()),
			m_node_id(cam::generate_uuid()) {}

	ZenohTransport::~ZenohTransport() {
		try {
			if (m_open.load()) {
				(void) close(std::chrono::milliseconds(2000));
			}
		} catch (...) {
			// ignored: a destructor does not throw
		}
	}

	// ---------------------------------------------------------------- keys

	std::string ZenohTransport::key_of(const AddressKind p_kind, const std::string& p_target) const {
		return Address{p_kind, m_config.m_namespace, p_target}.to_key();
	}

	std::string ZenohTransport::live_prefix() const {
		return "cam/v1/" + m_config.m_namespace + "/live/node/";
	}

	// ---------------------------------------------------------------- callbacks (Zenoh threads): deposit only, never throw

	void ZenohTransport::on_sample(const std::string& p_key, std::vector<std::uint8_t>&& p_bytes) {
		if (p_bytes.size() > m_config.m_max_envelope_bytes) {
			++m_oversized;
			return;
		}
		const auto l_address = Address::parse(p_key);
		if (!l_address || l_address->m_namespace != m_config.m_namespace || p_bytes.empty()) {
			return;
		}
		switch (l_address->m_kind) {
			case AddressKind::EnvIn:
			case AddressKind::EnvAgent:
			case AddressKind::EnvQuery:
				m_registry.with(l_address->m_target,
								[&](Endpoint& p_target) { p_target.deliver(*l_address, std::move(p_bytes)); });
				break;
			case AddressKind::EnvPresence:
				if (const auto l_decoded = m_codec->decode(p_bytes, m_config.m_max_envelope_bytes); l_decoded) {
					m_presence.remember(*l_address, l_decoded.value());
				}
				[[fallthrough]];
			default:
				m_registry.for_each(nullptr, [&](Endpoint& p_endpoint) {
					std::vector<std::uint8_t> l_copy = p_bytes;
					p_endpoint.deliver(*l_address, std::move(l_copy));
				});
				break;
		}
	}

	void ZenohTransport::deliver_presence(const std::string& p_environment_id, Envelope&& p_envelope) {
		const Address l_address{AddressKind::EnvPresence, m_config.m_namespace, p_environment_id};
		m_registry.for_each(nullptr, [&](Endpoint& p_endpoint) {
			Envelope l_copy = p_envelope;
			p_endpoint.deliver(l_address, std::move(l_copy));
		});
	}

	void ZenohTransport::on_liveliness(const std::string& p_key, const bool p_alive) {
		// cam/v1/<ns>/live/node/<node>            : a node
		// cam/v1/<ns>/live/node/<node>/env/<env>  : an environment of that node
		const std::string l_prefix = live_prefix();
		if (p_key.rfind(l_prefix, 0) != 0) {
			return;
		}
		const std::string l_rest = p_key.substr(l_prefix.size());
		const std::size_t l_slash = l_rest.find('/');
		const std::string l_node = l_rest.substr(0, l_slash);
		std::string l_environment;
		if (l_slash != std::string::npos) {
			const std::string l_tail = l_rest.substr(l_slash + 1);
			if (l_tail.rfind("env/", 0) != 0) {
				return;
			}
			l_environment = l_tail.substr(4);
		}
		if (l_node == m_node_id || !is_valid_identifier(l_node) ||
			(!l_environment.empty() && !is_valid_identifier(l_environment))) {
			return;
		}
		if (p_alive) {
			if (!l_environment.empty() && !m_registry.is_local(l_environment)) {
				request_presence(l_environment);
			}
			return;
		}
		// Gone: an offline presence for the environment, or for the node (environment id = node id).
		Envelope l_envelope;
		l_envelope.m_kind = EnvelopeKind::Presence;
		l_envelope.m_sender_environment = l_environment.empty() ? l_node : l_environment;
		l_envelope.m_epoch = 0;  // synthesized here: never a real sender's epoch
		l_envelope.m_stream_kind = StreamKind::Presence;
		l_envelope.m_stream_target = l_envelope.m_sender_environment;
		l_envelope.m_sequence = now_ms();
		Presence l_presence;
		l_presence.m_node_id = l_node;
		l_presence.m_environment_id = l_environment.empty() ? l_node : l_environment;
		l_presence.m_namespace = m_config.m_namespace;
		l_presence.m_online = false;
		l_presence.m_timestamp_ms = now_ms();
		l_envelope.m_payload = std::move(l_presence);
		m_presence.forget(l_envelope.m_sender_environment);
		deliver_presence(l_envelope.m_sender_environment, std::move(l_envelope));
	}

	void ZenohTransport::on_presence_reply(const std::string& p_environment_id, std::vector<std::uint8_t>&& p_bytes) {
		if (p_bytes.empty() || p_bytes.size() > m_config.m_max_envelope_bytes) {
			return;
		}
		const Address l_address{AddressKind::EnvPresence, m_config.m_namespace, p_environment_id};
		const auto l_decoded = m_codec->decode(p_bytes, m_config.m_max_envelope_bytes);
		if (!l_decoded) {
			return;
		}
		m_presence.remember(l_address, l_decoded.value());
		m_registry.for_each(nullptr, [&](Endpoint& p_endpoint) {
			std::vector<std::uint8_t> l_copy = p_bytes;
			p_endpoint.deliver(l_address, std::move(l_copy));
		});
	}

	void ZenohTransport::request_presence(const std::string& p_environment_id) {
		// Asked from a liveliness callback: the query itself runs on the worker.
		m_worker.post([this, l_environment = std::string(p_environment_id)] {
			if (!m_open.load() || !m_node) {
				return;
			}
			try {
				::zenoh::Session::GetOptions l_options;
				l_options.timeout_ms = 2000;
				l_options.target = Z_QUERY_TARGET_BEST_MATCHING;
				m_node->m_session.get(
					::zenoh::KeyExpr(key_of(AddressKind::EnvQuery, l_environment)), "what=presence",
					[this, l_environment = std::string(l_environment)](const ::zenoh::Reply& p_reply) {
						CallbackGuard l_guard(m_callbacks);
						try {
							if (p_reply.is_ok()) {
								on_presence_reply(l_environment, to_vector(p_reply.get_ok().get_payload()));
							}
						} catch (...) {
							// ignored: no exception crosses the C code that calls this
						}
					},
					acquire_from_callbacks(&m_callbacks), std::move(l_options));
				release_to_callbacks(&m_callbacks);
			} catch (const ::zenoh::ZException&) {
				// ignored: the peer vanished between its token and our question: its token DELETE will follow.
			}
		});
	}

	// ---------------------------------------------------------------- Transport

	void ZenohTransport::declare() {
		// Shared keys of the namespace: the explicit network scope and the presence of every environment.
		for (const std::string& l_key:
			 {key_of(AddressKind::AllIn), "cam/v1/" + m_config.m_namespace + "/env/*/presence"}) {
			m_node->m_shared.push_back(m_node->m_session.declare_subscriber(
				::zenoh::KeyExpr(l_key),
				[this](const ::zenoh::Sample& p_sample) {
					CallbackGuard l_guard(m_callbacks);
					try {
						on_sample(std::string(p_sample.get_keyexpr().as_string_view()),
								  to_vector(p_sample.get_payload()));
					} catch (...) {
						// ignored: no exception crosses the C code that calls this
					}
				},
				acquire_from_callbacks(&m_callbacks), remote_only()));
		}
		// Liveliness of the other nodes and environments, history included for the newcomer we are.
		m_node->m_liveliness.emplace(m_node->m_session.liveliness_declare_subscriber(
			::zenoh::KeyExpr(live_prefix() + "**"),
			[this](const ::zenoh::Sample& p_sample) {
				CallbackGuard l_guard(m_callbacks);
				try {
					on_liveliness(std::string(p_sample.get_keyexpr().as_string_view()),
								  p_sample.get_kind() == Z_SAMPLE_KIND_PUT);
				} catch (...) {
					// ignored: no exception crosses the C code that calls this
				}
			},
			acquire_from_callbacks(&m_callbacks), with_history()));
		m_node->m_node_token.emplace(
			m_node->m_session.liveliness_declare_token(::zenoh::KeyExpr(live_prefix() + m_node_id)));
		release_to_callbacks(&m_callbacks);
	}

	bool ZenohTransport::reach_a_peer() {
		const auto l_deadline = std::chrono::steady_clock::now() + m_config.m_connect_timeout;
		while (m_node->m_session.get_peers_z_id().empty() && m_node->m_session.get_routers_z_id().empty()) {
			if (std::chrono::steady_clock::now() >= l_deadline) {
				return false;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		// Let the declarations (subscribers, tokens) cross the new link before the first publication.
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
		return true;
	}

	void ZenohTransport::abandon() {
		try {
			if (m_node) {
				m_node->m_session.close();
			}
		} catch (const ::zenoh::ZException&) {
			// ignored: the opening already failed, and tells why
		}
		wait_callbacks();
		m_node.reset();
		m_worker.stop();  // drops the requests of the failed session
	}

	Result<void> ZenohTransport::open() {
		if (m_open.load()) {
			return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "zenoh transport already open");
		}
		if (const std::string l_error = configuration_error(m_config, m_options); !l_error.empty()) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, l_error);
		}
		if (m_options.m_listen.empty() && m_options.m_mode == "peer") {
			m_options.m_listen.push_back(default_listen(m_options, scheme_of(m_config)));
		}
		bool l_reached = true;
		try {
			::zenoh::Config l_config = session_config(m_config, m_options);
			release_to_callbacks(&m_callbacks);
			m_node = std::make_unique<Node>(std::move(l_config));
			declare();
			// With explicit peers to reach, wait for the first link (bounded): a publication made before
			// the peers know our subscriptions would be lost, and an unreachable peer is an error, as a
			// broker would be.
			l_reached = m_options.m_connect.empty() || reach_a_peer();
		} catch (const ::zenoh::ZException& p_exception) {
			abandon();
			return transport_failure(std::string("zenoh session failed: ") + p_exception.what(), p_exception.e);
		} catch (...) {
			abandon();
			throw;
		}
		if (!l_reached) {
			abandon();
			return make_error(ErrorCategory::Transport, ErrorCode::Timeout,
							  "no zenoh peer reached at " + json_array(m_options.m_connect) +
								  (detail::has_certificates(m_config)
									   ? ", or it refused the certificate, or its own is refused"
									   : ""));
		}
		// Open before the worker starts: the presence requests posted by the liveliness history above run now, and
		// must not find the transport closed
		m_open.store(true);
		m_worker.start();
		return {};
	}

	Result<void> ZenohTransport::close(const std::chrono::milliseconds) {
		if (!m_open.load()) {
			return make_error(ErrorCategory::State, ErrorCode::NotConnected, "zenoh transport not open");
		}
		m_open.store(false);
		m_worker.stop();
		Result<void> l_result;
		try {
			{
				const std::lock_guard<std::mutex> l_lock(m_node->m_mutex);
				m_node->m_endpoints.clear();  // undeclares: tokens go, peers see the environments leave
			}
			m_node->m_node_token.reset();
			m_node->m_liveliness.reset();
			m_node->m_shared.clear();
			m_node->m_session.close();
		} catch (const ::zenoh::ZException& p_exception) {
			l_result = transport_failure(std::string("zenoh close failed: ") + p_exception.what(), p_exception.e);
		}
		wait_callbacks();
		m_node.reset();
		m_worker.stop();  // drops the requests posted by the callbacks of the closing session
		return l_result;
	}

	void ZenohTransport::wait_callbacks() {
		// Undeclaring and closing do not wait for a callback already running on a Zenoh thread: give it
		// (bounded) time to leave before anything it may touch is destroyed.
		const auto l_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		while (m_callbacks.load() > 0 && std::chrono::steady_clock::now() < l_deadline) {
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}

	Result<void> ZenohTransport::attach(Endpoint& p_endpoint) {
		if (!m_open.load()) {
			return make_error(ErrorCategory::State, ErrorCode::NotConnected, "zenoh transport not open");
		}
		if (!m_registry.add(p_endpoint)) {
			return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "endpoint already attached");
		}
		const std::string l_environment = p_endpoint.environment_id();
		try {
			Node::Handles l_handles;
			for (const AddressKind l_kind: {AddressKind::EnvIn, AddressKind::EnvAgent}) {
				l_handles.m_subscribers.push_back(m_node->m_session.declare_subscriber(
					::zenoh::KeyExpr(key_of(l_kind, l_environment)),
					[this](const ::zenoh::Sample& p_sample) {
						CallbackGuard l_guard(m_callbacks);
						try {
							on_sample(std::string(p_sample.get_keyexpr().as_string_view()),
									  to_vector(p_sample.get_payload()));
						} catch (...) {
							// ignored: no exception crosses the C code that calls this
						}
					},
					acquire_from_callbacks(&m_callbacks), remote_only()));
			}
			// The queryable serves the current presence of this environment to the newcomers.
			l_handles.m_queryable.emplace(m_node->m_session.declare_queryable(
				::zenoh::KeyExpr(key_of(AddressKind::EnvQuery, l_environment)),
				[this, l_environment = std::string(l_environment)](const ::zenoh::Query& p_query) {
					CallbackGuard l_guard(m_callbacks);
					try {
						if (p_query.get_parameters().find("what=presence") == std::string_view::npos) {
							return;
						}
						const auto l_entry = m_presence.find(l_environment);
						if (!l_entry) {
							return;
						}
						// On the key of the query: a query accepts only the replies whose key intersects its own
						if (auto l_encoded = m_codec->encode(*l_entry); l_encoded) {
							p_query.reply(p_query.get_keyexpr(), ::zenoh::Bytes(std::move(l_encoded.value())));
						}
					} catch (...) {
						// ignored: no exception crosses the C code that calls this
					}
				},
				acquire_from_callbacks(&m_callbacks), complete_to_remote()));
			l_handles.m_token.emplace(m_node->m_session.liveliness_declare_token(
				::zenoh::KeyExpr(live_prefix() + m_node_id + "/env/" + l_environment)));
			release_to_callbacks(&m_callbacks);
			const std::lock_guard<std::mutex> l_lock(m_node->m_mutex);
			m_node->m_endpoints.emplace(l_environment, std::move(l_handles));
		} catch (const ::zenoh::ZException& p_exception) {
			m_registry.remove(p_endpoint);
			return transport_failure(std::string("zenoh declarations failed: ") + p_exception.what(), p_exception.e);
		}
		m_presence.replay(p_endpoint);
		p_endpoint.push_event(TransportEvent::Connected);
		return {};
	}

	Result<void> ZenohTransport::detach(Endpoint& p_endpoint) {
		if (!m_registry.remove(p_endpoint)) {
			return make_error(ErrorCategory::State, ErrorCode::NotAttached, "endpoint not attached");
		}
		m_presence.forget(p_endpoint.environment_id());
		if (m_node) {
			const std::lock_guard<std::mutex> l_lock(m_node->m_mutex);
			m_node->m_endpoints.erase(p_endpoint.environment_id());  // the token goes: peers see the environment leave
		}
		return {};
	}

	Result<void> ZenohTransport::publish_bytes(const std::string& p_key, std::vector<std::uint8_t>&& p_bytes) {
		try {
			m_node->m_session.put(::zenoh::KeyExpr(p_key), ::zenoh::Bytes(std::move(p_bytes)), put_options());
		} catch (const ::zenoh::ZException& p_exception) {
			return transport_failure(std::string("zenoh put failed: ") + p_exception.what(), p_exception.e);
		}
		return {};
	}

	Result<void> ZenohTransport::publish(const Endpoint& p_sender, const Address& p_address,
										 const Envelope& p_envelope) {
		if (!m_open.load()) {
			return make_error(ErrorCategory::State, ErrorCode::NotConnected, "zenoh transport not open");
		}
		if (p_address.m_namespace != m_config.m_namespace) {
			return make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget,
							  "address outside the transport namespace");
		}
		m_presence.remember(p_address, p_envelope);
		const auto l_delivery = m_registry.deliver_locally(&p_sender, p_address, p_envelope);
		if (!l_delivery.m_needs_network || p_address.m_kind == AddressKind::NodePresence) {
			return {};  // the node presence is a liveliness token here
		}
		auto l_bytes = m_codec->encode(p_envelope);
		if (!l_bytes) {
			return l_bytes.error();
		}
		if (l_bytes.value().size() > m_config.m_max_envelope_bytes) {
			return make_error(ErrorCategory::Validation, ErrorCode::TooLarge,
							  "envelope larger than the configured maximum");
		}
		return publish_bytes(p_address.to_key(), std::move(l_bytes.value()));
	}

	Capabilities ZenohTransport::capabilities() const {
		Capabilities l_capabilities;
		l_capabilities.m_pubsub = true;
		l_capabilities.m_request_reply = true;
		l_capabilities.m_liveliness = true;
		l_capabilities.m_retained_presence = false;
		l_capabilities.m_ordered_per_sender = true;
		l_capabilities.m_at_least_once = true;
		l_capabilities.m_thread_safe_publish = true;
		return l_capabilities;
	}

	std::string ZenohTransport::session_id() const {
		if (!m_open.load() || !m_node) {
			return {};
		}
		return m_node->m_session.get_zid().to_string();
	}

	namespace {

		// Values separated by ',', as the facade reads them (the endpoints of listen= and connect=)
		std::vector<std::string> split_list(const std::string& p_text) {
			std::vector<std::string> l_values;
			std::size_t l_start = 0;
			while (l_start <= p_text.size()) {
				const std::size_t l_comma = p_text.find(',', l_start);
				const std::string l_value =
					p_text.substr(l_start, l_comma == std::string::npos ? std::string::npos : l_comma - l_start);
				if (!l_value.empty()) {
					l_values.push_back(l_value);
				}
				if (l_comma == std::string::npos) {
					break;
				}
				l_start = l_comma + 1;
			}
			return l_values;
		}

	}  // namespace

	void zenoh::enable() {
		register_scheme(
			"zenoh",
			[](ParsedUrl& p_url, std::shared_ptr<const EnvelopeCodec> p_codec) -> Result<std::shared_ptr<Transport>> {
				ZenohOptions l_options;
				if (!p_url.m_config.m_endpoint.empty()) {
					l_options.m_connect.push_back(p_url.m_config.m_endpoint);
				}
				for (const auto& [l_key, l_value]: p_url.m_options) {
					if (l_key == "mode") {
						l_options.m_mode = l_value;
					} else if (l_key == "scouting") {
						l_options.m_multicast_scouting = true;
					} else if (l_key == "listen") {
						for (auto& l_endpoint: split_list(l_value)) {
							l_options.m_listen.push_back(std::move(l_endpoint));
						}
					} else if (l_key == "connect") {
						for (auto& l_endpoint: split_list(l_value)) {
							l_options.m_connect.push_back(std::move(l_endpoint));
						}
					}
				}
				return std::shared_ptr<Transport>(std::make_shared<ZenohTransport>(
					std::move(p_url.m_config), std::move(l_options), std::move(p_codec)));
			});
	}

}  // namespace cam::transport
