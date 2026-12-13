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

/**
 * CPPActressMAS transports: the network transports of this build in one call. Link CPPActressMAS_transports and call
 * enable_all() once before the first connect: each transport library built (ActressMAS, MQTT, Zenoh) registers its
 * schemes (transport/Facade.h, register_scheme). A build without network transport registers nothing: the loopback is
 * always there.
 **/
namespace cam::transports {

	/**
	 * Register the schemes of every transport of this build; calling it again is harmless.
	 **/
	void enable_all();

} // namespace cam::transports
