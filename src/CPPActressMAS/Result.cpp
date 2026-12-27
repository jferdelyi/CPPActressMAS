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

#include <CPPActressMAS/Result.h>

#include <array>

namespace cam {

	const char* to_string(const TransportEvent p_event) {
		switch (p_event) {
			case TransportEvent::Connected: return "connected";
			case TransportEvent::Disconnected: return "disconnected";
			case TransportEvent::Reconnected: return "reconnected";
			case TransportEvent::Error:
			default: return "error";
		}
	}

	const char* to_string(const ErrorCode p_code) {
		// In the order of ErrorCode
		static constexpr std::array NAMES{
			"none",
			"not connected",
			"already connected",
			"not attached",
			"unknown destination",
			"too large",
			"outbox full",
			"inbox full",
			"invalid target",
			"invalid envelope",
			"unsupported codec",
			"unsupported version",
			"timeout",
			"transport failure",
			"unknown agent type",
			"invalid configuration",
			"not supported",
			"agent in transit",
			"cancelled",
			"already exists",
		};
		static_assert(NAMES.size() == static_cast<std::size_t>(ErrorCode::AlreadyExists) + 1);
		const auto l_place = static_cast<std::size_t>(p_code);
		return l_place < NAMES.size() ? NAMES[l_place] : "unknown";
	}

} // namespace cam
