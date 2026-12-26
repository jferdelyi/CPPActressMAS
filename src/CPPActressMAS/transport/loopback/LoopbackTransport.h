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

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include <CPPActressMAS/transport/Endpoint.h>
#include <CPPActressMAS/transport/loopback/MachineBus.h>
#include <CPPActressMAS/transport/network/PresenceCache.h>

/**
 * CPPActressMAS transport layer.
 **/
namespace cam::transport {

	/**
	 * Options of the loopback transport. The serializing mode encodes and decodes every envelope with the
	 * codec, as a network transport would; the injections serve the tests of the end-to-end layer.
	 **/
	struct LoopbackOptions {
		/**
		 * True if the transport also reaches the other processes of the machine in its namespace (MachineBus), as
		 * join_machine(). False keeps it to this process.
		 **/
		bool m_machine = false;

		/**
		 * True if every envelope is encoded and decoded with the codec, as a network transport does.
		 **/
		bool m_serialize = false;

		/**
		 * Drop one publication out of n (0: never).
		 **/
		std::size_t m_drop_every_n = 0;

		/**
		 * Deliver one publication out of n twice (0: never).
		 **/
		std::size_t m_duplicate_every_n = 0;

		/**
		 * Hold n publications then deliver them in reverse order (0: never).
		 **/
		std::size_t m_reorder_window = 0;

		/**
		 * Drop the publications matching the predicate.
		 **/
		std::function<bool(const Envelope&)> m_drop_if{};

		/**
		 * Hold the matching publications until release_held().
		 **/
		std::function<bool(const Envelope&)> m_hold_if{};

		/**
		 * Change each publication before the other options see it: a test plays a peer of an older version.
		 **/
		std::function<void(Envelope&)> m_rewrite{};
	};

	/**
	 * Transport for the environments of one machine. In the process: direct delivery between endpoints, in memory by
	 * default (no encoding), serializing on request. With the machine scope (LoopbackOptions::m_machine), the other
	 * processes of the machine in the same namespace are reached through local sockets (MachineBus), encoded by the
	 * codec. Presence is retained: a newcomer receives the last presence of every environment, of this process and of
	 * the others, with the directory events since (PresenceTable); the end of a process takes its environments offline.
	 **/
	class LoopbackTransport final : public Transport {
	private:
		/**
		 * Configuration.
		 **/
		TransportConfig m_config;

		/**
		 * Options.
		 **/
		LoopbackOptions m_options;

		/**
		 * Codec of the serializing mode.
		 **/
		std::shared_ptr<const EnvelopeCodec> m_codec;

		/**
		 * Id of this node.
		 **/
		std::string m_node_id;

		/**
		 * True between open() and close().
		 **/
		bool m_open = false;

		/**
		 * Attached endpoints.
		 **/
		EndpointRegistry m_registry;

		/**
		 * Guards the counters, the retained presences, the held publications and m_machine_error.
		 **/
		mutable std::mutex m_mutex;

		/**
		 * Publications received, dropped ones included.
		 **/
		std::size_t m_published = 0;

		/**
		 * Publications dropped by the injections.
		 **/
		std::size_t m_dropped = 0;

		/**
		 * Last presence of each online environment, by environment id.
		 **/
		PresenceTable m_retained_presence;

		/**
		 * Publications held by the reordering window.
		 **/
		std::vector<std::pair<Address, Envelope>> m_reorder_buffer;

		/**
		 * Publications held by the hold predicate.
		 **/
		std::vector<std::pair<Address, Envelope>> m_held;

		/**
		 * Last presence of each online environment of the other processes of the machine, by environment id.
		 **/
		PresenceTable m_remote_presence;

		/**
		 * The presences of the environments of this process, encoded for the others.
		 * @return The addresses and the bytes
		 **/
		std::vector<std::pair<Address, std::vector<std::uint8_t>>> encoded_presences();

		/**
		 * Why the machine could not be joined, if it could not.
		 **/
		std::optional<Error> m_machine_error;

		/**
		 * The other processes of the machine, closed until one asks for them (join_machine). Last: its reader ends
		 * before what it uses.
		 **/
		MachineBus m_bus;

		/**
		 * What the bus calls, on its reader.
		 * @return The handlers
		 **/
		MachineBus::Handlers bus_handlers();

		/**
		 * A publication of another process of the machine (reader thread of the bus).
		 * @param p_address The destination
		 * @param p_bytes The encoded envelope
		 **/
		void receive_from_machine(const Address& p_address, std::vector<std::uint8_t>&& p_bytes);

		/**
		 * Another process of the machine is gone: its environments go offline.
		 * @param p_node The node id of its transport
		 **/
		void node_lost(const std::string& p_node);

		/**
		 * Hand a publication to the attached endpoints, encoded in the serializing mode.
		 * @param p_sender The publishing endpoint (null for a released publication)
		 * @param p_address The destination
		 * @param p_envelope The envelope
		 **/
		void distribute(const Endpoint* p_sender, const Address& p_address, const Envelope& p_envelope);

