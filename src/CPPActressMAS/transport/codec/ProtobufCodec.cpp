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

#include <CPPActressMAS/transport/codec/ProtobufCodec.h>

namespace cam::transport {

	namespace {

		// Wire types of proto3.
		constexpr std::uint64_t WIRE_VARINT = 0;
		constexpr std::uint64_t WIRE_FIXED64 = 1;
		constexpr std::uint64_t WIRE_LEN = 2;
		constexpr std::uint64_t WIRE_FIXED32 = 5;

		// Field numbers of envelope.proto.
		namespace field {
			constexpr std::uint64_t VERSION_MAJOR = 1, VERSION_MINOR = 2, KIND = 3, SENDER_ENVIRONMENT = 4,
									ORIGIN_ENVIRONMENT = 5, EPOCH = 6, STREAM_KIND = 7, STREAM_TARGET = 8, SEQUENCE = 9,
									CONVERSATION_ID = 10, SENDER_AGENT = 11, TARGET_KIND = 12, TARGET_ID = 13,
									TARGET_NAME = 14, FIRST_ONLY = 15, SCOPE = 16, CONTENT_ENCODING = 17, CONTENT = 18,
									PRIORITY = 19, TRANSFER = 20, CONTROL = 21, PRESENCE = 22, DIRECTORY = 23,
									SENDER_NAME = 24;
			constexpr std::uint64_t TRANSFER_ID = 1, TYPE_NAME = 2, AGENT_ID = 3, AGENT_NAME = 4, STATE_ENCODING = 5,
									STATE = 6, QUEUE = 7, USES_OBSERVABLES = 8, OBSERVABLES = 9;
			constexpr std::uint64_t CONTROL_TRANSFER_ID = 1, CONTROL_AGENT_ID = 2, ACCEPTED = 3, REASON = 4,
									HOLD_MS = 5, DELIVERED = 6;
			constexpr std::uint64_t POSITION_ENVIRONMENT_ID = 1, POSITION_EPOCH = 2, POSITION_SEQUENCE = 3;
			constexpr std::uint64_t NODE_ID = 1, ENVIRONMENT_ID = 2, ENVIRONMENT_NAME = 3, NAMESPACE = 4, ONLINE = 5,
									HAS_TURN = 6, TURN = 7, TIMESTAMP_MS = 8, AGENTS = 9, PRESENCE_KIND = 10;
			constexpr std::uint64_t ENTRY_ID = 1, ENTRY_NAME = 2;
			constexpr std::uint64_t EVENT = 1, EVENT_AGENT_ID = 2, EVENT_AGENT_NAME = 3, EVENT_ENVIRONMENT_ID = 4,
									PREVIOUS_ENVIRONMENT_ID = 5;
		} // namespace field

		// An enum value out of the byte range is kept out of range (255) so that validation refuses it.
		std::uint8_t enum_byte(const std::uint64_t p_value) {
			return p_value > 255 ? static_cast<std::uint8_t>(255) : static_cast<std::uint8_t>(p_value);
		}

		/**
		 * proto3 writer: defaults are omitted, as every proto3 encoder does.
		 **/
		class Writer final {
		private:
			/**
			 * Buffer written to (not owned).
			 **/
			std::vector<std::uint8_t>& m_out;

			// The key of a field: its number and its wire type.
			void tag(const std::uint64_t p_field, const std::uint64_t p_wire_type) {
				varint((p_field << 3) | p_wire_type);
			}

		public:
			explicit Writer(std::vector<std::uint8_t>& p_out) : m_out(p_out) {}

			// An unsigned integer, 7 bits per byte, low bits first.
			void varint(std::uint64_t p_value) {
				while (p_value >= 0x80) {
					m_out.push_back(static_cast<std::uint8_t>(p_value | 0x80));
					p_value >>= 7;
				}
				m_out.push_back(static_cast<std::uint8_t>(p_value));
			}

			// An integer field; not written when 0, the proto3 default.
			void uint(const std::uint64_t p_field, const std::uint64_t p_value) {
				if (p_value != 0) {
					tag(p_field, WIRE_VARINT);
					varint(p_value);
				}
			}

