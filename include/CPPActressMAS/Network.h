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
#include <cstdint>
#include <future>
#include <optional>
#include <string>

#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/Result.h>

/**
 * CPPActressMAS: what a program says of the network, whatever the transport.
 **/
namespace cam {

	/**
	 * Scope of a send: local (the environment only) or network (local and the other environments).
	 **/
	enum class Scope : std::uint8_t { Local, Network };

	/**
	 * Per-message options. The defaults come from the environment: local scope, encoding of the
	 * content.
	 **/
	struct SendOptions {
		/**
		 * Encoding of the content on the wire; empty: the one of the content (Text, Raw, MessagePack for JSON).
		 **/
		std::optional<ContentEncoding> m_encoding{};

		/**
		 * Local or network scope.
		 * @snippet 09-network/main.cpp ping
		 **/
		Scope m_scope = Scope::Local;

		/**
		 * By name or by part of a name only: every agent found, instead of the first one of each environment.
		 * @snippet 03-broadcast/main.cpp broadcast
		 **/
		bool m_to_all = false;

		/**
		 * broadcast only: the sender receives its own message too, as includeSender of the C#; local, never on the wire.
		 **/
		bool m_include_sender = false;

		/**
		 * The conversation the message belongs to, of your choice, as conversationId of the C#: the receiver reads it
		 * with Message::conversation_id(), and puts it in its reply to say what it answers. Empty: none.
		 * @snippet usages/message.cpp conversation
		 **/
		std::string m_conversation_id{};
	};

	/**
	 * Configuration of an endpoint (one environment attached to a transport).
	 **/
	struct EndpointConfig {
		/**
		 * Name of the environment, announced in its presence (EnvironmentInfo::m_name of the others).
		 * @snippet 08-migration/main.cpp environments
		 **/
		std::string m_name{};

		/**
		 * Envelopes waiting for the next turn boundary; beyond, an arrival is dropped and counted (m_inbox_overflow).
		 **/
		std::size_t m_inbox_capacity = 65536;

		/**
		 * Envelopes waiting to be published; beyond, a send is refused (ErrorCode::OutboxFull).
		 **/
		std::size_t m_outbox_capacity = 65536;

		/**
		 * Sequences remembered by flow to recognize a duplicate.
		 **/
		std::size_t m_dedup_window = 4096;

		/**
		 * Envelopes held by flow behind a missing sequence; beyond, the missing ones are given up.
		 **/
		std::size_t m_reorder_capacity = 256;

		/**
		 * Turns a missing sequence is waited for before it is counted lost.
		 **/
		std::uint32_t m_reorder_turns = 2;

		/**
		 * Time a leaving agent waits for the answer of its destination; then it stays.
		 **/
		std::chrono::milliseconds m_migration_timeout{5000};

		/**
		 * Time an arrived agent waits for the confirmation of its origin; then its migration fails, and an origin that
		 * speaks 1.3 gets the agent back. Announced to that origin with the acceptance.
		 **/
		std::chrono::milliseconds m_accept_hold_timeout{15000};

		/**
		 * Time between two confirmations of a migration whose destination has not proved yet that the agent started
		 * there (0: at each turn boundary).
		 **/
		std::chrono::milliseconds m_commit_retry{1000};

		/**
		 * Turns during which the messages for an agent that left are forwarded to its new environment.
		 **/
		std::uint32_t m_forward_grace_turns = 10;

		/**
		 * Publications of one flush at the turn boundary (0: no limit).
		 **/
		std::size_t m_flush_max_messages = 0;

		/**
		 * Time of one flush at the turn boundary; the rest waits for the next one.
		 **/
		std::chrono::milliseconds m_flush_max_time{50};
	};

	/**
	 * Counters of an endpoint. Losses are counted, never silent.
	 **/
	struct Statistics {
		/**
		 * Envelopes published.
		 **/
		std::uint64_t m_sent = 0;

		/**
		 * Envelopes accepted in the inbox.
		 **/
		std::uint64_t m_received = 0;

		/**
		 * Envelopes handed to the environment, in order.
		 **/
		std::uint64_t m_delivered = 0;

		/**
		 * Envelopes received twice, dropped.
		 **/
		std::uint64_t m_duplicates = 0;

		/**
		 * Envelopes delivered out of order: late, or behind a sequence given up.
		 **/
		std::uint64_t m_out_of_order = 0;

		/**
		 * Sequences given up, and publications that failed.
		 **/
		std::uint64_t m_lost = 0;

		/**
		 * Envelopes refused: undecodable, invalid or inconsistent.
		 **/
		std::uint64_t m_rejected = 0;

		/**
		 * Envelopes of this environment received back, dropped.
		 **/
		std::uint64_t m_echo = 0;

		/**
		 * Arrivals dropped because the inbox was full.
		 **/
		std::uint64_t m_inbox_overflow = 0;

		/**
		 * Sends refused because the outbox was full.
		 **/
		std::uint64_t m_outbox_overflow = 0;

		/**
		 * Messages forwarded to the new environment of an agent that left.
		 **/
		std::uint64_t m_forwarded = 0;

		/**
		 * Migration controls about a transfer unknown or already finished.
		 **/
		std::uint64_t m_stale_control = 0;

		/**
		 * Messages for an agent found nowhere.
		 **/
		std::uint64_t m_unknown_destination = 0;

		/**
		 * Agents that arrived and started, or that left and were proved started by their destination (at its acceptance
		 * for a destination before 1.3).
		 **/
		std::uint64_t m_migrations_completed = 0;

		/**
		 * Refused, timed out or abandoned migrations, and agents released by their destination.
		 **/
		std::uint64_t m_migrations_failed = 0;

		/**
		 * Agents that left without the proof that their destination started them: given up after its hold, or at a
		 * disconnect. Such an agent runs there, or nowhere if the destination crashed.
		 **/
		std::uint64_t m_migrations_unconfirmed = 0;
	};

	/**
	 * What a member of a namespace is: an environment, which hosts agents, or a client, which only asks them and carries
	 * adapters (cam::Client). Values of the wire (envelope.proto).
	 **/
	enum class PresenceKind : std::uint8_t { Environment = 0, Client = 1 };

	/**
	 * What an environment knows about another member of its namespace (snapshot value, never a pointer).
	 **/
	struct EnvironmentInfo {
		/**
		 * Id of the environment.
		 **/
		std::string m_id;

		/**
		 * Name of the environment.
		 **/
		std::string m_name;

		/**
		 * Id of the node (transport instance) it is attached to.
		 **/
		std::string m_node;

		/**
		 * True while it is online.
		 **/
		bool m_online = false;

		/**
		 * When its last presence arrived.
		 **/
		std::chrono::steady_clock::time_point m_last_seen;

		/**
		 * An environment, or a client: the lists of environments leave the clients out.
		 **/
		PresenceKind m_kind = PresenceKind::Environment;
	};

	/**
	 * The reply to a question asked from outside the agents, once it comes: a message, or why there is none.
	 **/
	using FutureReply = std::future<Result<MessagePointer>>;

} // namespace cam
