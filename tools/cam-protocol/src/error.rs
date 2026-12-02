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

//! The errors of the protocol library.

use std::fmt;

/// What went wrong, by kind, so that a caller can react: an invalid envelope is dropped, a timeout is reported.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ErrorKind {
    /// Bytes that are not a valid envelope (truncated, a wrong wire type, an invalid identifier...).
    InvalidEnvelope,
    /// An envelope, a string or a byte array beyond its maximum.
    TooLarge,
    /// An envelope written by another codec than protobuf (its id is in the message).
    UnsupportedCodec,
    /// An envelope or a codec of another major version.
    UnsupportedVersion,
    /// The rendezvous folder or a socket could not be used.
    Io,
    /// No answer before the deadline.
    Timeout,
    /// No environment of that id in the namespace.
    UnknownEnvironment,
    /// Not available on this platform or in this version.
    NotSupported,
    /// A setting that cannot be used (a namespace with forbidden characters).
    InvalidConfiguration,
    /// Several environments match what was asked.
    Ambiguous,
    /// A URL of a network that cannot be read: no scheme, an option of another transport, a value it does not know.
    InvalidUrl,
    /// The peer or the broker of a network does not answer.
    Unreachable,
}

/// An error of the protocol library: its kind and a message in English, for a log or a developer.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Error {
    /// The kind.
    pub kind: ErrorKind,
    /// What happened.
    pub message: String,
}

impl Error {
    /// An error of a kind.
    pub fn new(kind: ErrorKind, message: impl Into<String>) -> Self {
        Self { kind, message: message.into() }
    }

    /// An invalid envelope.
    pub fn invalid(message: impl Into<String>) -> Self {
        Self::new(ErrorKind::InvalidEnvelope, message)
    }

    /// Something too large.
    pub fn too_large(message: impl Into<String>) -> Self {
        Self::new(ErrorKind::TooLarge, message)
    }

    /// A failure of the system (a folder, a socket).
    pub fn io(context: &str, error: &std::io::Error) -> Self {
        Self::new(ErrorKind::Io, format!("{context}: {error}"))
    }
}

impl fmt::Display for Error {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter.write_str(&self.message)
    }
}

impl std::error::Error for Error {}

/// The result of the protocol library.
pub type Result<T> = std::result::Result<T, Error>;