			// A boolean field; not written when false.
			void boolean(const std::uint64_t p_field, const bool p_value) { uint(p_field, p_value ? 1 : 0); }

			// A string field; not written when empty.
			void text(const std::uint64_t p_field, const std::string& p_text) {
				if (!p_text.empty()) {
					tag(p_field, WIRE_LEN);
					varint(p_text.size());
					m_out.insert(m_out.end(), p_text.begin(), p_text.end());
				}
			}

			// A bytes field; not written when empty.
			void bytes(const std::uint64_t p_field, const std::vector<std::uint8_t>& p_bytes) {
				if (!p_bytes.empty()) {
					tag(p_field, WIRE_LEN);
					varint(p_bytes.size());
					m_out.insert(m_out.end(), p_bytes.begin(), p_bytes.end());
				}
			}

			// A nested message is always written, even empty: its presence carries meaning (oneof, repeated).
			void message(const std::uint64_t p_field, const std::vector<std::uint8_t>& p_bytes) {
				tag(p_field, WIRE_LEN);
				varint(p_bytes.size());
				m_out.insert(m_out.end(), p_bytes.begin(), p_bytes.end());
			}
		};

		/**
		 * proto3 reader over one message; bounds-checked, the first failure is sticky.
		 **/
		class Reader final {
		private:
			/**
			 * Bytes read.
			 **/
			std::span<const std::uint8_t> m_in;

			/**
			 * Position of the next byte to read.
			 **/
			std::size_t m_position = 0;

			/**
			 * First failure, kept: every later read fails too.
			 **/
			std::optional<Error> m_error;

		public:
			explicit Reader(const std::span<const std::uint8_t> p_in) : m_in(p_in) {}

			// The first failure, if any.
			[[nodiscard]] const std::optional<Error>& error() const { return m_error; }
			// True at the end of the message or after a failure.
			[[nodiscard]] bool finished() const { return m_error.has_value() || m_position >= m_in.size(); }

			// Keeps the first failure: an invalid envelope.
			void fail(std::string p_message) {
				if (!m_error) {
					m_error = invalid_envelope(std::move(p_message));
				}
			}

			// Keeps the first failure: a string or a byte array too large.
			void fail_size(std::string p_message) {
				if (!m_error) {
					m_error = make_error(ErrorCategory::Validation, ErrorCode::TooLarge, std::move(p_message));
				}
			}

			// An unsigned integer of at most 10 bytes; 0 after a failure.
			std::uint64_t varint() {
				std::uint64_t l_value = 0;
				for (unsigned l_shift = 0; l_shift < 64; l_shift += 7) {
					if (m_position >= m_in.size()) {
						fail("truncated varint");
						return 0;
					}
					const std::uint8_t l_byte = m_in[m_position++];
					l_value |= static_cast<std::uint64_t>(l_byte & 0x7f) << l_shift;
					if ((l_byte & 0x80) == 0) {
						return l_value;
					}
				}
				fail("varint too long");
				return 0;
			}

			// Next tag: field number and wire type; false at the end of the message.
			bool next(std::uint64_t& p_field, std::uint64_t& p_wire_type) {
				if (finished()) {
					return false;
				}
				const std::uint64_t l_tag = varint();
				if (m_error) {
					return false;
				}
				p_field = l_tag >> 3;
				p_wire_type = l_tag & 7;
				if (p_field == 0) {
					fail("field number 0");
					return false;
				}
				return true;
			}

			// The bytes of a length-delimited field.
			std::span<const std::uint8_t> length_delimited() {
				const std::uint64_t l_size = varint();
				if (m_error) {
					return {};
				}
				if (l_size > m_in.size() - m_position) {
					fail("truncated field");
					return {};
				}
				const auto l_result = m_in.subspan(m_position, static_cast<std::size_t>(l_size));
				m_position += static_cast<std::size_t>(l_size);
				return l_result;
			}

			// A string field, at most ENVELOPE_MAX_STRING_BYTES.
			std::string text(const std::uint64_t p_wire_type) {
				if (p_wire_type != WIRE_LEN) {
					fail("string field with a wrong wire type");
					return {};
				}
				const auto l_bytes = length_delimited();
				if (m_error) {
					return {};
				}
				if (l_bytes.size() > ENVELOPE_MAX_STRING_BYTES) {
					fail_size("string too large");
					return {};
				}
				return std::string(l_bytes.begin(), l_bytes.end());
			}

