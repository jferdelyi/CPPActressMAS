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

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

/**
 * CPPActressMAS: the value of an operation, or its error.
 **/
namespace cam {

	/**
	 * Events of the connection of a transport, delivered to the environments at the turn boundary.
	 **/
	enum class TransportEvent : std::uint8_t { Connected, Disconnected, Reconnected, Error };

	/**
	 * Name of a transport event.
	 * @param p_event The event
	 * @return Its name
	 * @snippet usages/environment_network.cpp handlers
	 **/
	[[nodiscard]] const char* to_string(TransportEvent p_event);

	/**
	 * Error categories.
	 **/
	enum class ErrorCategory : std::uint8_t { Transport, Validation, Routing, Capacity, State };

	/**
	 * Error codes.
	 **/
	enum class ErrorCode : std::uint8_t {
		None,
		NotConnected,
		AlreadyConnected,
		NotAttached,
		UnknownDestination,
		TooLarge,
		OutboxFull,
		InboxFull,
		InvalidTarget,
		InvalidEnvelope,
		UnsupportedCodec,
		UnsupportedVersion,
		Timeout,
		TransportFailure,
		UnknownAgentType,
		InvalidConfiguration,
		NotSupported,
		InTransit,
		Cancelled,
		AlreadyExists
	};

	/**
	 * Error value: category, code, message and the native code of the transport, if any.
	 **/
	struct Error {
		/**
		 * Category of the error.
		 **/
		ErrorCategory m_category = ErrorCategory::State;

		/**
		 * Code of the error.
		 **/
		ErrorCode m_code = ErrorCode::None;

		/**
		 * Readable description.
		 **/
		std::string m_message;

		/**
		 * Native code of the transport library, 0 if none.
		 **/
		int m_native = 0;
	};

	/**
	 * Exception carrying a transport error, thrown where no Result can be returned: Environment::start() when the URL
	 * of its configuration does not connect.
	 **/
	struct TransportError final : std::runtime_error {
		/**
		 * The error.
		 **/
		Error m_error;

		/**
		 * Create the exception of an error.
		 * @param p_error The error
		 **/
		explicit TransportError(Error p_error) : std::runtime_error(p_error.m_message), m_error(std::move(p_error)) {}
	};

	/**
	 * Name of an error code.
	 * @param p_code The code
	 * @return Its name
	 * @snippet usages/transport_types.cpp result
	 **/
	[[nodiscard]] const char* to_string(ErrorCode p_code);

	/**
	 * Result of an operation: a value or an error (no exception crosses the transport layer).
	 **/
	template<typename T> class Result final {
	private:
		/**
		 * The value, or the error.
		 **/
		std::variant<T, Error> m_value;

	public:
		/**
		 * Create a successful result.
		 * @param p_value The value
		 **/
		Result(T p_value) : m_value(std::move(p_value)) {}  // NOLINT(google-explicit-constructor)

		/**
		 * Create a failed result.
		 * @param p_error The error
		 **/
		Result(Error p_error) : m_value(std::move(p_error)) {}  // NOLINT(google-explicit-constructor)

		/**
		 * True if the operation succeeded.
		 * @return True if there is a value
		 * @snippet usages/transport_types.cpp result
		 **/
		[[nodiscard]] bool has_value() const { return std::holds_alternative<T>(m_value); }

		/**
		 * True if the operation succeeded.
		 * @return has_value()
		 **/
		explicit operator bool() const { return has_value(); }

		/**
		 * The value; the result must have one.
		 * @return The value
		 * @snippet usages/transport_types.cpp result
		 **/
		[[nodiscard]] T& value() { return std::get<T>(m_value); }

		/**
		 * The value; the result must have one.
		 * @return The value
		 **/
		[[nodiscard]] const T& value() const { return std::get<T>(m_value); }

		/**
		 * The error; the result must have one.
		 * @return The error
		 * @snippet usages/transport_types.cpp result
		 **/
		[[nodiscard]] const Error& error() const { return std::get<Error>(m_value); }
	};

	/**
	 * Result without value: success or an error.
	 **/
	template<> class Result<void> final {
	private:
		/**
		 * The error, empty on success.
		 **/
		std::optional<Error> m_error;

	public:
		/**
		 * Create a successful result.
		 **/
		Result() = default;

		/**
		 * Create a failed result.
		 * @param p_error The error
		 **/
		Result(Error p_error) : m_error(std::move(p_error)) {}  // NOLINT(google-explicit-constructor)

		/**
		 * True if the operation succeeded.
		 * @return True if there is no error
		 * @snippet usages/transport_types.cpp errors
		 **/
		[[nodiscard]] bool has_value() const { return !m_error.has_value(); }

		/**
		 * True if the operation succeeded.
		 * @return has_value()
		 **/
		explicit operator bool() const { return has_value(); }

		/**
		 * The error; the result must have one.
		 * @return The error
		 * @snippet usages/transport_types.cpp errors
		 **/
		[[nodiscard]] const Error& error() const { return m_error.value(); }
	};

	/**
	 * Build an error.
	 * @param p_category The category
	 * @param p_code The code
	 * @param p_message The message
	 * @param p_native The native code, if any
	 * @return The error
	 * @snippet usages/transport_types.cpp result
	 **/
	inline Error make_error(const ErrorCategory p_category, const ErrorCode p_code, std::string p_message,
							const int p_native = 0) {
		return Error{p_category, p_code, std::move(p_message), p_native};
	}

} // namespace cam
