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

#include <mosquitto.h>

/**
 * Transports of CPPActressMAS.
 **/
namespace cam::transport::detail {

	/**
	 * libmosquitto, initialised once per process and released at exit, for the MQTT transport and the MQTT adapter alike:
	 * mosquitto_lib_init counts its calls but is not thread-safe, a static of a function is.
	 **/
	inline void ensure_mosquitto_library() {
		static const struct Library {
			Library() { mosquitto_lib_init(); }
			~Library() { mosquitto_lib_cleanup(); }
		} s_library;
		(void) s_library;
	}

} // namespace cam::transport::detail