			// A bytes field, at most p_max bytes.
			std::vector<std::uint8_t> bytes(const std::uint64_t p_wire_type, const std::size_t p_max) {
				if (p_wire_type != WIRE_LEN) {
					fail("bytes field with a wrong wire type");
					return {};
				}
				const auto l_bytes = length_delimited();
				if (m_error) {
					return {};
				}
				if (l_bytes.size() > p_max) {
					fail_size("byte array too large");
					return {};
				}
				return std::vector<std::uint8_t>(l_bytes.begin(), l_bytes.end());
			}

			// The bytes of a nested message, read by another reader.
			std::span<const std::uint8_t> message(const std::uint64_t p_wire_type) {
				if (p_wire_type != WIRE_LEN) {
					fail("message field with a wrong wire type");
					return {};
				}
				return length_delimited();
			}

			// An integer field.
			std::uint64_t uint(const std::uint64_t p_wire_type) {
				if (p_wire_type != WIRE_VARINT) {
					fail("integer field with a wrong wire type");
					return 0;
				}
				return varint();
			}

			// Unknown field: skipped according to its wire type (groups are refused).
			void skip(const std::uint64_t p_wire_type) {
				switch (p_wire_type) {
					case WIRE_VARINT: (void) varint(); break;
					case WIRE_FIXED64: advance(8); break;
					case WIRE_LEN: (void) length_delimited(); break;
					case WIRE_FIXED32: advance(4); break;
					default: fail("unsupported wire type"); break;
				}
			}

		private:
			// Skips p_count bytes of a fixed-size field.
			void advance(const std::size_t p_count) {
				if (p_count > m_in.size() - m_position) {
					fail("truncated field");
					return;
				}
				m_position += p_count;
			}
		};

		// ---------------------------------------------------------------- writing

		void write_envelope(Writer& p_writer, const Envelope& p_envelope);

		// The fields of a transfer, its queued envelopes included
		std::vector<std::uint8_t> encode_transfer(const AgentTransfer& p_transfer) {
			std::vector<std::uint8_t> l_out;
			Writer l_writer(l_out);
			l_writer.text(field::TRANSFER_ID, p_transfer.m_transfer_id);
			l_writer.text(field::TYPE_NAME, p_transfer.m_type_name);
			l_writer.text(field::AGENT_ID, p_transfer.m_agent_id);
			l_writer.text(field::AGENT_NAME, p_transfer.m_agent_name);
			l_writer.uint(field::STATE_ENCODING, static_cast<std::uint64_t>(p_transfer.m_state_encoding));
			l_writer.bytes(field::STATE, p_transfer.m_state);
			for (const auto& l_queued: p_transfer.m_queue) {
				std::vector<std::uint8_t> l_nested;
				Writer l_nested_writer(l_nested);
				write_envelope(l_nested_writer, l_queued);
				l_writer.message(field::QUEUE, l_nested);
			}
			l_writer.boolean(field::USES_OBSERVABLES, p_transfer.m_uses_observables);
			l_writer.bytes(field::OBSERVABLES, p_transfer.m_observables);
			return l_out;
		}

		// The fields of the answer to a transfer
		std::vector<std::uint8_t> encode_control(const AgentControl& p_control) {
			std::vector<std::uint8_t> l_out;
			Writer l_writer(l_out);
			l_writer.text(field::CONTROL_TRANSFER_ID, p_control.m_transfer_id);
			l_writer.text(field::CONTROL_AGENT_ID, p_control.m_agent_id);
			l_writer.boolean(field::ACCEPTED, p_control.m_accepted);
			l_writer.text(field::REASON, p_control.m_reason);
			// Since 1.3, absent when not announced
			if (p_control.m_hold_ms != 0) {
				l_writer.uint(field::HOLD_MS, p_control.m_hold_ms);
			}
			// Since 1.4, absent when not announced
			for (const auto& l_position: p_control.m_delivered) {
				std::vector<std::uint8_t> l_entry;
				Writer l_entry_writer(l_entry);
				l_entry_writer.text(field::POSITION_ENVIRONMENT_ID, l_position.m_environment_id);
				l_entry_writer.uint(field::POSITION_EPOCH, l_position.m_epoch);
				l_entry_writer.uint(field::POSITION_SEQUENCE, l_position.m_sequence);
				l_writer.message(field::DELIVERED, l_entry);
			}
			return l_out;
		}

