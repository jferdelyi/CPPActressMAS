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

#include <CPPActressMAS/transport/loopback/LoopbackTransport.h>

#include <CPPActressMAS/util/Clock.h>
#include <CPPActressMAS/util/Identifier.h>
#include <CPPActressMAS/transport/codec/ProtobufCodec.h>
#include <CPPActressMAS/transport/network/PresenceCache.h>

namespace cam::transport {

	namespace {

		// An envelope of another process: the codec of the namespace first, then the others (a process may use another
		// codec in the same namespace)
		Result<Envelope> decode_any(const EnvelopeCodec& p_codec, const std::vector<std::uint8_t>& p_bytes,
									const std::size_t p_max_bytes) {
			auto l_envelope = p_codec.decode(p_bytes, p_max_bytes);
			if (l_envelope) {
				return l_envelope;
			}
			for (const auto& l_name: codec_names()) {
				if (const auto l_codec = make_codec(l_name); l_codec && l_name != p_codec.name()) {
					if (auto l_other = l_codec->decode(p_bytes, p_max_bytes); l_other) {
						return l_other;
					}
				}
			}
			return l_envelope;
		}

	} // namespace

	LoopbackTransport::LoopbackTransport(TransportConfig p_config, LoopbackOptions p_options,
										 std::shared_ptr<const EnvelopeCodec> p_codec) :
			m_config(std::move(p_config)),
			m_options(std::move(p_options)),
			m_codec(p_codec ? std::move(p_codec) : std::make_shared<ProtobufCodec>()),
			m_node_id(cam::generate_uuid()) {}

