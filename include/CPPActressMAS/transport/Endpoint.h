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

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <CPPActressMAS/transport/Transport.h>

/**
 * CPPActressMAS transport layer.
 **/
namespace cam::transport {

	/**
	 * What a transport deposits in an endpoint: an address and either decoded envelope (in-memory
	 * loopback) or bytes to decode at the turn boundary.
	 **/
	struct Incoming {
		/**
		 * Key it arrived on.
		 **/
		Address m_address;

		/**
		 * Encoded envelope, decoded at the turn boundary (empty when m_envelope is set).
		 **/
		std::vector<std::uint8_t> m_bytes;

		/**
		 * Envelope already decoded (in-memory delivery).
		 **/
		std::optional<Envelope> m_envelope;
	};

	/**
	 * The side of an environment on a transport: bounded inbox filled by transport threads and drained
	 * at the turn boundary by the simulation thread; bounded outbox filled by agents and flushed at the
	 * end of the turn; sequences per stream; deduplication and bounded reordering per (sender, epoch,
	 * stream); directory of remote agents; presence table; counters. No network header here.
	 * @machinery
	 **/
	class Endpoint final {
	private:
		/**
		 * Reception state of one stream.
		 **/
		struct FlowState {
			/**
			 * True once the first sequence of the flow is known.
			 **/
			bool m_started = false;

			/**
			 * Next sequence to deliver.
			 **/
			std::uint64_t m_next_expected = 0;

			/**
			 * Last sequences delivered, oldest first (m_dedup_window of them).
			 **/
			std::deque<std::uint64_t> m_recent;

			/**
			 * The same sequences, for the search of a duplicate.
			 **/
			std::unordered_set<std::uint64_t> m_recent_set;

			/**
			 * Envelopes held behind a missing sequence, by sequence.
			 **/
			std::map<std::uint64_t, Envelope> m_pending;

			/**
			 * Sequence of the last presence delivered (0: none).
			 **/
			std::uint64_t m_last_state = 0;

			/**
			 * Turn when the current gap appeared (0: none).
			 **/
			std::uint64_t m_gap_since_turn = 0;

			/**
			 * True while a sequence is missing.
			 **/
			bool m_has_gap = false;
		};

		/**
		 * Envelope waiting in the outbox for its publication.
		 **/
		struct Outgoing {
			/**
			 * Destination.
			 **/
			Address m_address;

			/**
			 * The envelope, stamped with its stream and sequence.
			 **/
			Envelope m_envelope;
		};

		/**
		 * Id of the environment of this endpoint.
		 **/
		std::string m_environment_id;

		/**
		 * Configuration.
		 **/
		EndpointConfig m_config;

		/**
		 * Random epoch of this endpoint: the sequences of a restarted environment do not mix with the old ones.
		 **/
		std::uint32_t m_epoch;

		/**
		 * Transport it is attached to, null when detached.
		 **/
		std::shared_ptr<Transport> m_transport;

		/**
		 * Guards m_inbox and m_events.
		 **/
		mutable std::mutex m_inbox_mutex;

		/**
		 * Arrivals since the last drain.
		 **/
		std::vector<Incoming> m_inbox;

		/**
		 * The arrivals that drain() reads (its thread only): it changes place with m_inbox, so that a turn makes no list.
		 **/
		std::vector<Incoming> m_reading;

		/**
		 * Connection events since the last take_events().
		 **/
		std::vector<TransportEvent> m_events;

		/**
		 * True while m_inbox or m_events holds something: a turn boundary with nothing to read takes no lock.
		 **/
		std::atomic<bool> m_has_incoming{false};

		/**
		 * Called after each deposit (set_wake), outside the lock of the inbox.
		 **/
		std::function<void()> m_wake;

		/**
		 * Guards m_outbox and m_sequences.
		 **/
		mutable std::mutex m_outbox_mutex;

		/**
		 * Envelopes waiting for the next flush.
		 **/
		std::deque<Outgoing> m_outbox;