		// The fields of a presence
		std::vector<std::uint8_t> encode_presence(const Presence& p_presence) {
			std::vector<std::uint8_t> l_out;
			Writer l_writer(l_out);
			l_writer.text(field::NODE_ID, p_presence.m_node_id);
			l_writer.text(field::ENVIRONMENT_ID, p_presence.m_environment_id);
			l_writer.text(field::ENVIRONMENT_NAME, p_presence.m_environment_name);
			l_writer.text(field::NAMESPACE, p_presence.m_namespace);
			l_writer.boolean(field::ONLINE, p_presence.m_online);
			l_writer.boolean(field::HAS_TURN, p_presence.m_turn.has_value());
			l_writer.uint(field::TURN, p_presence.m_turn.value_or(0));
			l_writer.uint(field::TIMESTAMP_MS, p_presence.m_timestamp_ms);
			for (const auto& [l_id, l_name]: p_presence.m_agents) {
				std::vector<std::uint8_t> l_entry;
				Writer l_entry_writer(l_entry);
				l_entry_writer.text(field::ENTRY_ID, l_id);
				l_entry_writer.text(field::ENTRY_NAME, l_name);
				l_writer.message(field::AGENTS, l_entry);
			}
			l_writer.uint(field::PRESENCE_KIND,
						  static_cast<std::uint8_t>(p_presence.m_kind));  // since 1.2, absent for an environment
			return l_out;
		}

		// The fields of an event of the directory
		std::vector<std::uint8_t> encode_directory(const DirectoryEvent& p_event) {
			std::vector<std::uint8_t> l_out;
			Writer l_writer(l_out);
			l_writer.uint(field::EVENT, static_cast<std::uint64_t>(p_event.m_event));
			l_writer.text(field::EVENT_AGENT_ID, p_event.m_agent_id);
			l_writer.text(field::EVENT_AGENT_NAME, p_event.m_agent_name);
			l_writer.text(field::EVENT_ENVIRONMENT_ID, p_event.m_environment_id);
			l_writer.text(field::PREVIOUS_ENVIRONMENT_ID, p_event.m_previous_environment_id);
			return l_out;
		}

		// Writes the fields of an envelope, its payload included
		void write_envelope(Writer& p_writer, const Envelope& p_envelope) {
			p_writer.uint(field::VERSION_MAJOR, p_envelope.m_version_major);
			p_writer.uint(field::VERSION_MINOR, p_envelope.m_version_minor);
			p_writer.uint(field::KIND, static_cast<std::uint64_t>(p_envelope.m_kind));
			p_writer.text(field::SENDER_ENVIRONMENT, p_envelope.m_sender_environment);
			p_writer.text(field::ORIGIN_ENVIRONMENT, p_envelope.m_origin_environment);
			p_writer.uint(field::EPOCH, p_envelope.m_epoch);
			p_writer.uint(field::STREAM_KIND, static_cast<std::uint64_t>(p_envelope.m_stream_kind));
			p_writer.text(field::STREAM_TARGET, p_envelope.m_stream_target);
			p_writer.uint(field::SEQUENCE, p_envelope.m_sequence);
			p_writer.text(field::CONVERSATION_ID, p_envelope.m_conversation_id);
			p_writer.text(field::SENDER_AGENT, p_envelope.m_sender_agent);
			p_writer.uint(field::TARGET_KIND, static_cast<std::uint64_t>(p_envelope.m_target_kind));
			p_writer.text(field::TARGET_ID, p_envelope.m_target_id);
			p_writer.text(field::TARGET_NAME, p_envelope.m_target_name);
			p_writer.boolean(field::FIRST_ONLY, p_envelope.m_first_only);
			p_writer.uint(field::SCOPE, static_cast<std::uint64_t>(p_envelope.m_scope));
			p_writer.uint(field::CONTENT_ENCODING, static_cast<std::uint64_t>(p_envelope.m_content_encoding));
			p_writer.bytes(field::CONTENT, p_envelope.m_content);
			p_writer.uint(field::PRIORITY, p_envelope.m_priority);
			if (const auto* l_transfer = std::get_if<AgentTransfer>(&p_envelope.m_payload)) {
				p_writer.message(field::TRANSFER, encode_transfer(*l_transfer));
			} else if (const auto* l_control = std::get_if<AgentControl>(&p_envelope.m_payload)) {
				p_writer.message(field::CONTROL, encode_control(*l_control));
			} else if (const auto* l_presence = std::get_if<Presence>(&p_envelope.m_payload)) {
				p_writer.message(field::PRESENCE, encode_presence(*l_presence));
			} else if (const auto* l_event = std::get_if<DirectoryEvent>(&p_envelope.m_payload)) {
				p_writer.message(field::DIRECTORY, encode_directory(*l_event));
			}
			p_writer.text(field::SENDER_NAME, p_envelope.m_sender_name);  // since 1.1, absent when empty
		}

