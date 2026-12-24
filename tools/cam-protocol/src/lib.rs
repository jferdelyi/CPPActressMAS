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
//! the presence of an environment, the machine bus between the processes of one machine, the requests and a client of
//! the administration channel (docs/ADMIN.md), its actions said in French or English, and the checks of a namespace
//! (doctor).

#![forbid(unsafe_code)]

pub mod action;
#[cfg(any(unix, windows))]
pub mod admin;
#[cfg(any(unix, windows))]
pub mod doctor;
pub mod envelope;
pub mod error;
pub mod identity;
pub mod lang;
#[cfg(any(unix, windows))]
pub mod link;
#[cfg(any(unix, windows))]
pub mod machine_bus;
#[cfg(any(unix, windows))]
pub mod mqtt_link;
#[cfg(any(unix, windows))]
pub mod network;
pub mod protobuf;
pub mod request;
#[cfg(any(unix, windows))]
pub mod zenoh_link;

pub use error::{Error, ErrorKind, Result};

#[cfg(test)]
#[path = "../../support/temporary_folder.rs"]
mod temporary_folder;
