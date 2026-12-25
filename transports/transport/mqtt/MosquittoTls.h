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

#include <string>

#include <mosquitto.h>

#include <CPPActressMAS/transport/Types.h>

/**
 * Transports of CPPActressMAS.
 **/
namespace cam::transport::detail {

	/**
	 * A connection to a broker over TLS, for the MQTT transport and the MQTT adapter alike.
	 **/
	struct TlsSettings {
		/**
		 * File of the authority that signed the certificate of the broker (PEM); empty: the authorities of the system.
		 **/
		std::string m_ca_file{};

		/**
		 * Certificate of the client (PEM); empty: none.
		 **/
		std::string m_certificate_file{};

		/**
		 * Key of that certificate (PEM); empty: none.
		 **/
		std::string m_key_file{};

		/**
		 * Check the certificate of the broker and its name.
		 **/
		bool m_verify_peer = true;
	};

	/**
	 * Gives a client its authorities, its certificate and the checks of its connection, before it connects. SIGPIPE is
	 * ignored from then on, unless the application handles it.
	 *
	 * @param p_handle The client
	 * @param p_settings The files and the checks
	 * @return Success, or why the settings are refused
	 **/
	[[nodiscard]] Result<void> configure_tls(struct mosquitto* p_handle, const TlsSettings& p_settings);

	/**
	 * The error of a call to libmosquitto, with the error of the system when the library only says "errno".
	 *
	 * @param p_what What failed
	 * @param p_rc The code of libmosquitto
	 * @return The error, its native code p_rc
	 **/
	[[nodiscard]] Error library_error(const std::string& p_what, int p_rc);

} // namespace cam::transport::detail