		// ---------------------------------------------------------------- reading

		Result<Envelope> read_envelope(std::span<const std::uint8_t> p_bytes, std::size_t p_max_bytes, int p_depth);

		// Reads a transfer; its queued envelopes cannot hold another transfer
		Result<AgentTransfer> read_transfer(const std::span<const std::uint8_t> p_bytes, const std::size_t p_max_bytes,
											const int p_depth) {
			if (p_depth > 0) {
				return invalid_envelope("nested agent transfer");
			}
			AgentTransfer l_transfer;
			Reader l_reader(p_bytes);
			std::uint64_t l_field = 0, l_wire = 0;
			while (l_reader.next(l_field, l_wire)) {
				switch (l_field) {
					case field::TRANSFER_ID: l_transfer.m_transfer_id = l_reader.text(l_wire); break;
					case field::TYPE_NAME: l_transfer.m_type_name = l_reader.text(l_wire); break;
					case field::AGENT_ID: l_transfer.m_agent_id = l_reader.text(l_wire); break;
					case field::AGENT_NAME: l_transfer.m_agent_name = l_reader.text(l_wire); break;
					case field::STATE_ENCODING:
						l_transfer.m_state_encoding = static_cast<ContentEncoding>(enum_byte(l_reader.uint(l_wire)));
						break;
					case field::STATE: l_transfer.m_state = l_reader.bytes(l_wire, p_max_bytes); break;
					case field::QUEUE: {
						const auto l_nested = l_reader.message(l_wire);
						if (l_reader.error()) {
							break;
						}
						if (l_transfer.m_queue.size() >= ENVELOPE_MAX_LIST_ITEMS) {
							l_reader.fail("too many queued envelopes");
							break;
						}
						auto l_decoded = read_envelope(l_nested, p_max_bytes, p_depth + 1);
						if (!l_decoded) {
							return invalid_envelope("invalid queued envelope: " + l_decoded.error().m_message);
						}
						l_transfer.m_queue.push_back(std::move(l_decoded.value()));
						break;
					}
					case field::USES_OBSERVABLES: l_transfer.m_uses_observables = l_reader.uint(l_wire) != 0; break;
					case field::OBSERVABLES: l_transfer.m_observables = l_reader.bytes(l_wire, p_max_bytes); break;
					default: l_reader.skip(l_wire); break;
				}
			}
			if (l_reader.error()) {
				return *l_reader.error();
			}
			return l_transfer;
		}