		/**
		 * True while m_outbox holds something: a turn that sends nothing takes no lock.
		 **/
		std::atomic<bool> m_has_outgoing{false};

		/**
		 * Last sequence sent, by destination key.
		 **/
		std::unordered_map<std::string, std::uint64_t> m_sequences;

		/**
		 * Reception state, by (sender, epoch, stream).
		 **/
		std::unordered_map<std::string, FlowState> m_flows;

		/**
		 * True while a flow misses a sequence: a drain without arrival has it to wait for.
		 **/
		bool m_has_gaps = false;

		/**
		 * Guards m_directory, m_moved_from and m_environments: written at the turn boundary, read as well by the sends of
		 * other threads (a service, a request from outside the agents).
		 **/
		mutable std::shared_mutex m_directory_mutex;

		/**
		 * Environment of each known remote agent, by agent id.
		 **/
		std::unordered_map<std::string, std::string> m_directory;

		/**
		 * Previous environment of an agent that moved, by agent id (forwarding grace).
		 **/
		std::unordered_map<std::string, std::string> m_moved_from;

		/**
		 * What is known of the other environments, by environment id.
		 **/
		std::map<std::string, EnvironmentInfo> m_environments;

		/**
		 * True until m_environments gets its first one; none ever leaves it.
		 **/
		std::atomic<bool> m_is_alone{true};

		/**
		 * Drains so far: the turn counter of the reordering delay.
		 **/
		std::uint64_t m_turn = 0;

		/**
		 * The counters of Statistics, by the same names: written by the simulation, the agents and the transport, read by
		 * any thread. Those the transport writes at each arrival stay on a cache line of their own: on that of the
		 * simulation, each would slow the other.
		 **/
		struct Counters {
			std::atomic<std::uint64_t> m_sent{0}, m_delivered{0}, m_duplicates{0}, m_out_of_order{0}, m_lost{0},
				m_rejected{0}, m_echo{0}, m_outbox_overflow{0}, m_forwarded{0}, m_stale_control{0},
				m_unknown_destination{0}, m_migrations_completed{0}, m_migrations_failed{0},
				m_migrations_unconfirmed{0};
			std::array<std::byte, 128> m_before{};
			std::atomic<std::uint64_t> m_received{0}, m_inbox_overflow{0};
			std::array<std::byte, 128> m_after{};
		};

		/**
		 * What was sent, received, lost.
		 **/
		Counters m_counters;

		/**
		 * Deliver the held envelopes that follow the last one delivered, and note whether a gap remains.
		 * @param p_flow The flow
		 * @param p_out Where the ready envelopes go
		 **/
		void deliver_ready(FlowState& p_flow, std::vector<Envelope>& p_out);

		/**
		 * Give up the missing sequences of a flow: count them lost, deliver what waited behind them.
		 * @param p_flow The flow
		 * @param p_out Where the ready envelopes go
		 **/
		void release_gap(FlowState& p_flow, std::vector<Envelope>& p_out);

		/**
		 * On a presence stream, a presence held behind a gap ends it: it holds the whole state of its sender, so what
		 * is missing before it is outdated, not lost. Delivers what waited before it, then it and what follows.
		 * @param p_flow The flow
		 * @param p_out Where the ready envelopes go
		 **/
		void close_gap_at_presence(FlowState& p_flow, std::vector<Envelope>& p_out);

		/**
		 * Deliver what a flow has ready, a gap ended by a presence or by the capacity of the flow included.
		 * @param p_flow The flow
		 * @param p_out Where the ready envelopes go
		 **/
		void deliver_flow(FlowState& p_flow, std::vector<Envelope>& p_out);

		/**
		 * Read what waited in the inbox: an envelope as it is, or its bytes decoded.
		 * @param p_incoming What waited, emptied
		 * @param p_codec The codec of the transport, null without a transport
		 * @param p_max_bytes The largest envelope accepted
		 * @param p_envelope Where the envelope goes
		 * @return False when it is refused
		 **/
		[[nodiscard]] static bool read_incoming(Incoming& p_incoming, const EnvelopeCodec* p_codec,
												std::size_t p_max_bytes, Envelope& p_envelope);

