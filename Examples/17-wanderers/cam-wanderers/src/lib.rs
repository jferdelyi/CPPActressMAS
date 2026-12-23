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

//! The window of the example 17-wanderers of CPPActressMAS: it draws the environments of a running system as zones and their
//! agents as dots at the place they publish, and moves an agent dragged to another zone. It runs no agent: it is a client
//! of the namespace, as the console, which reads and acts through the administration channel (docs/ADMIN.md); the
//! agents are C++, in a program such as the example Wanderers beside it.

#![forbid(unsafe_code)]

pub mod app;
pub mod scenario;
pub mod scene;