		// Reads the answer to a transfer
		Result<AgentControl> read_control(const std::span<const std::uint8_t> p_bytes) {
			AgentControl l_control;
			Reader l_reader(p_bytes);
			std::uint64_t l_field = 0, l_wire = 0;
			while (l_reader.next(l_field, l_wire)) {
				switch (l_field) {
					case field::CONTROL_TRANSFER_ID: l_control.m_transfer_id = l_reader.text(l_wire); break;
					case field::CONTROL_AGENT_ID: l_control.m_agent_id = l_reader.text(l_wire); break;
					case field::ACCEPTED: l_control.m_accepted = l_reader.uint(l_wire) != 0; break;
					case field::REASON: l_control.m_reason = l_reader.text(l_wire); break;
					case field::HOLD_MS: l_control.m_hold_ms = static_cast<std::uint32_t>(l_reader.uint(l_wire)); break;
					case field::DELIVERED: {
						const auto l_entry = l_reader.message(l_wire);
						if (l_reader.error()) {
							break;
						}
						if (l_control.m_delivered.size() >= ENVELOPE_MAX_LIST_ITEMS) {
							l_reader.fail("too many delivered positions");
							break;
						}
						std::string l_id;
						std::uint64_t l_epoch = 0, l_sequence = 0;
						Reader l_entry_reader(l_entry);
						std::uint64_t l_entry_field = 0, l_entry_wire = 0;
						while (l_entry_reader.next(l_entry_field, l_entry_wire)) {
							switch (l_entry_field) {
								case field::POSITION_ENVIRONMENT_ID: l_id = l_entry_reader.text(l_entry_wire); break;
								case field::POSITION_EPOCH: l_epoch = l_entry_reader.uint(l_entry_wire); break;
								case field::POSITION_SEQUENCE: l_sequence = l_entry_reader.uint(l_entry_wire); break;
								default: l_entry_reader.skip(l_entry_wire); break;
							}
						}
						if (l_entry_reader.error()) {
							return *l_entry_reader.error();
						}
						const auto l_epoch_32 = static_cast<std::uint32_t>(l_epoch);
						l_control.m_delivered.push_back({std::move(l_id), l_epoch_32, l_sequence});
						break;
					}
					default: l_reader.skip(l_wire); break;
				}
			}
			if (l_reader.error()) {
				return *l_reader.error();
			}
			return l_control;
		}

		// Reads a presence
		Result<Presence> read_presence(const std::span<const std::uint8_t> p_bytes) {
			Presence l_presence;
			l_presence.m_online = false;  // proto3 default
			bool l_has_turn = false;
			std::uint64_t l_turn = 0;
			Reader l_reader(p_bytes);
			std::uint64_t l_field = 0, l_wire = 0;
			while (l_reader.next(l_field, l_wire)) {
				switch (l_field) {
					case field::NODE_ID: l_presence.m_node_id = l_reader.text(l_wire); break;
					case field::ENVIRONMENT_ID: l_presence.m_environment_id = l_reader.text(l_wire); break;
					case field::ENVIRONMENT_NAME: l_presence.m_environment_name = l_reader.text(l_wire); break;
					case field::NAMESPACE: l_presence.m_namespace = l_reader.text(l_wire); break;
					case field::ONLINE: l_presence.m_online = l_reader.uint(l_wire) != 0; break;
					case field::HAS_TURN: l_has_turn = l_reader.uint(l_wire) != 0; break;
					case field::TURN: l_turn = l_reader.uint(l_wire); break;
					case field::TIMESTAMP_MS: l_presence.m_timestamp_ms = l_reader.uint(l_wire); break;
					case field::PRESENCE_KIND:
						l_presence.m_kind = static_cast<PresenceKind>(enum_byte(l_reader.uint(l_wire)));
						break;
					case field::AGENTS: {
						const auto l_entry = l_reader.message(l_wire);
						if (l_reader.error()) {
							break;
						}
						if (l_presence.m_agents.size() >= ENVELOPE_MAX_LIST_ITEMS) {
							l_reader.fail("too many agents in presence");
							break;
						}
						std::string l_id, l_name;
						Reader l_entry_reader(l_entry);
						std::uint64_t l_entry_field = 0, l_entry_wire = 0;
						while (l_entry_reader.next(l_entry_field, l_entry_wire)) {
							switch (l_entry_field) {
								case field::ENTRY_ID: l_id = l_entry_reader.text(l_entry_wire); break;
								case field::ENTRY_NAME: l_name = l_entry_reader.text(l_entry_wire); break;
								default: l_entry_reader.skip(l_entry_wire); break;
							}
						}
						if (l_entry_reader.error()) {
							return *l_entry_reader.error();
						}
						l_presence.m_agents.emplace_back(std::move(l_id), std::move(l_name));
						break;
					}
					default: l_reader.skip(l_wire); break;
				}
			}
			if (l_reader.error()) {
				return *l_reader.error();
			}
			if (l_has_turn) {
				l_presence.m_turn = l_turn;
			}
			return l_presence;
		}

