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

#include <CPPActressMAS/detail/TestHooks.h>

#include <atomic>

namespace {

	std::atomic<cam::test_hooks::AdapterHook> s_before_serve{nullptr};

} // namespace

void cam::test_hooks::set_before_serve(const AdapterHook p_hook) {
	s_before_serve.store(p_hook);
}

cam::test_hooks::AdapterHook cam::test_hooks::before_serve() {
	return s_before_serve.load();
}