		/**
		 * Put an envelope among those that wait in its flow. Its number may be taken: a presence replaces a directory
		 * event, which it holds already; any other copy is left. Either way, one duplicate is counted.
		 * @param p_flow The flow
		 * @param p_envelope The envelope
		 * @return False when it is left
		 **/
		bool wait_in_line(FlowState& p_flow, Envelope&& p_envelope);

		/**
		 * Put an envelope at its place in its flow and deliver what it makes ready; one already seen is counted and left.
		 * @param p_envelope The envelope
		 * @param p_out Where the ready envelopes go
		 **/
		void put_in_order(Envelope&& p_envelope, std::vector<Envelope>& p_out);

		/**
		 * Remember a delivered sequence, within the deduplication window.
		 * @param p_flow The flow
		 * @param p_sequence The sequence
		 **/
		void remember(FlowState& p_flow, std::uint64_t p_sequence);

		/**
		 * Key of the flow of an envelope: sender, epoch, stream kind and target.
		 * @param p_envelope The envelope
		 * @return The key
		 **/
		static std::string flow_key(const Envelope& p_envelope);

	public:
		/**
		 * Create the endpoint of an environment.
		 * @param p_environment_id The environment id
		 * @param p_config The configuration
		 **/
		Endpoint(std::string p_environment_id, EndpointConfig p_config);

		/**
		 * Detach from the transport if still attached: the transport never keeps a destroyed endpoint.
		 **/
		~Endpoint();

		/**
		 * Not copied.
		 **/
		Endpoint(const Endpoint&) = delete;

		/**
		 * Not copied.
		 **/
		Endpoint& operator=(const Endpoint&) = delete;

		// ---------------------------------------------------------------- identity and configuration

		/**
		 * Id of the environment.
		 * @return The id
		 **/
		[[nodiscard]] const std::string& environment_id() const { return m_environment_id; }

		/**
		 * Name of the environment, announced in its presence.
		 * @return The name
		 **/
		[[nodiscard]] const std::string& name() const { return m_config.m_name; }

		/**
		 * Configuration.
		 * @return The configuration
		 **/
		[[nodiscard]] const EndpointConfig& config() const { return m_config; }

		/**
		 * Epoch of this endpoint.
		 * @return The epoch
		 **/
		[[nodiscard]] std::uint32_t epoch() const { return m_epoch; }

		/**
		 * Last sequence given to an envelope sent to an address, on this epoch.
		 * @param p_address The address
		 * @return The sequence, 0 before the first envelope
		 **/
		[[nodiscard]] std::uint64_t last_sequence(const Address& p_address) const;

		/**
		 * True if attached to a transport.
		 * @return True if attached
		 **/
		[[nodiscard]] bool is_attached() const { return m_transport != nullptr; }

		/**
		 * Transport it is attached to.
		 * @return The transport, null when detached
		 **/
		[[nodiscard]] const std::shared_ptr<Transport>& transport() const { return m_transport; }

		/**
		 * Drains so far.
		 * @return The count
		 **/
		[[nodiscard]] std::uint64_t turn() const { return m_turn; }

		/**
		 * Namespace of the transport, or "default" when detached.
		 * @return The namespace
		 **/
		[[nodiscard]] const std::string& ns() const;

		/**
		 * Build an address in the namespace of the transport.
		 * @param p_kind The kind
		 * @param p_target The target (environment or node id, empty for AllIn)
		 * @return The address
		 **/
		[[nodiscard]] Address address(AddressKind p_kind, const std::string& p_target = {}) const;

		/**
		 * New envelope stamped with this endpoint as sender.
		 * @param p_kind The kind
		 * @return The envelope
		 **/
		[[nodiscard]] Envelope make_envelope(EnvelopeKind p_kind) const;