		// Reads an event of the directory
		Result<DirectoryEvent> read_directory(const std::span<const std::uint8_t> p_bytes) {
			DirectoryEvent l_event;
			Reader l_reader(p_bytes);
			std::uint64_t l_field = 0, l_wire = 0;
			while (l_reader.next(l_field, l_wire)) {
				switch (l_field) {
					case field::EVENT:
						l_event.m_event = static_cast<DirectoryEventKind>(enum_byte(l_reader.uint(l_wire)));
						break;
					case field::EVENT_AGENT_ID: l_event.m_agent_id = l_reader.text(l_wire); break;
					case field::EVENT_AGENT_NAME: l_event.m_agent_name = l_reader.text(l_wire); break;
					case field::EVENT_ENVIRONMENT_ID: l_event.m_environment_id = l_reader.text(l_wire); break;
					case field::PREVIOUS_ENVIRONMENT_ID:
						l_event.m_previous_environment_id = l_reader.text(l_wire);
						break;
					default: l_reader.skip(l_wire); break;
				}
			}
			if (l_reader.error()) {
				return *l_reader.error();
			}
			return l_event;
		}

		// A field of what an envelope is and of the stream that carries it; false for another field
		bool read_heading(Reader& p_reader, const std::uint64_t p_field, const std::uint64_t p_wire,
						  Envelope& p_envelope) {
			switch (p_field) {
				case field::VERSION_MAJOR: p_envelope.m_version_major = enum_byte(p_reader.uint(p_wire)); break;
				case field::VERSION_MINOR: p_envelope.m_version_minor = enum_byte(p_reader.uint(p_wire)); break;
				case field::KIND:
					p_envelope.m_kind = static_cast<EnvelopeKind>(enum_byte(p_reader.uint(p_wire)));
					break;
				case field::SENDER_ENVIRONMENT: p_envelope.m_sender_environment = p_reader.text(p_wire); break;
				case field::ORIGIN_ENVIRONMENT: p_envelope.m_origin_environment = p_reader.text(p_wire); break;
				case field::EPOCH: p_envelope.m_epoch = static_cast<std::uint32_t>(p_reader.uint(p_wire)); break;
				case field::STREAM_KIND:
					p_envelope.m_stream_kind = static_cast<StreamKind>(enum_byte(p_reader.uint(p_wire)));
					break;
				case field::STREAM_TARGET: p_envelope.m_stream_target = p_reader.text(p_wire); break;
				case field::SEQUENCE: p_envelope.m_sequence = p_reader.uint(p_wire); break;
				case field::CONVERSATION_ID: p_envelope.m_conversation_id = p_reader.text(p_wire); break;
				case field::PRIORITY: p_envelope.m_priority = static_cast<std::uint32_t>(p_reader.uint(p_wire)); break;
				default: return false;
			}
			return true;
		}

		// A field of the agents an envelope goes from and to; false for another field
		bool read_ends(Reader& p_reader, const std::uint64_t p_field, const std::uint64_t p_wire,
					   Envelope& p_envelope) {
			switch (p_field) {
				case field::SENDER_AGENT: p_envelope.m_sender_agent = p_reader.text(p_wire); break;
				case field::SENDER_NAME: p_envelope.m_sender_name = p_reader.text(p_wire); break;
				case field::TARGET_KIND:
					p_envelope.m_target_kind = static_cast<TargetKind>(enum_byte(p_reader.uint(p_wire)));
					break;
				case field::TARGET_ID: p_envelope.m_target_id = p_reader.text(p_wire); break;
				case field::TARGET_NAME: p_envelope.m_target_name = p_reader.text(p_wire); break;
				case field::FIRST_ONLY: p_envelope.m_first_only = p_reader.uint(p_wire) != 0; break;
				case field::SCOPE: p_envelope.m_scope = static_cast<Scope>(enum_byte(p_reader.uint(p_wire))); break;
				default: return false;
			}
			return true;
		}

