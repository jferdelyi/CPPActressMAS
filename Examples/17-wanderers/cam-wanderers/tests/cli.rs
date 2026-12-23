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

//! The command line of `cam-wanderers` as a user runs it: a line badly written is said in English, or in French with
//! `--lang fr`, and ends with the code 2; the help is in English unless French is asked. No window opens.

use std::process::Command;

/// What the program writes, on its output then on its errors, and its exit code.
fn run(arguments: &[&str]) -> (String, String, i32) {
    let output = Command::new(env!("CARGO_BIN_EXE_cam-wanderers")).args(arguments).output().expect("cam-wanderers runs");
    (String::from_utf8_lossy(&output.stdout).into_owned(), String::from_utf8_lossy(&output.stderr).into_owned(), output.status.code().unwrap_or(-1))
}

#[test]
fn a_line_badly_written_is_said_in_english_unless_french_is_asked() {
    let (_, said, code) = run(&["--bogus"]);
    assert_eq!(code, 2, "{said}");
    assert!(said.starts_with("cam-wanderers: unknown option: --bogus"), "{said}");
    let (_, said, code) = run(&["--lang", "fr", "--bogus"]);
    assert_eq!(code, 2, "{said}");
    assert!(said.starts_with("cam-wanderers : option inconnue : --bogus"), "{said}");
}

#[test]
fn the_help_is_in_english_unless_french_is_asked() {
    let (help, _, code) = run(&["--help"]);
    assert_eq!(code, 0, "{help}");
    assert!(help.starts_with("cam-wanderers: "), "{help}");
    assert!(help.contains("Usage: cam-wanderers [options]"), "{help}");
    let (help, _, code) = run(&["--lang", "fr", "--help"]);
    assert_eq!(code, 0, "{help}");
    assert!(help.contains("Utilisation : cam-wanderers [options]"), "{help}");
}