		// ---------------------------------------------------------------- attachment

		/**
		 * Attach to a transport (the transport is told).
		 * @param p_transport The transport
		 * @return Success or an error
		 **/
		Result<void> attach(std::shared_ptr<Transport> p_transport);

		/**
		 * Detach from the transport (the transport is told).
		 * @return Success or an error
		 **/
		Result<void> detach();

		// ---------------------------------------------------------------- sending (any thread)

		/**
		 * Queue an envelope for the end of the turn: the stream fields and the sequence are assigned
		 * here, in order. Thread-safe.
		 * @param p_address The destination
		 * @param p_envelope The envelope (moved)
		 * @return Success, OutboxFull, NotAttached, or TooLarge for a content that the receiver would refuse
		 **/
		Result<void> enqueue(const Address& p_address, Envelope&& p_envelope);

		/**
		 * Publish the queued envelopes (simulation thread, end of turn), bounded by the configured
		 * maximum count and time. Failures are counted and reported through the returned list.
		 * @return The errors met, if any
		 **/
		std::vector<Error> flush_outbox();

		// ---------------------------------------------------------------- receiving

		/**
		 * Deposit a decoded envelope (transport threads). Never blocks; overflow is counted.
		 * @param p_address The key it arrived on
		 * @param p_envelope The envelope
		 * @return False on overflow
		 * @snippet usages/transport.cpp receive
		 **/
		bool deliver(const Address& p_address, Envelope&& p_envelope);

		/**
		 * Deposit encoded bytes (transport threads). Never blocks; overflow is counted. The bytes are decoded at the
		 * turn boundary, where an oversized or invalid envelope is rejected.
		 * @param p_address The key it arrived on
		 * @param p_bytes The bytes
		 * @return False on overflow
		 **/
		bool deliver(const Address& p_address, std::vector<std::uint8_t>&& p_bytes);

		/**
		 * Deposit a connection event (transport threads).
		 * @param p_event The event
		 * @snippet usages/transport.cpp attach
		 **/
		void push_event(TransportEvent p_event);

		/**
		 * Set what is called after each deposit (an envelope, bytes or an event), outside the lock of the inbox, on the
		 * thread that deposits: a member at rest (an environment with no agent, a client) sleeps until something
		 * arrives. Set before attach().
		 * @param p_wake The call; empty for none
		 **/
		void set_wake(std::function<void()> p_wake) { m_wake = std::move(p_wake); }

		/**
		 * Take the connection events received since the last call (simulation thread).
		 * @return The events, oldest first
		 **/
		std::vector<TransportEvent> take_events();

		/**
		 * Take everything received since the last call, decode and validate it, drop echoes and
		 * duplicates, reorder per stream within the configured bounds, and return what is ready, agent
		 * control first, then presence and directory, then messages (simulation thread, turn boundary).
		 * Advances the turn counter used by the reordering delay.
		 * @return The envelopes to apply
		 **/
		std::vector<Envelope> drain();

		/**
		 * Whether a flow holds envelopes behind a missing sequence: drain() gives them out when the missing ones arrive,
		 * or after EndpointConfig::m_reorder_turns calls (simulation thread).
		 * @return True while envelopes wait
		 **/
		[[nodiscard]] bool has_gap() const;

		/**
		 * Whether something waits to leave: flush_outbox() stops at EndpointConfig::m_flush_max_messages or
		 * m_flush_max_time (simulation thread).
		 * @return True while another flush has something to send
		 **/
		[[nodiscard]] bool has_outgoing() const;

		// ---------------------------------------------------------------- directory and presence (simulation thread)

		/**
		 * Environment of a remote agent.
		 * @param p_agent_id The agent id
		 * @return The environment id, or nothing if unknown
		 **/
		[[nodiscard]] std::optional<std::string> locate_agent(const std::string& p_agent_id) const;

