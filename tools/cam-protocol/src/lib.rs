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

//! The wire protocol of CPPActressMAS for clients in Rust (docs/PROTOCOL.md): the envelope and its protobuf codec,
//! the presence of an environment, the machine bus between the processes of one machine, and a client of the
//! administration channel (docs/ADMIN.md).

#![forbid(unsafe_code)]

#[cfg(unix)]
pub mod admin;
pub mod envelope;
pub mod error;
pub mod identity;
#[cfg(unix)]
pub mod machine_bus;
pub mod protobuf;

pub use error::{Error, ErrorKind, Result};
