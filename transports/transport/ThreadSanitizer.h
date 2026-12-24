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

#if defined(__SANITIZE_THREAD__)
#define CAM_THREAD_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define CAM_THREAD_SANITIZER 1
#endif
#endif

#if defined(CAM_THREAD_SANITIZER)
extern "C" void __tsan_acquire(void* p_address);
extern "C" void __tsan_release(void* p_address);
#endif

/**
 * Transports of CPPActressMAS.
 **/
namespace cam::transport::detail {

	/**
	 * Tells ThreadSanitizer an order that it cannot see: what a thread did before this call happens before what another
	 * one does after thread_sanitizer_acquire on the same address. Compiles to nothing without the sanitizer.
	 *
	 * @param p_sync An address that stands for the order; its value is neither read nor written
	 **/
	inline void thread_sanitizer_release([[maybe_unused]] void* p_sync) {
#if defined(CAM_THREAD_SANITIZER)
		__tsan_release(p_sync);
#endif
	}

	/**
	 * The other side of thread_sanitizer_release.
	 *
	 * @param p_sync The address given to thread_sanitizer_release
	 **/
	inline void thread_sanitizer_acquire([[maybe_unused]] void* p_sync) {
#if defined(CAM_THREAD_SANITIZER)
		__tsan_acquire(p_sync);
#endif
	}

} // namespace cam::transport::detail