		/**
		 * Record the environment of a remote agent.
		 * @param p_agent_id The agent id
		 * @param p_environment_id The environment id
		 **/
		void set_agent_location(const std::string& p_agent_id, const std::string& p_environment_id);

		/**
		 * Forget a remote agent.
		 * @param p_agent_id The agent id
		 **/
		void remove_agent(const std::string& p_agent_id);

		/**
		 * An environment went offline: forget its agents and mark it offline.
		 * @param p_environment_id The environment id
		 **/
		void purge_environment(const std::string& p_environment_id);

		/**
		 * purge_environment with m_directory_mutex held.
		 * @param p_environment_id The environment id
		 **/
		void purge_environment_locked(const std::string& p_environment_id);

		/**
		 * A node died: every environment it hosted goes offline and loses its agents.
		 * @param p_node_id The node
		 * @return The environments that were online on that node
		 **/
		std::vector<EnvironmentInfo> purge_node(const std::string& p_node_id);

		/**
		 * Apply a presence: an online one records the environment and its agents, an offline one purges it. A presence
		 * without a name (made by a transport, at the end of a liveliness) keeps the name known.
		 * @param p_presence The presence
		 **/
		void update_environment(const Presence& p_presence);

		/**
		 * The other environments known, online or not.
		 * @return Their snapshots, by id
		 **/
		[[nodiscard]] std::vector<EnvironmentInfo> environments() const;

		/**
		 * True if environments() is empty, without a lock: asked at every turn boundary.
		 * @return True without another environment known
		 **/
		[[nodiscard]] bool is_alone() const { return m_is_alone; }

		/**
		 * True if the environment is known and online.
		 * @param p_environment_id The environment id
		 * @return True if online
		 **/
		[[nodiscard]] bool knows_environment(const std::string& p_environment_id) const;

		/**
		 * What a member of the namespace known online is: an environment or a client.
		 * @param p_member_id The member
		 * @return Its kind, or nothing when it is not known online
		 **/
		[[nodiscard]] std::optional<PresenceKind> kind_of(const std::string& p_member_id) const;

		/**
		 * Environment an agent left, during its forwarding grace.
		 * @param p_agent_id The agent id
		 * @return The environment id, or nothing
		 **/
		[[nodiscard]] std::optional<std::string> previous_host(const std::string& p_agent_id) const;

		/**
		 * Record the environment an agent left.
		 * @param p_agent_id The agent id
		 * @param p_environment_id The environment it left
		 **/
		void set_previous_host(const std::string& p_agent_id, const std::string& p_environment_id);

		// ---------------------------------------------------------------- counters

		/**
		 * Snapshot of the counters, from any thread: each is exact, and they may be of two moments.
		 * @return The counters
		 **/
		[[nodiscard]] Statistics statistics() const;

		/**
		 * Count an envelope refused by the environment.
		 **/
		void count_rejected() { ++m_counters.m_rejected; }

		/**
		 * Count a message for an agent found nowhere (any thread).
		 **/
		void count_unknown_destination() { ++m_counters.m_unknown_destination; }

		/**
		 * Count a message forwarded to the new environment of an agent.
		 **/
		void count_forwarded() { ++m_counters.m_forwarded; }

		/**
		 * Count a migration control about an unknown or finished transfer.
		 **/
		void count_stale_control() { ++m_counters.m_stale_control; }

		/**
		 * Count a confirmed migration.
		 **/
		void count_migration_completed() { ++m_counters.m_migrations_completed; }

		/**
		 * Count a refused, timed out or abandoned migration.
		 **/
		void count_migration_failed() { ++m_counters.m_migrations_failed; }

		/**
		 * Count an agent that left without the proof that its destination started it.
		 **/
		void count_migration_unconfirmed() { ++m_counters.m_migrations_unconfirmed; }

		/**
		 * Count lost envelopes.
		 * @param p_count Their number
		 **/
		void count_lost(const std::uint64_t p_count) { m_counters.m_lost += p_count; }
	};

} // namespace cam::transport
