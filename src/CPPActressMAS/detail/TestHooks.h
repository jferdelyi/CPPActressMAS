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

namespace cam::test_hooks {

	/**
	 * A function called with the name of an adapter.
	 **/
	using AdapterHook = void (*)(const std::string& p_name);

	/**
	 * Set the function that Member::serve_adapters() calls on the serving thread for each adapter that has messages,
	 * once they left its inbox and before the adapter is locked to receive them (a test detaches the adapter there).
	 * For the tests only: without one, nothing is called.
	 * @param p_hook The function, or nullptr
	 **/
	void set_before_serve(AdapterHook p_hook);

	/**
	 * The function set by set_before_serve().
	 * @return The function, or nullptr
	 **/
	[[nodiscard]] AdapterHook before_serve();

} // namespace cam::test_hooks
