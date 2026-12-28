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

#include <CPPActressMAS/transport/Endpoint.h>

#include <CPPActressMAS/util/Identifier.h>

#include <algorithm>

namespace cam::transport {

	namespace {

		// A list of arrivals longer than that is not kept from one drain to the next
		constexpr std::size_t READING_KEPT = 256;

		// What an envelope adds to a content and its names, at most
		constexpr std::size_t HEADER_BYTES = 512;

		/**
		 * Namespace of a detached endpoint (ns() returns a reference to it).
		 **/
		const std::string& default_namespace() {
			static const std::string s_namespace = "default";
			return s_namespace;
		}

		// A random epoch of an endpoint, never 0
		std::uint32_t random_epoch() {
			const auto l_epoch = static_cast<std::uint32_t>(cam::random_bits());
			return l_epoch == 0 ? 1 : l_epoch;
		}

		// Rank of a kind in the order of sending: transfers first, then presence and directory, then the rest
		int kind_rank(const EnvelopeKind p_kind) {
			switch (p_kind) {
				case EnvelopeKind::AgentOffer:
				case EnvelopeKind::AgentAccept:
				case EnvelopeKind::AgentReject:
				case EnvelopeKind::AgentCommit:
				case EnvelopeKind::AgentAbort:
				case EnvelopeKind::AgentCommitted: return 0;
				case EnvelopeKind::Presence:
				case EnvelopeKind::Directory: return 1;
				default: return 2;
			}
		}

		// A presence on a presence stream: the whole state of its sender
		bool is_state(const Envelope& p_envelope) {
			return p_envelope.m_kind == EnvelopeKind::Presence && p_envelope.m_stream_kind == StreamKind::Presence;
		}

	} // namespace

	Endpoint::Endpoint(std::string p_environment_id, EndpointConfig p_config) :
			m_environment_id(std::move(p_environment_id)),
			m_config(std::move(p_config)),
			m_epoch(random_epoch()) {}

	Endpoint::~Endpoint() {
		try {
			if (m_transport) {
				(void) detach();
			}
		} catch (...) {
			// ignored: a destructor does not throw, and the transport is released with the endpoint
		}
	}

	const std::string& Endpoint::ns() const {
		return m_transport ? m_transport->config().m_namespace : default_namespace();
	}

	Address Endpoint::address(const AddressKind p_kind, const std::string& p_target) const {
		return Address{p_kind, ns(), p_target};
	}

	Envelope Endpoint::make_envelope(const EnvelopeKind p_kind) const {
		Envelope l_envelope;
		l_envelope.m_version_minor = ENVELOPE_VERSION_MINOR;
		l_envelope.m_kind = p_kind;
		l_envelope.m_sender_environment = m_environment_id;
		l_envelope.m_epoch = m_epoch;
		return l_envelope;
	}

	// ---------------------------------------------------------------- attachment

