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
 * A function that the compiler keeps out of its callers: the rare part of one that runs many times a turn, which stays
 * short without it. It changes no result, and means nothing on an unknown compiler.
 **/
#if defined(_MSC_VER) && !defined(__clang__)
#define CAM_KEPT_APART __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define CAM_KEPT_APART __attribute__((noinline))
#else
#define CAM_KEPT_APART
#endif