		// A payload: the bytes of its message, given to the function that reads them
		template<typename Read>
		Result<void> read_payload(Reader& p_reader, const std::uint64_t p_wire, Envelope& p_envelope,
								  const Read& p_read) {
			const auto l_nested = p_reader.message(p_wire);
			if (p_reader.error()) {
				return {};
			}
			auto l_payload = p_read(l_nested);
			if (!l_payload) {
				return l_payload.error();
			}
			p_envelope.m_payload = std::move(l_payload.value());
			return {};
		}

		// A field of what an envelope carries, or a field unknown here, skipped
		Result<void> read_carried(Reader& p_reader, const std::uint64_t p_field, const std::uint64_t p_wire,
								  Envelope& p_envelope, const std::size_t p_max_bytes, const int p_depth) {
			switch (p_field) {
				case field::CONTENT_ENCODING:
					p_envelope.m_content_encoding = static_cast<ContentEncoding>(enum_byte(p_reader.uint(p_wire)));
					break;
				case field::CONTENT: p_envelope.m_content = p_reader.bytes(p_wire, p_max_bytes); break;
				case field::TRANSFER:
					return read_payload(p_reader, p_wire, p_envelope, [&](const std::span<const std::uint8_t> p_bytes) {
						return read_transfer(p_bytes, p_max_bytes, p_depth);
					});
				case field::CONTROL: return read_payload(p_reader, p_wire, p_envelope, read_control);
				case field::PRESENCE: return read_payload(p_reader, p_wire, p_envelope, read_presence);
				case field::DIRECTORY: return read_payload(p_reader, p_wire, p_envelope, read_directory);
				default: p_reader.skip(p_wire); break;
			}
			return {};
		}

		// One Envelope message (no header). Fields come in any order, the last occurrence wins, unknown
		// fields are skipped; the payload is the last oneof member seen.
		Result<Envelope> read_envelope(const std::span<const std::uint8_t> p_bytes, const std::size_t p_max_bytes,
									   const int p_depth) {
			Envelope l_envelope;
			l_envelope.m_version_major = 0;  // absent means 0 in proto3: refused by the validation
			Reader l_reader(p_bytes);
			std::uint64_t l_field = 0, l_wire = 0;
			while (l_reader.next(l_field, l_wire)) {
				if (read_heading(l_reader, l_field, l_wire, l_envelope) ||
					read_ends(l_reader, l_field, l_wire, l_envelope)) {
					continue;
				}
				if (const auto l_carried = read_carried(l_reader, l_field, l_wire, l_envelope, p_max_bytes, p_depth);
					!l_carried) {
					return l_carried.error();
				}
			}
			if (l_reader.error()) {
				return *l_reader.error();
			}
			if (const auto l_valid = validate_envelope(l_envelope, p_max_bytes); !l_valid) {
				return l_valid.error();
			}
			return l_envelope;
		}

	} // namespace

	Result<std::vector<std::uint8_t>> ProtobufCodec::encode(const Envelope& p_envelope) const {
		std::vector<std::uint8_t> l_out;
		l_out.reserve(128 + p_envelope.m_content.size());
		write_header(l_out, ID, VERSION_MAJOR);
		Writer l_writer(l_out);
		write_envelope(l_writer, p_envelope);
		return l_out;
	}

	Result<Envelope> ProtobufCodec::decode(const std::span<const std::uint8_t> p_bytes,
										   const std::size_t p_max_bytes) const {
		if (p_bytes.size() > p_max_bytes) {
			return make_error(ErrorCategory::Validation, ErrorCode::TooLarge,
							  "envelope larger than the configured maximum");
		}
		const auto l_header = read_header(p_bytes);
		if (!l_header) {
			return l_header.error();
		}
		if (l_header.value().m_codec_id != ID) {
			return make_error(ErrorCategory::Validation, ErrorCode::UnsupportedCodec, "unexpected codec id");
		}
		if (l_header.value().m_version_major != VERSION_MAJOR) {
			return make_error(ErrorCategory::Validation, ErrorCode::UnsupportedVersion,
							  "unsupported protobuf codec version");
		}
		return read_envelope(p_bytes.subspan(ENVELOPE_HEADER_SIZE), p_max_bytes, 0);
	}

} // namespace cam::transport
