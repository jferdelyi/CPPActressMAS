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
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/detail/RecyclingAllocator.hpp>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * The JSON values of the messages and of the saved states.
	 **/
	using json = nlohmann::json;

	/**
	 * Encoding of a message content on the wire: Raw for opaque bytes, Text for UTF-8 text, Json for
	 * JSON text, the others for the binary encodings of a JSON value. A local message is never encoded.
	 * The values are those of the wire (ContentEncoding of envelope.proto): their order never changes.
	 **/
	enum class ContentEncoding : std::uint8_t { Raw, BjData, Bson, Cbor, MessagePack, Ubjson, Text, Json };

	/**
	 * What a message carries.
	 **/
	enum class ContentKind : std::uint8_t { None, Text, Json, Bytes };

	/**
	 * Immutable text shared between messages, like a C# string: sending it to many agents, or many times, copies a
	 * pointer instead of the characters. Optional: a std::string or a literal is sent as before.
	 **/
	class Text final {
	private:
		/**
		 * The characters, shared.
		 **/
		std::shared_ptr<const std::string> m_text;

	public:
		/**
		 * Text from its characters.
		 * @param p_text The characters
		 **/
		explicit Text(std::string p_text);

		/**
		 * Text from a C string.
		 * @param p_text The characters (null gives an empty text)
		 **/
		explicit Text(const char* p_text);

		/**
		 * The characters.
		 * @return The characters
		 * @snippet usages/message.cpp content
		 **/
		[[nodiscard]] const std::string& str() const noexcept { return *m_text; }
	};

	/**
	 * Content of a message: nothing, UTF-8 text, an immutable JSON value shared between the receivers of
	 * a broadcast, opaque bytes, or a shared text (read as text: kind() Text, as_text()).
	 **/
	using MessageContent =
		std::variant<std::monostate, std::string, std::shared_ptr<const json>, std::vector<std::uint8_t>, Text>;

	/**
	 * What a message can carry: a text, bytes, a content already made, or any value that converts to JSON.
	 **/
	template<typename C>
	concept ConceptContent =
		std::same_as<std::remove_cvref_t<C>, MessageContent> || std::same_as<std::remove_cvref_t<C>, Text> ||
		std::same_as<std::remove_cvref_t<C>, std::shared_ptr<const json>> || std::convertible_to<C, std::string> ||
		std::constructible_from<json, C>;

	/**
	 * What a send or a question takes: a text, a JSON value (or a type with its to_json(), or a list in braces), bytes
	 * (std::vector<std::uint8_t>) or a shared Text. Made from any of them where it is given; a value given away is moved.
	 **/
	class Content final {
	private:
		/**
		 * The content of the message.
		 **/
		MessageContent m_value;

		// Those that send it
		friend class Agent;
		friend class Client;
		friend class Environment;
		friend class Member;

		/**
		 * A JSON value as the content of a message, shared read-only by its receivers.
		 * @param p_value The value
		 * @return The content
		 **/
		static MessageContent of_json(json p_value);

		/**
		 * A value as the content of a message.
		 * @param p_value The value
		 * @return The content
		 **/
		template<typename C> static MessageContent of(C&& p_value) {
			using Value = std::remove_cvref_t<C>;
			if constexpr (std::same_as<Value, json>) {
				return of_json(std::forward<C>(p_value));
			} else if constexpr (std::same_as<Value, MessageContent>) {
				return std::forward<C>(p_value);
			} else if constexpr (std::same_as<Value, Text> || std::same_as<Value, std::vector<std::uint8_t>> ||
								 std::same_as<Value, std::shared_ptr<const json>>) {
				return MessageContent(std::forward<C>(p_value));
			} else if constexpr (std::convertible_to<C, const char*>) {
				const char* const l_text = p_value;
				return MessageContent(std::string(l_text ? l_text : ""));
			} else if constexpr (std::same_as<Value, std::string_view>) {
				return MessageContent(std::string(p_value));
			} else if constexpr (std::convertible_to<C, std::string>) {
				return MessageContent(std::string(std::forward<C>(p_value)));
			} else {
				return of_json(json(std::forward<C>(p_value)));
			}
		}

		/**
		 * Give the content away.
		 * @return The content of the message
		 **/
		[[nodiscard]] MessageContent&& take() && { return std::move(m_value); }

	public:
		/**
		 * Nothing: a message without content.
		 **/
		Content() = default;

		/**
		 * Any content.
		 * @param p_value The value
		 * @snippet usages/message.cpp contents
		 **/
		template<typename C>
			requires(!std::same_as<std::remove_cvref_t<C>, Content> && ConceptContent<C>)
		Content(C&& p_value) : m_value(of(std::forward<C>(p_value))) {}  // NOLINT(google-explicit-constructor)

		/**
		 * A JSON value from a list in braces, as json does.
		 * @param p_values The list
		 **/
		Content(json::initializer_list_t p_values) : m_value(of_json(json(p_values))) {}
	};

	class Environment;
	class Member;
	class MessagePointer;

	/**
	 * A message that the agents use to communicate. In an agent-based system, the
	 * communication between the agents is exclusively performed by exchanging
	 * messages. The content stays typed as long as the message is local; the
	 * transport encodes it once when it crosses the network.
	 **/
	class Message final {
		friend Environment;
		friend MessagePointer;

	protected:
		/**
		 * An Origin, kept.
		 **/
		struct Provenance {
			/**
			 * The environment of the sender, empty for a local message.
			 **/
			std::string m_environment;

			/**
			 * The conversation, empty for none.
			 **/
			std::string m_conversation_id;
		};

		/**
		 * Number of MessagePointer sharing the message, atomic: a message is often dropped by another thread than the
		 * one that built it.
		 **/
		mutable std::atomic<std::uint32_t> m_references{0};

		/**
		 * Sender.
		 **/
		AgentId m_sender;

		/**
		 * Name of the sender, copied from it (a short name stays inside the string: no allocation, nothing shared
		 * between threads); empty when unknown (a message built by hand, or sent from outside the agents).
		 **/
		std::string m_sender_name;

		/**
		 * Where the message comes from and the exchange it belongs to; null for a local message of no conversation
		 * (allocated when needed only: most messages stay small).
		 **/
		std::unique_ptr<const Provenance> m_provenance;

		/**
		 * Receiver.
		 **/
		AgentId m_receiver;

		/**
		 * Content.
		 **/
		MessageContent m_content;

	public:
		/**
		 * What accompanies a message to its receiver, pointed at: two registers for each message, and nothing copied for
		 * one that has neither.
		 **/
		struct Origin {
			/**
			 * A local message of no conversation.
			 **/
			Origin() = default;

			/**
			 * A message from an environment. Both live as long as this does.
			 * @param p_environment The environment of the sender when the message came through the transport, else empty
			 * @param p_conversation_id The conversation, empty for none
			 **/
			Origin(const std::string& p_environment, const std::string& p_conversation_id) :
					m_environment(p_environment.empty() ? nullptr : &p_environment),
					m_conversation_id(p_conversation_id.empty() ? nullptr : &p_conversation_id) {}

			/**
			 * The environment of the sender, null for a local message.
			 **/
			const std::string* m_environment = nullptr;

			/**
			 * The conversation (SendOptions::m_conversation_id), null for none.
			 **/
			const std::string* m_conversation_id = nullptr;
		};

		/**
		 * Key of the constructor kept for the member of the namespace of the environment (detail/Member.h): only it can
		 * make one.
		 **/
		class Key final {
			friend Member;

			/**
			 * Only the member of the namespace builds a key.
			 **/
			Key() = default;
		};

		/**
		 * Message built by the environment: identifiers copied once, content moved in.
		 * @param p_key Key of the member of the namespace.
		 * @param p_sender Sender.
		 * @param p_sender_name Name of the sender, copied; empty when unknown.
		 * @param p_receiver Receiver.
		 * @param p_content Content.
		 * @param p_origin Environment of the sender when the message came through the transport, and its conversation.
		 **/
		Message(Key p_key, const AgentId& p_sender, const std::string& p_sender_name, const AgentId& p_receiver,
				MessageContent&& p_content, Origin p_origin);

		/**
		 * Message carrying a JSON value.
		 * @param p_sender Sender.
		 * @param p_receiver Receiver.
		 * @param p_message JSON value.
		 **/
		Message(AgentId p_sender, AgentId p_receiver, const json& p_message);

		/**
		 * Message carrying a JSON value already shared.
		 * @param p_sender Sender.
		 * @param p_receiver Receiver.
		 * @param p_message Shared JSON value.
		 **/
		Message(AgentId p_sender, AgentId p_receiver, std::shared_ptr<const json> p_message);

		/**
		 * Message carrying text.
		 * @param p_sender Sender.
		 * @param p_receiver Receiver.
		 * @param p_text UTF-8 text.
		 **/
		Message(AgentId p_sender, AgentId p_receiver, std::string p_text);

		/**
		 * Message carrying opaque bytes.
		 * @param p_sender Sender.
		 * @param p_receiver Receiver.
		 * @param p_message Bytes (may be null when the length is 0).
		 * @param p_length Number of bytes.
		 **/
		Message(AgentId p_sender, AgentId p_receiver, const uint8_t* p_message, const size_t& p_length);

		/**
		 * Message carrying any content.
		 * @param p_sender Sender.
		 * @param p_receiver Receiver.
		 * @param p_content Content.
		 **/
		Message(AgentId p_sender, AgentId p_receiver, MessageContent p_content);

		/**
		 * Empty message: no sender, no receiver, no content.
		 **/
		Message();

		/**
		 * Nothing to delete.
		 **/
		/*virtual*/ ~Message() = default;

		/**
		 * Get sender.
		 * @return Sender.
		 * @snippet 02-messages/main.cpp reply
		 * @snippet 09-network/main.cpp pong
		 **/
		[[nodiscard]] const AgentId& sender() const { return m_sender; }

		/**
		 * Get the name of the sender, as the C# Message.Sender: kept by the message, even once the sender is removed
		 * or when it lives in another environment; empty when unknown (a message built by hand, or sent from outside
		 * the agents).
		 * @return Sender name or empty
		 * @snippet 02-messages/main.cpp reply
		 * @snippet 12-contract-net/main.cpp manager
		 **/
		[[nodiscard]] const std::string& sender_name() const { return m_sender_name; }

		/**
		 * Get receiver.
		 * @return Receiver.
		 * @snippet usages/message.cpp address
		 **/
		[[nodiscard]] const AgentId& receiver() const { return m_receiver; }

		/**
		 * Get the environment of the sender: empty for a local message, the id of the origin environment
		 * for a message received through the transport.
		 * @return Environment id or empty
		 * @snippet usages/message.cpp address
		 **/
		[[nodiscard]] const std::string& sender_environment() const;

		/**
		 * The conversation the sender put the message in (SendOptions::m_conversation_id), as ConversationId of the C#.
		 * @return The conversation, empty when there is none
		 * @snippet usages/message.cpp conversation
		 **/
		[[nodiscard]] const std::string& conversation_id() const;

		/**
		 * Kind of content carried.
		 * @return The kind
		 * @snippet usages/message.cpp kind
		 **/
		[[nodiscard]] ContentKind kind() const;

		/**
		 * The content as it was given.
		 * @return The content
		 * @snippet usages/message.cpp content
		 **/
		[[nodiscard]] const MessageContent& content() const { return m_content; }

		/**
		 * Text content; empty when the message carries something else (see kind()).
		 * @return The text
		 * @snippet 02-messages/main.cpp reply
		 **/
		[[nodiscard]] const std::string& as_text() const;

		/**
		 * JSON content; null when the message carries something else (see kind()).
		 * @return The JSON value
		 * @snippet 04-objects/main.cpp read
		 **/
		[[nodiscard]] const json& as_json() const;

		/**
		 * Bytes content; empty when the message carries something else (see kind()).
		 * @return The bytes
		 * @snippet usages/message.cpp kind
		 **/
		[[nodiscard]] const std::vector<std::uint8_t>& as_bytes() const;

		/**
		 * Get the content as a JSON value: the value itself, a JSON string for text and for bytes, null
		 * for an empty message.
		 * @return message JSON
		 * @snippet usages/message.cpp text
		 **/
		[[nodiscard]] json to_json() const;

		/**
		 * Format message to string: the text itself, the JSON dump, the bytes as characters.
		 * @return string message
		 * @snippet usages/message.cpp text
		 **/
		[[nodiscard]] std::string to_string() const;

		/**
		 * Format message: sender and receiver ids (Agent::format gives their names, as the C#).
		 * @return string formated message
		 * @snippet usages/message.cpp text
		 **/
		[[nodiscard]] /*virtual*/ std::string format() const;

		/**
		 * As Parse(out action, out List<string> parameters) of the C#: the content split at every white
		 * space (Unicode, as String.Split() without argument), empty words kept; the first word is the action.
		 * @return The action and the other words
		 * @snippet usages/message.cpp parse
		 **/
		[[nodiscard]] std::pair<std::string, std::vector<std::string>> parse() const;

		/**
		 * As Parse(out action, out string parameters) of the C#: the action and the other words joined by single spaces.
		 * @return The action and the rest
		 * @snippet usages/message.cpp parse
		 **/
		[[nodiscard]] std::pair<std::string, std::string> parse_rest() const;

		/**
		 * As Parse1P(out action, out parameter) of the C#: the action and the second word.
		 * @return The action and the parameter
		 * @throw std::out_of_range If the content has a single word (IndexOutOfRangeException in C#)
		 * @snippet usages/message.cpp parse
		 **/
		[[nodiscard]] std::pair<std::string, std::string> parse_one() const;

		/**
		 * Not copied.
		 **/
		Message(const Message&) = delete;

		/**
		 * Not copied.
		 **/
		Message& operator=(const Message&) = delete;

		/**
		 * Memory of a message built on the heap, from the free blocks of the current thread.
		 * @param p_size Size of the message
		 * @return The memory
		 **/
		static void* operator new(std::size_t p_size);

		/**
		 * Give the memory of a message back to the free blocks of the current thread.
		 * @param p_pointer The memory
		 **/
		static void operator delete(void* p_pointer) noexcept;
	};

	/**
	 * Shared pointer to a message, the counter inside the message: a copy changes one atomic counter, and the
	 * message with its counter is one block, recycled per thread. Only the environment makes one; an agent receives,
	 * copies, keeps and drops them.
	 **/
	class MessagePointer final {
		friend Member;

	private:
		/**
		 * The message, or null.
		 **/
		const Message* m_message = nullptr;

		/**
		 * Own a message just built on the heap, not shared yet (environment only): its counter is set, not incremented.
		 * @param p_message The message
		 **/
		explicit MessagePointer(const Message* p_message) noexcept : m_message(p_message) {
			if (m_message) {
				m_message->m_references.store(1, std::memory_order_relaxed);
			}
		}

		/**
		 * Share the message of another pointer.
		 **/
		void share() const noexcept {
			if (m_message) {
				m_message->m_references.fetch_add(1, std::memory_order_relaxed);
			}
		}

		/**
		 * Delete a message, for its last pointer. In one place: its content may be of any type, too much code for every
		 * agent that receives.
		 * @param p_message The message
		 **/
		static void destroy(const Message* p_message) noexcept;

		/**
		 * Drop the share of this pointer: the last one deletes the message. A sole owner (counter at 1) cannot be
		 * raced, since no other pointer exists to copy it: it deletes without an atomic decrement.
		 **/
		void release() noexcept {
			if (!m_message) {
				return;
			}
			if (m_message->m_references.load(std::memory_order_acquire) == 1 ||
				m_message->m_references.fetch_sub(1, std::memory_order_acq_rel) == 1) {
				destroy(m_message);
			}
		}

	public:
		/**
		 * Null pointer.
		 **/
		MessagePointer() noexcept = default;

		/**
		 * Null pointer.
		 **/
		MessagePointer(std::nullptr_t) noexcept {}

		/**
		 * Share the message of another pointer.
		 * @param p_other The other pointer
		 **/
		MessagePointer(const MessagePointer& p_other) noexcept : m_message(p_other.m_message) { share(); }

		/**
		 * Take the message of another pointer, which becomes null.
		 * @param p_other The other pointer
		 **/
		MessagePointer(MessagePointer&& p_other) noexcept : m_message(std::exchange(p_other.m_message, nullptr)) {}

		/**
		 * Share the message of another pointer.
		 * @param p_other The other pointer
		 * @return This pointer
		 **/
		MessagePointer& operator=(const MessagePointer& p_other) noexcept {
			MessagePointer(p_other).swap(*this);
			return *this;
		}

		/**
		 * Take the message of another pointer, which becomes null.
		 * @param p_other The other pointer
		 * @return This pointer
		 **/
		MessagePointer& operator=(MessagePointer&& p_other) noexcept {
			MessagePointer(std::move(p_other)).swap(*this);
			return *this;
		}

		/**
		 * Drop the share of this pointer.
		 **/
		~MessagePointer() { release(); }

		/**
		 * Exchange the messages of two pointers.
		 * @param p_other The other pointer
		 * @snippet usages/message.cpp pointer
		 **/
		void swap(MessagePointer& p_other) noexcept { std::swap(m_message, p_other.m_message); }

		/**
		 * Drop the share of this pointer, which becomes null.
		 * @snippet usages/message.cpp pointer
		 **/
		void reset() noexcept {
			release();
			m_message = nullptr;
		}

		/**
		 * The message.
		 * @return The message, or null
		 * @snippet usages/message.cpp get
		 **/
		[[nodiscard]] const Message* get() const noexcept { return m_message; }

		/**
		 * The message.
		 * @return The message
		 **/
		const Message* operator->() const noexcept { return m_message; }

		/**
		 * The message.
		 * @return The message
		 **/
		const Message& operator*() const noexcept { return *m_message; }

		/**
		 * True if the pointer has a message.
		 * @return True if not null
		 **/
		explicit operator bool() const noexcept { return m_message != nullptr; }

		/**
		 * True if both pointers share the same message.
		 * @param p_left A pointer
		 * @param p_right Another pointer
		 * @return True if the same message
		 **/
		friend bool operator==(const MessagePointer& p_left, const MessagePointer& p_right) noexcept {
			return p_left.m_message == p_right.m_message;
		}

		/**
		 * True if the pointer is null.
		 * @param p_pointer A pointer
		 * @return True if null
		 **/
		friend bool operator==(const MessagePointer& p_pointer, std::nullptr_t) noexcept {
			return p_pointer.m_message == nullptr;
		}
	};
} // namespace cam
