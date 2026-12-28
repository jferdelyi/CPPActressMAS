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

//! The certificates of the tests of the encrypted links, made in a folder of the test by tests/tools/certificates.sh.

use std::path::Path;
use std::process::Command;

/// Makes them: ca, member, elsewhere, expired, other-ca and stranger, each `<name>.crt` beside its `<name>.key`.
pub fn make(folder: &Path) {
    let script = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/tools/certificates.sh");
    let output = Command::new("bash").arg(script).arg(folder).output().expect("bash runs");
    assert!(output.status.success(), "{}", String::from_utf8_lossy(&output.stderr));
}

/// The query of a zenoh URL with the certificate of a name, signed by the authority of the system or not.
pub fn query(folder: &Path, name: &str) -> String {
    let folder = folder.display();
    format!("ca={folder}/ca.crt&cert={folder}/{name}.crt&key={folder}/{name}.key")
}
