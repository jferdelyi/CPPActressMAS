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

#include <CPPActressMAS/transport/Types.h>

namespace cam::transport::detail {

	/**
	 * Whether a configuration names a file of a certificate: its transport is then encrypted, or refuses to open.
	 * @param p_config The configuration of the transport
	 * @return True if one of the three files is named
	 **/
	[[nodiscard]] inline bool has_certificates(const TransportConfig& p_config) {
		return !p_config.m_ca_file.empty() || !p_config.m_certificate_file.empty() || !p_config.m_key_file.empty();
	}

} // namespace cam::transport::detail