	Result<void> LoopbackTransport::open() {
		if (!is_valid_namespace(m_config.m_namespace)) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "invalid namespace");
		}
		if (m_options.m_machine && !m_bus) {
			MachineBus::Handlers l_handlers;
			l_handlers.m_receive = [this](const Address& p_address, std::vector<std::uint8_t>&& p_bytes) {
				receive_from_machine(p_address, std::move(p_bytes));
			};
			l_handlers.m_node_lost = [this](const std::string& p_node) { node_lost(p_node); };
			l_handlers.m_snapshot = [this] {
				// The new process learns the environments of this one
				std::vector<std::pair<Address, std::vector<std::uint8_t>>> l_snapshot;
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				for (const auto& [l_environment, l_presence]: m_retained_presence.all()) {
					if (auto l_bytes = m_codec->encode(l_presence); l_bytes) {
						l_snapshot.emplace_back(Address{AddressKind::EnvPresence, m_config.m_namespace, l_environment},
												std::move(l_bytes.value()));
					}
				}
				return l_snapshot;
			};
			// The one of the environments that just ended, when nobody came since
			if (auto l_kept = MachineBus::take_parked(m_config.m_namespace, m_node_id, m_config.m_active_read,
													  m_config.m_max_envelope_bytes, l_handlers)) {
				m_bus = std::move(l_kept);
				m_machine_error.reset();
				m_open = true;
				return {};
			}
			auto l_bus = std::make_unique<MachineBus>(m_config.m_namespace, m_node_id, m_config.m_active_read,
													  m_config.m_max_envelope_bytes, std::move(l_handlers));
			// A machine that cannot be joined (folder unusable, path too long) leaves the process scope working
			if (const auto l_result = l_bus->open(); l_result) {
				m_bus = std::move(l_bus);
				m_machine_error.reset();
			} else {
				m_machine_error = l_result.error();
			}
		}
		m_open = true;
		return {};
	}

	LoopbackTransport::~LoopbackTransport() {
		try {
			leave_machine();
		} catch (...) {
			// ignored: a destructor does not throw, and the bus closes with its owner
		}
	}

	void LoopbackTransport::leave_machine() {
		if (m_bus && !MachineBus::park(m_bus)) {
			m_bus.reset();
		}
	}

	Result<void> LoopbackTransport::close(const std::chrono::milliseconds) {
		m_open = false;
		leave_machine();
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		m_remote_presence.clear();
		return {};
	}

	void LoopbackTransport::receive_from_machine(const Address& p_address, std::vector<std::uint8_t>&& p_bytes) {
		auto l_decoded = decode_any(*m_codec, p_bytes, m_config.m_max_envelope_bytes);
		if (!l_decoded) {
			return;
		}
		Envelope& l_envelope = l_decoded.value();
		switch (p_address.m_kind) {
			case AddressKind::EnvIn:
			case AddressKind::EnvAgent:
			case AddressKind::EnvQuery:
				m_registry.with(p_address.m_target,
								[&](Endpoint& p_target) { p_target.deliver(p_address, std::move(l_envelope)); });
				break;
			case AddressKind::EnvPresence:
				// Retained for the endpoints that attach later, with the directory events since
				{
					const std::lock_guard<std::mutex> l_lock(m_mutex);
					if (std::holds_alternative<Presence>(l_envelope.m_payload)) {
						m_remote_presence.keep(p_address.m_target, l_envelope);
					} else {
						m_retained_presence.fold(l_envelope);
						m_remote_presence.fold(l_envelope);
					}
				}
				[[fallthrough]];
			case AddressKind::AllIn:
				m_registry.for_each(nullptr, [&](Endpoint& p_endpoint) {
					Envelope l_copy = l_envelope;
					p_endpoint.deliver(p_address, std::move(l_copy));
				});
				break;
			case AddressKind::NodePresence:
			default: break;
		}
	}

	void LoopbackTransport::node_lost(const std::string& p_node) {
		{
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			m_remote_presence.forget_node(p_node);
		}
		// The presence of a node going offline (environment id = node id): every environment it hosted goes offline
		Envelope l_envelope;
		l_envelope.m_kind = EnvelopeKind::Presence;
		l_envelope.m_sender_environment = p_node;
		l_envelope.m_epoch = 0;  // made here: never the epoch of a real sender
		l_envelope.m_stream_kind = StreamKind::Presence;
		l_envelope.m_stream_target = p_node;
		l_envelope.m_sequence = now_ms();
		Presence l_presence;
		l_presence.m_node_id = p_node;
		l_presence.m_environment_id = p_node;
		l_presence.m_namespace = m_config.m_namespace;
		l_presence.m_online = false;
		l_presence.m_timestamp_ms = now_ms();
		l_envelope.m_payload = std::move(l_presence);
		const Address l_address{AddressKind::EnvPresence, m_config.m_namespace, p_node};
		m_registry.for_each(nullptr, [&](Endpoint& p_endpoint) {
			Envelope l_copy = l_envelope;
			p_endpoint.deliver(l_address, std::move(l_copy));
		});
	}

	std::optional<Error> LoopbackTransport::machine_error() const {
		return m_machine_error;
	}

	std::vector<std::string> LoopbackTransport::machine_nodes() const {
		return m_bus ? m_bus->linked_nodes() : std::vector<std::string>{};
	}

	Result<void> LoopbackTransport::attach(Endpoint& p_endpoint) {
		if (!m_open) {
			return make_error(ErrorCategory::State, ErrorCode::NotConnected, "loopback transport not open");
		}
		if (!m_registry.add(p_endpoint)) {
			return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "endpoint already attached");
		}
		// Retained presence: the newcomer learns the environments already here, in this process and in the others
		std::vector<std::pair<Address, Envelope>> l_retained;
		{
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			for (const auto& l_presences: {&m_retained_presence, &m_remote_presence}) {
				for (auto& [l_environment, l_presence]: l_presences->all()) {
					l_retained.emplace_back(Address{AddressKind::EnvPresence, m_config.m_namespace, l_environment},
											std::move(l_presence));
				}
			}
		}
		for (auto& [l_address, l_presence]: l_retained) {
			if (l_presence.m_sender_environment != p_endpoint.environment_id()) {
				p_endpoint.deliver(l_address, std::move(l_presence));
			}
		}
		return {};
	}

	Result<void> LoopbackTransport::detach(Endpoint& p_endpoint) {
		if (!m_registry.remove(p_endpoint)) {
			return make_error(ErrorCategory::State, ErrorCode::NotAttached, "endpoint not attached");
		}
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		m_retained_presence.forget(p_endpoint.environment_id());
		return {};
	}

	void LoopbackTransport::distribute(const Endpoint* p_sender, const Address& p_address, const Envelope& p_envelope) {
		// The other processes of the machine: what may be there (a broadcast, a presence, an environment not in this
		// process), encoded once, and only for someone: a process that comes later is given what is retained
		if (m_bus && m_bus->has_links()) {
			const bool l_leaves =
				p_address.m_kind == AddressKind::AllIn || p_address.m_kind == AddressKind::EnvPresence ||
				((p_address.m_kind == AddressKind::EnvIn || p_address.m_kind == AddressKind::EnvAgent ||
				  p_address.m_kind == AddressKind::EnvQuery) &&
				 !m_registry.is_local(p_address.m_target));
			if (l_leaves) {
				if (const auto l_bytes = m_codec->encode(p_envelope); l_bytes) {
					m_bus->publish(p_address, l_bytes.value());
				}
			}
		}
		if (!m_options.m_serialize) {
			m_registry.deliver_locally(p_sender, p_address, p_envelope);
			return;
		}
		const auto l_bytes = m_codec->encode(p_envelope);
		if (!l_bytes) {
			return;
		}
		switch (p_address.m_kind) {
			case AddressKind::EnvIn:
			case AddressKind::EnvAgent:
			case AddressKind::EnvQuery:
				m_registry.with(p_address.m_target, [&](Endpoint& p_target) {
					if (&p_target != p_sender) {
						std::vector<std::uint8_t> l_copy = l_bytes.value();
						p_target.deliver(p_address, std::move(l_copy));
					}
				});
				break;
			case AddressKind::AllIn:
			case AddressKind::EnvPresence:
				m_registry.for_each(p_sender, [&](Endpoint& p_endpoint) {
					std::vector<std::uint8_t> l_copy = l_bytes.value();
					p_endpoint.deliver(p_address, std::move(l_copy));
				});
				break;
			case AddressKind::NodePresence:
			default: break;
		}
	}

	Result<void> LoopbackTransport::publish(const Endpoint& p_sender, const Address& p_address,
											const Envelope& p_envelope) {
		if (!m_open) {
			return make_error(ErrorCategory::State, ErrorCode::NotConnected, "loopback transport not open");
		}
		if (p_address.m_namespace != m_config.m_namespace) {
			return make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget,
							  "address outside the transport namespace");
		}
		if (m_options.m_rewrite) {
			Envelope l_rewritten = p_envelope;
			m_options.m_rewrite(l_rewritten);
			return publish_as_is(p_sender, p_address, l_rewritten);
		}
		return publish_as_is(p_sender, p_address, p_envelope);
	}

	void LoopbackTransport::retain(const Address& p_address, const Envelope& p_envelope) {
		if (p_address.m_kind != AddressKind::EnvPresence) {
			return;
		}
		if (p_envelope.m_kind != EnvelopeKind::Presence) {
			// A newcomer is given the agents and the number of the directory events since
			m_retained_presence.fold(p_envelope);
			m_remote_presence.fold(p_envelope);
			return;
		}
		if (std::holds_alternative<Presence>(p_envelope.m_payload)) {
			m_retained_presence.keep(p_address.m_target, p_envelope);
		}
	}

	bool LoopbackTransport::drops(const Envelope& p_envelope) {
		const bool l_dropped = (m_options.m_drop_if && m_options.m_drop_if(p_envelope)) ||
							   (m_options.m_drop_every_n != 0 && m_published % m_options.m_drop_every_n == 0);
		if (l_dropped) {
			++m_dropped;
		}
		return l_dropped;
	}

	std::vector<std::pair<Address, Envelope>> LoopbackTransport::to_deliver(const Address& p_address,
																			const Envelope& p_envelope) {
		std::vector<std::pair<Address, Envelope>> l_to_deliver;
		const std::size_t l_copies =
			(m_options.m_duplicate_every_n != 0 && m_published % m_options.m_duplicate_every_n == 0) ? 2 : 1;
		auto& l_target = m_options.m_reorder_window != 0 ? m_reorder_buffer : l_to_deliver;
		for (std::size_t i = 0; i < l_copies; i++) {
			l_target.emplace_back(p_address, p_envelope);
		}
		if (m_options.m_reorder_window != 0 && m_reorder_buffer.size() >= m_options.m_reorder_window) {
			for (auto l_it = m_reorder_buffer.rbegin(); l_it != m_reorder_buffer.rend(); ++l_it) {
				l_to_deliver.push_back(std::move(*l_it));
			}
			m_reorder_buffer.clear();
		}
		return l_to_deliver;
	}

	Result<void> LoopbackTransport::publish_as_is(const Endpoint& p_sender, const Address& p_address,
												  const Envelope& p_envelope) {
		// Without a fault to simulate, what is published is given as it is: a presence lists every agent
		const bool l_copies = m_options.m_duplicate_every_n != 0 || m_options.m_reorder_window != 0;
		std::vector<std::pair<Address, Envelope>> l_to_deliver;
		{
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			++m_published;
			retain(p_address, p_envelope);
			if (drops(p_envelope)) {
				return {};
			}
			if (m_options.m_hold_if && m_options.m_hold_if(p_envelope)) {
				m_held.emplace_back(p_address, p_envelope);
				return {};
			}
			if (l_copies) {
				l_to_deliver = to_deliver(p_address, p_envelope);
			}
		}
		if (!l_copies) {
			distribute(&p_sender, p_address, p_envelope);
			return {};
		}
		for (const auto& [l_address, l_envelope]: l_to_deliver) {
			distribute(&p_sender, l_address, l_envelope);
		}
		return {};
	}

	std::size_t LoopbackTransport::release_held() {
		std::vector<std::pair<Address, Envelope>> l_held;
		{
			const std::lock_guard<std::mutex> l_lock(m_mutex);
			l_held.swap(m_held);
		}
		for (const auto& [l_address, l_envelope]: l_held) {
			distribute(nullptr, l_address, l_envelope);
		}
		return l_held.size();
	}

	Capabilities LoopbackTransport::capabilities() const {
		Capabilities l_capabilities;
		l_capabilities.m_pubsub = true;
		l_capabilities.m_request_reply = false;
		l_capabilities.m_liveliness = m_options.m_machine;
		l_capabilities.m_retained_presence = true;
		l_capabilities.m_ordered_per_sender = m_options.m_reorder_window == 0;
		l_capabilities.m_at_least_once = m_options.m_drop_every_n == 0 && !m_options.m_drop_if;
		l_capabilities.m_thread_safe_publish = true;
		l_capabilities.m_machine_only = true;
		return l_capabilities;
	}

	std::size_t LoopbackTransport::published() const {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		return m_published;
	}

	std::size_t LoopbackTransport::dropped() const {
		const std::lock_guard<std::mutex> l_lock(m_mutex);
		return m_dropped;
	}

} // namespace cam::transport