	Result<void> Endpoint::attach(std::shared_ptr<Transport> p_transport) {
		if (m_transport) {
			return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "endpoint already attached");
		}
		if (!p_transport) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "null transport");
		}
		m_transport = std::move(p_transport);
		if (const auto l_result = m_transport->attach(*this); !l_result) {
			m_transport.reset();
			return l_result;
		}
		return {};
	}

	Result<void> Endpoint::detach() {
		if (!m_transport) {
			return make_error(ErrorCategory::State, ErrorCode::NotAttached, "endpoint not attached");
		}
		const auto l_result = m_transport->detach(*this);
		m_transport.reset();
		return l_result;
	}

	// ---------------------------------------------------------------- sending

	Result<void> Endpoint::enqueue(const Address& p_address, Envelope&& p_envelope) {
		const std::lock_guard<std::mutex> l_lock(m_outbox_mutex);
		if (!m_transport) {
			return make_error(ErrorCategory::State, ErrorCode::NotAttached, "endpoint not attached");
		}
		// The receiver refuses it without a word: who sends learns it here, before it takes a number in its stream
		if (p_envelope.m_content.size() + p_envelope.m_sender_name.size() + p_envelope.m_target_name.size() +
				p_envelope.m_conversation_id.size() + HEADER_BYTES >
			m_transport->config().m_max_envelope_bytes) {
			return make_error(ErrorCategory::Validation, ErrorCode::TooLarge,
							  "a content of " + std::to_string(p_envelope.m_content.size()) +
								  " bytes is too large for one message");
		}
		if (m_outbox.size() >= m_config.m_outbox_capacity) {
			++m_counters.m_outbox_overflow;
			return make_error(ErrorCategory::Capacity, ErrorCode::OutboxFull, "outbox full");
		}
		p_envelope.m_sender_environment = m_environment_id;
		p_envelope.m_epoch = m_epoch;
		p_envelope.m_stream_kind = to_stream_kind(p_address.m_kind);
		p_envelope.m_stream_target = p_address.m_kind == AddressKind::AllIn ? std::string() : p_address.m_target;
		p_envelope.m_sequence = ++m_sequences[p_address.to_key()];
		m_outbox.push_back(Outgoing{p_address, std::move(p_envelope)});
		m_has_outgoing = true;
		return {};
	}

	std::uint64_t Endpoint::last_sequence(const Address& p_address) const {
		const std::lock_guard<std::mutex> l_lock(m_outbox_mutex);
		const auto l_it = m_sequences.find(p_address.to_key());
		return l_it == m_sequences.end() ? 0 : l_it->second;
	}

	std::vector<Error> Endpoint::flush_outbox() {
		std::vector<Error> l_errors;
		// Most turns send nothing: no lock and no clock for them
		if (!m_transport || !m_has_outgoing) {
			return l_errors;
		}
		const auto l_deadline = std::chrono::steady_clock::now() + m_config.m_flush_max_time;
		std::size_t l_count = 0;
		while (true) {
			Outgoing l_outgoing;
			{
				const std::lock_guard<std::mutex> l_lock(m_outbox_mutex);
				if (m_outbox.empty()) {
					m_has_outgoing = false;
					break;
				}
				l_outgoing = std::move(m_outbox.front());
				m_outbox.pop_front();
			}
			if (const auto l_result = m_transport->publish(*this, l_outgoing.m_address, l_outgoing.m_envelope);
				!l_result) {
				l_errors.push_back(l_result.error());
				++m_counters.m_lost;
			} else {
				++m_counters.m_sent;
			}
			++l_count;
			if (m_config.m_flush_max_messages != 0 && l_count >= m_config.m_flush_max_messages) {
				break;
			}
			if (std::chrono::steady_clock::now() >= l_deadline) {
				break;
			}
		}
		return l_errors;
	}

	// ---------------------------------------------------------------- receiving

	bool Endpoint::deliver(const Address& p_address, Envelope&& p_envelope) {
		{
			const std::lock_guard<std::mutex> l_lock(m_inbox_mutex);
			if (m_inbox.size() >= m_config.m_inbox_capacity) {
				++m_counters.m_inbox_overflow;
				return false;
			}
			++m_counters.m_received;
			m_inbox.push_back(Incoming{p_address, {}, std::move(p_envelope)});
			m_has_incoming = true;
		}
		if (m_wake) {
			m_wake();
		}
		return true;
	}

	bool Endpoint::deliver(const Address& p_address, std::vector<std::uint8_t>&& p_bytes) {
		{
			const std::lock_guard<std::mutex> l_lock(m_inbox_mutex);
			if (m_inbox.size() >= m_config.m_inbox_capacity) {
				++m_counters.m_inbox_overflow;
				return false;
			}
			++m_counters.m_received;
			m_inbox.push_back(Incoming{p_address, std::move(p_bytes), std::nullopt});
			m_has_incoming = true;
		}
		if (m_wake) {
			m_wake();
		}
		return true;
	}

	void Endpoint::push_event(const TransportEvent p_event) {
		{
			const std::lock_guard<std::mutex> l_lock(m_inbox_mutex);
			m_events.push_back(p_event);
			m_has_incoming = true;
		}
		if (m_wake) {
			m_wake();
		}
	}

	std::vector<TransportEvent> Endpoint::take_events() {
		std::vector<TransportEvent> l_events;
		if (!m_has_incoming) {
			return l_events;
		}
		const std::lock_guard<std::mutex> l_lock(m_inbox_mutex);
		l_events.swap(m_events);
		m_has_incoming = !m_inbox.empty();
		return l_events;
	}

	std::string Endpoint::flow_key(const Envelope& p_envelope) {
		std::string l_key = p_envelope.m_sender_environment;
		l_key += '|';
		l_key += std::to_string(p_envelope.m_epoch);
		l_key += '|';
		l_key += std::to_string(static_cast<int>(p_envelope.m_stream_kind));
		l_key += '|';
		l_key += p_envelope.m_stream_target;
		return l_key;
	}

	void Endpoint::remember(FlowState& p_flow, const std::uint64_t p_sequence) {
		p_flow.m_recent.push_back(p_sequence);
		p_flow.m_recent_set.insert(p_sequence);
		while (p_flow.m_recent.size() > m_config.m_dedup_window) {
			p_flow.m_recent_set.erase(p_flow.m_recent.front());
			p_flow.m_recent.pop_front();
		}
	}

	void Endpoint::release_gap(FlowState& p_flow, std::vector<Envelope>& p_out) {
		// Give up on the missing sequences: count them lost, deliver what waited behind them.
		const std::uint64_t l_first = p_flow.m_pending.begin()->first;
		m_counters.m_lost += l_first - p_flow.m_next_expected;
		m_counters.m_out_of_order += p_flow.m_pending.size();
		p_flow.m_next_expected = l_first;
		deliver_ready(p_flow, p_out);
	}

	void Endpoint::close_gap_at_presence(FlowState& p_flow, std::vector<Envelope>& p_out) {
		if (!p_flow.m_has_gap) {
			return;
		}
		const auto l_presence = std::find_if(p_flow.m_pending.rbegin(), p_flow.m_pending.rend(),
											 [](const auto& p_entry) { return is_state(p_entry.second); });
		if (l_presence == p_flow.m_pending.rend()) {
			return;
		}
		p_flow.m_next_expected = l_presence->first;
		while (p_flow.m_pending.begin()->first < p_flow.m_next_expected) {
			auto l_node = p_flow.m_pending.extract(p_flow.m_pending.begin());
			remember(p_flow, l_node.key());
			p_out.push_back(std::move(l_node.mapped()));
		}
		deliver_ready(p_flow, p_out);
	}

	void Endpoint::deliver_ready(FlowState& p_flow, std::vector<Envelope>& p_out) {
		while (!p_flow.m_pending.empty() && p_flow.m_pending.begin()->first == p_flow.m_next_expected) {
			auto l_node = p_flow.m_pending.extract(p_flow.m_pending.begin());
			remember(p_flow, l_node.key());
			if (is_state(l_node.mapped())) {
				p_flow.m_last_state = l_node.key();
			}
			p_out.push_back(std::move(l_node.mapped()));
			++p_flow.m_next_expected;
		}
		p_flow.m_has_gap = !p_flow.m_pending.empty();
		if (p_flow.m_has_gap && p_flow.m_gap_since_turn == 0) {
			p_flow.m_gap_since_turn = m_turn;
		}
		if (!p_flow.m_has_gap) {
			p_flow.m_gap_since_turn = 0;
		}
	}

	void Endpoint::deliver_flow(FlowState& p_flow, std::vector<Envelope>& p_out) {
		deliver_ready(p_flow, p_out);
		close_gap_at_presence(p_flow, p_out);
		if (p_flow.m_pending.size() > m_config.m_reorder_capacity) {
			release_gap(p_flow, p_out);
		}
	}

	bool Endpoint::read_incoming(Incoming& p_incoming, const EnvelopeCodec* p_codec, const std::size_t p_max_bytes,
								 Envelope& p_envelope) {
		if (p_incoming.m_envelope) {
			p_envelope = std::move(*p_incoming.m_envelope);
			return static_cast<bool>(validate_envelope(p_envelope, p_max_bytes));
		}
		if (!p_codec) {
			return false;
		}
		auto l_decoded = p_codec->decode(p_incoming.m_bytes, p_max_bytes);
		if (!l_decoded) {
			return false;
		}
		p_envelope = std::move(l_decoded.value());
		return true;
	}

	bool Endpoint::wait_in_line(FlowState& p_flow, Envelope&& p_envelope) {
		const std::uint64_t l_sequence = p_envelope.m_sequence;
		const auto [l_it, l_new] = p_flow.m_pending.try_emplace(l_sequence, std::move(p_envelope));
		if (l_new) {
			return true;
		}
		++m_counters.m_duplicates;
		// try_emplace moves nothing when the number is taken. A presence of the number of a directory event took it
		if (!is_state(p_envelope) || is_state(l_it->second)) {
			return false;
		}
		l_it->second = std::move(p_envelope);
		return true;
	}

	void Endpoint::put_in_order(Envelope&& p_envelope, std::vector<Envelope>& p_out) {
		FlowState& l_flow = m_flows[flow_key(p_envelope)];
		const std::uint64_t l_sequence = p_envelope.m_sequence;
		if (!l_flow.m_started) {
			// A flow starts at the lowest sequence seen in its first drain: a batch received in
			// reverse order at the start is still delivered in order.
			(void) wait_in_line(l_flow, std::move(p_envelope));
			return;
		}
		if (l_sequence < l_flow.m_next_expected) {
			// The presence that took the last event delivered, for a newcomer: all its flow says until now
			if (is_state(p_envelope) && l_sequence + 1 == l_flow.m_next_expected && l_sequence != l_flow.m_last_state) {
				l_flow.m_last_state = l_sequence;
				p_out.push_back(std::move(p_envelope));
				return;
			}
			// A presence older than what was delivered is an outdated state: it never replaces the newer one
			if (is_state(p_envelope) || l_flow.m_recent_set.contains(l_sequence)) {
				++m_counters.m_duplicates;
			} else {
				++m_counters.m_out_of_order;
				remember(l_flow, l_sequence);
				p_out.push_back(std::move(p_envelope));
			}
			return;
		}
		// The one expected, as nearly always: nothing waits, nothing to put in line
		if (l_sequence == l_flow.m_next_expected && l_flow.m_pending.empty()) {
			remember(l_flow, l_sequence);
			if (is_state(p_envelope)) {
				l_flow.m_last_state = l_sequence;
			}
			p_out.push_back(std::move(p_envelope));
			++l_flow.m_next_expected;
			return;
		}
		if (wait_in_line(l_flow, std::move(p_envelope))) {
			deliver_flow(l_flow, p_out);
		}
	}

	std::vector<Envelope> Endpoint::drain() {
		++m_turn;
		// Most turns receive nothing: no lock for them
		if (!m_has_incoming && !m_has_gaps) {
			return {};
		}
		{
			const std::lock_guard<std::mutex> l_lock(m_inbox_mutex);
			m_reading.swap(m_inbox);
			m_has_incoming = !m_events.empty();
		}
		std::vector<Envelope> l_ready;
		const std::size_t l_max_bytes = m_transport ? m_transport->config().m_max_envelope_bytes : (1u << 20);
		const auto l_codec = m_transport ? m_transport->codec() : nullptr;

		for (auto& l_item: m_reading) {
			Envelope l_envelope;
			if (!read_incoming(l_item, l_codec.get(), l_max_bytes, l_envelope)) {
				++m_counters.m_rejected;
			} else if (l_envelope.m_sender_environment == m_environment_id) {
				++m_counters.m_echo;
			} else {
				put_in_order(std::move(l_envelope), l_ready);
			}
		}

		if (m_reading.capacity() > READING_KEPT) {
			m_reading = {};
		} else {
			m_reading.clear();
		}

		m_has_gaps = false;
		for (auto& [l_key, l_flow]: m_flows) {
			if (!l_flow.m_started) {
				if (l_flow.m_pending.empty()) {
					continue;
				}
				l_flow.m_started = true;
				l_flow.m_next_expected = l_flow.m_pending.begin()->first;
				deliver_flow(l_flow, l_ready);
			}
			if (l_flow.m_has_gap && m_turn - l_flow.m_gap_since_turn >= m_config.m_reorder_turns) {
				release_gap(l_flow, l_ready);
			}
			m_has_gaps |= l_flow.m_has_gap;
		}

		if (l_ready.size() > 1) {
			std::stable_sort(l_ready.begin(), l_ready.end(), [](const Envelope& p_left, const Envelope& p_right) {
				return kind_rank(p_left.m_kind) < kind_rank(p_right.m_kind);
			});
		}
		m_counters.m_delivered += l_ready.size();
		return l_ready;
	}

	bool Endpoint::has_gap() const {
		return std::any_of(m_flows.begin(), m_flows.end(), [](const auto& p_flow) { return p_flow.second.m_has_gap; });
	}

	bool Endpoint::has_outgoing() const {
		return m_transport && m_has_outgoing;
	}

	// ---------------------------------------------------------------- directory and presence

	std::optional<std::string> Endpoint::locate_agent(const std::string& p_agent_id) const {
		const std::shared_lock<std::shared_mutex> l_lock(m_directory_mutex);
		const auto l_it = m_directory.find(p_agent_id);
		if (l_it == m_directory.end()) {
			return std::nullopt;
		}
		return l_it->second;
	}

	void Endpoint::set_agent_location(const std::string& p_agent_id, const std::string& p_environment_id) {
		const std::unique_lock<std::shared_mutex> l_lock(m_directory_mutex);
		m_directory[p_agent_id] = p_environment_id;
	}

	void Endpoint::remove_agent(const std::string& p_agent_id) {
		const std::unique_lock<std::shared_mutex> l_lock(m_directory_mutex);
		m_directory.erase(p_agent_id);
	}

	void Endpoint::purge_environment(const std::string& p_environment_id) {
		const std::unique_lock<std::shared_mutex> l_lock(m_directory_mutex);
		purge_environment_locked(p_environment_id);
	}

	void Endpoint::purge_environment_locked(const std::string& p_environment_id) {
		for (auto l_it = m_directory.begin(); l_it != m_directory.end();) {
			if (l_it->second == p_environment_id) {
				l_it = m_directory.erase(l_it);
			} else {
				++l_it;
			}
		}
		if (const auto l_env = m_environments.find(p_environment_id); l_env != m_environments.end()) {
			l_env->second.m_online = false;
		}
	}

	std::vector<EnvironmentInfo> Endpoint::purge_node(const std::string& p_node_id) {
		const std::unique_lock<std::shared_mutex> l_lock(m_directory_mutex);
		std::vector<EnvironmentInfo> l_lost;
		for (auto& [l_id, l_info]: m_environments) {
			if (l_info.m_node == p_node_id && l_info.m_online) {
				l_lost.push_back(l_info);
			}
		}
		for (const auto& l_info: l_lost) {
			purge_environment_locked(l_info.m_id);
		}
		return l_lost;
	}

	void Endpoint::update_environment(const Presence& p_presence) {
		const std::unique_lock<std::shared_mutex> l_lock(m_directory_mutex);
		const auto [l_entry, l_new] = m_environments.try_emplace(p_presence.m_environment_id);
		m_is_alone = false;
		EnvironmentInfo& l_info = l_entry->second;
		l_info.m_id = p_presence.m_environment_id;
		if (!p_presence.m_environment_name.empty()) {
			l_info.m_name =
				p_presence.m_environment_name;  // a presence made by a transport (end of liveliness) has none
		}
		if (p_presence.m_online || l_new) {
			l_info.m_kind = p_presence.m_kind;  // nor a kind: the one announced online stays
		}
		l_info.m_node = p_presence.m_node_id;
		l_info.m_online = p_presence.m_online;
		l_info.m_last_seen = std::chrono::steady_clock::now();
		if (p_presence.m_online) {
			// The whole state of its environment: an agent it no longer lists has left. An agent that moved elsewhere
			// is located by the environment it arrived in, and stays there
			const std::string& l_host = p_presence.m_environment_id;
			std::erase_if(m_directory, [&l_host](const auto& p_entry) { return p_entry.second == l_host; });
			for (const auto& [l_agent_id, l_agent_name]: p_presence.m_agents) {
				m_directory[l_agent_id] = p_presence.m_environment_id;
			}
		} else {
			purge_environment_locked(p_presence.m_environment_id);
		}
	}

	std::vector<EnvironmentInfo> Endpoint::environments() const {
		const std::shared_lock<std::shared_mutex> l_lock(m_directory_mutex);
		std::vector<EnvironmentInfo> l_result;
		l_result.reserve(m_environments.size());
		for (const auto& [l_id, l_info]: m_environments) {
			l_result.push_back(l_info);
		}
		return l_result;
	}

	bool Endpoint::knows_environment(const std::string& p_environment_id) const {
		const std::shared_lock<std::shared_mutex> l_lock(m_directory_mutex);
		const auto l_it = m_environments.find(p_environment_id);
		return l_it != m_environments.end() && l_it->second.m_online;
	}

	std::optional<PresenceKind> Endpoint::kind_of(const std::string& p_member_id) const {
		const std::shared_lock<std::shared_mutex> l_lock(m_directory_mutex);
		const auto l_it = m_environments.find(p_member_id);
		if (l_it == m_environments.end() || !l_it->second.m_online) {
			return std::nullopt;
		}
		return l_it->second.m_kind;
	}

	std::optional<std::string> Endpoint::previous_host(const std::string& p_agent_id) const {
		const std::shared_lock<std::shared_mutex> l_lock(m_directory_mutex);
		const auto l_it = m_moved_from.find(p_agent_id);
		if (l_it == m_moved_from.end()) {
			return std::nullopt;
		}
		return l_it->second;
	}

	void Endpoint::set_previous_host(const std::string& p_agent_id, const std::string& p_environment_id) {
		const std::unique_lock<std::shared_mutex> l_lock(m_directory_mutex);
		m_moved_from[p_agent_id] = p_environment_id;
	}

	Statistics Endpoint::statistics() const {
		static_assert(sizeof(Statistics) == 16 * sizeof(std::uint64_t), "a counter is not read below");
		Statistics l_statistics;
		l_statistics.m_sent = m_counters.m_sent.load();
		l_statistics.m_received = m_counters.m_received.load();
		l_statistics.m_delivered = m_counters.m_delivered.load();
		l_statistics.m_duplicates = m_counters.m_duplicates.load();
		l_statistics.m_out_of_order = m_counters.m_out_of_order.load();
		l_statistics.m_lost = m_counters.m_lost.load();
		l_statistics.m_rejected = m_counters.m_rejected.load();
		l_statistics.m_echo = m_counters.m_echo.load();
		l_statistics.m_inbox_overflow = m_counters.m_inbox_overflow.load();
		l_statistics.m_outbox_overflow = m_counters.m_outbox_overflow.load();
		l_statistics.m_forwarded = m_counters.m_forwarded.load();
		l_statistics.m_stale_control = m_counters.m_stale_control.load();
		l_statistics.m_unknown_destination = m_counters.m_unknown_destination.load();
		l_statistics.m_migrations_completed = m_counters.m_migrations_completed.load();
		l_statistics.m_migrations_failed = m_counters.m_migrations_failed.load();
		l_statistics.m_migrations_unconfirmed = m_counters.m_migrations_unconfirmed.load();
		return l_statistics;
	}

	// ---------------------------------------------------------------- registry (Transport.h)

	bool EndpointRegistry::add(Endpoint& p_endpoint) {
		const std::unique_lock<std::shared_mutex> l_lock(m_mutex);
		if (std::find(m_endpoints.begin(), m_endpoints.end(), &p_endpoint) != m_endpoints.end()) {
			return false;
		}
		m_endpoints.push_back(&p_endpoint);
		return true;
	}

	bool EndpointRegistry::remove(Endpoint& p_endpoint) {
		const std::unique_lock<std::shared_mutex> l_lock(m_mutex);  // waits for the deliveries in flight
		const auto l_it = std::find(m_endpoints.begin(), m_endpoints.end(), &p_endpoint);
		if (l_it == m_endpoints.end()) {
			return false;
		}
		m_endpoints.erase(l_it);
		return true;
	}

	Endpoint* EndpointRegistry::find_unlocked(const std::string& p_environment_id) const {
		for (Endpoint* l_endpoint: m_endpoints) {
			if (l_endpoint->environment_id() == p_environment_id) {
				return l_endpoint;
			}
		}
		return nullptr;
	}

	bool EndpointRegistry::is_local(const std::string& p_environment_id) const {
		const std::shared_lock<std::shared_mutex> l_lock(m_mutex);
		return find_unlocked(p_environment_id) != nullptr;
	}

	EndpointRegistry::LocalDelivery EndpointRegistry::deliver_locally(const Endpoint* p_sender,
																	  const Address& p_address,
																	  const Envelope& p_envelope) const {
		LocalDelivery l_delivery;
		const std::shared_lock<std::shared_mutex> l_lock(m_mutex);
		switch (p_address.m_kind) {
			case AddressKind::EnvIn:
			case AddressKind::EnvAgent:
			case AddressKind::EnvQuery: {
				if (Endpoint* l_target = find_unlocked(p_address.m_target); l_target) {
					l_delivery.m_target_is_local = true;
					if (l_target != p_sender) {
						Envelope l_copy = p_envelope;
						l_delivery.m_delivered_locally = l_target->deliver(p_address, std::move(l_copy));
					}
				} else {
					l_delivery.m_needs_network = true;
				}
				break;
			}
			case AddressKind::AllIn:
			case AddressKind::EnvPresence: {
				for (Endpoint* l_endpoint: m_endpoints) {
					if (l_endpoint == p_sender) {
						continue;
					}
					Envelope l_copy = p_envelope;
					if (l_endpoint->deliver(p_address, std::move(l_copy))) {
						l_delivery.m_delivered_locally = true;
					}
				}
				l_delivery.m_needs_network = true;
				break;
			}
			case AddressKind::NodePresence:
			default: l_delivery.m_needs_network = true; break;
		}
		return l_delivery;
	}

} // namespace cam::transport