		/**
		 * publish(), once the publication is rewritten: the injections of the options, then the delivery.
		 * @param p_sender The publishing endpoint
		 * @param p_address The destination
		 * @param p_envelope The envelope
		 * @return Success
		 **/
		Result<void> publish_as_is(const Endpoint& p_sender, const Address& p_address, const Envelope& p_envelope);

		/**
		 * Keep what a newcomer is given: the last presence of each environment, brought up to date by the directory
		 * events (m_mutex held).
		 * @param p_address The destination
		 * @param p_envelope The envelope
		 **/
		void retain(const Address& p_address, const Envelope& p_envelope);

		/**
		 * The drops of the options: whether this publication is lost, counted then (m_mutex held).
		 * @param p_envelope The envelope
		 * @return True when it is dropped
		 **/
		bool drops(const Envelope& p_envelope);

		/**
		 * The copies and the order of the options: what is delivered now (m_mutex held).
		 * @param p_address The destination
		 * @param p_envelope The envelope
		 * @return The publications, in the order of their delivery; none while the window of the reorder fills
		 **/
		std::vector<std::pair<Address, Envelope>> to_deliver(const Address& p_address, const Envelope& p_envelope);

	public:
		/**
		 * Create a loopback transport.
		 * @param p_config The configuration (namespace, maximum envelope size)
		 * @param p_options The options
		 * @param p_codec The codec of the serializing mode (protobuf by default)
		 **/
		explicit LoopbackTransport(TransportConfig p_config = {}, LoopbackOptions p_options = {},
								   std::shared_ptr<const EnvelopeCodec> p_codec = nullptr);

		/**
		 * Check the namespace; with the machine scope, join the other processes of the machine in it. A machine that
		 * cannot be joined (folder unusable, socket path too long) leaves the transport to this process, and
		 * machine_error() says why.
		 * @return Success, or InvalidConfiguration (namespace)
		 **/
		Result<void> open() override;

		/**
		 * Reach the other processes of the machine too, from now on: they learn the environments already here, and these
		 * learn theirs. Nothing the second time. The publications may go on
		 * meanwhile, from other threads; not from two threads at once.
		 **/
		void join_machine();

		/**
		 * Stop accepting attachments and publications; with the machine scope, leave the other processes.
		 * @param p_timeout Unused
		 * @return Success
		 **/
		Result<void> close(std::chrono::milliseconds p_timeout) override;

		/**
		 * Attach an endpoint and deliver the retained presences to it.
		 * @param p_endpoint The endpoint
		 * @return Success, NotConnected or AlreadyConnected
		 **/
		Result<void> attach(Endpoint& p_endpoint) override;

		/**
		 * Detach an endpoint and forget its retained presence.
		 * @param p_endpoint The endpoint
		 * @return Success or NotAttached
		 **/
		Result<void> detach(Endpoint& p_endpoint) override;

		/**
		 * Deliver a publication to the attached endpoints, after the injections of the options.
		 * @param p_sender The publishing endpoint
		 * @param p_address The destination
		 * @param p_envelope The envelope
		 * @return Success, NotConnected or InvalidTarget
		 **/
		Result<void> publish(const Endpoint& p_sender, const Address& p_address, const Envelope& p_envelope) override;

		/**
		 * Capabilities: retained presence, liveliness with the machine scope, and the ordering and delivery the options
		 * leave.
		 * @return The capabilities
		 **/
		[[nodiscard]] Capabilities capabilities() const override;

		/**
		 * Configuration.
		 * @return The configuration
		 **/
		[[nodiscard]] const TransportConfig& config() const override { return m_config; }

		/**
		 * Id of this node.
		 * @return The node id
		 **/
		[[nodiscard]] const std::string& node_id() const override { return m_node_id; }

		/**
		 * Codec of the serializing mode.
		 * @return The codec
		 **/
		[[nodiscard]] std::shared_ptr<const EnvelopeCodec> codec() const override { return m_codec; }

		/**
		 * Name of the transport.
		 * @return "loopback"
		 **/
		[[nodiscard]] const char* name() const override { return "loopback"; }

		/**
		 * Release the publications held by the hold predicate.
		 * @return How many were released
		 **/
		std::size_t release_held();

		/**
		 * Number of publications received by the transport (dropped ones included).
		 * @return The count
		 **/
		[[nodiscard]] std::size_t published() const;

		/**
		 * Number of publications dropped by the injections.
		 * @return The count
		 **/
		[[nodiscard]] std::size_t dropped() const;

		/**
		 * Why the machine could not be joined at the last attempt.
		 * @return The error, or nothing when it was joined or not asked for
		 **/
		[[nodiscard]] std::optional<Error> machine_error() const;

		/**
		 * The node ids of the other processes of the machine linked now (machine scope).
		 * @return The node ids; empty without the machine scope
		 **/
		[[nodiscard]] std::vector<std::string> machine_nodes() const;
	};

} // namespace cam::transport
