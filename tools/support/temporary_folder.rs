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

//! The folder of a test, included by the tests and the examples of every tool (`#[path]`).

use std::io::ErrorKind;
use std::ops::Deref;
use std::path::{Path, PathBuf};

/// A folder of a test alone: empty when the test starts, closed to the other users (the machine bus refuses a parent
/// they may write in, whatever the umask), and gone when the test ends, passed or not.
pub struct TemporaryFolder(PathBuf);

impl TemporaryFolder {
    /// The folder at this path, created; what an earlier run left there is removed first.
    pub fn new(path: PathBuf) -> Self {
        remove(&path).unwrap_or_else(|error| panic!("cannot remove what was left in {}: {error}", path.display()));
        create(&path).unwrap_or_else(|error| panic!("cannot create {}: {error}", path.display()));
        Self(path)
    }
}

impl Deref for TemporaryFolder {
    type Target = PathBuf;

    fn deref(&self) -> &PathBuf {
        &self.0
    }
}

impl AsRef<Path> for TemporaryFolder {
    fn as_ref(&self) -> &Path {
        &self.0
    }
}

impl Drop for TemporaryFolder {
    fn drop(&mut self) {
        // Said, never a panic: the test may already be failing
        if let Err(error) = remove(&self.0) {
            eprintln!("cannot remove the folder of the test, {}: {error}", self.0.display());
        }
    }
}

/// Creates a folder and its parents, closed to the other users (under Windows, the temporary folder of the user is).
fn create(path: &Path) -> std::io::Result<()> {
    let mut builder = std::fs::DirBuilder::new();
    builder.recursive(true);
    #[cfg(unix)]
    std::os::unix::fs::DirBuilderExt::mode(&mut builder, 0o700);
    builder.create(path)
}

/// Removes a folder with what it holds; one that does not exist is no error.
fn remove(path: &Path) -> std::io::Result<()> {
    match std::fs::remove_dir_all(path) {
        Err(error) if error.kind() != ErrorKind::NotFound => Err(error),
        _ => Ok(()),
    }
}
