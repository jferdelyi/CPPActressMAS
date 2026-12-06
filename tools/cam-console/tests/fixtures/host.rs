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

//! The C++ admin host of tests/rust/admin_host.cpp, started in a private rendezvous folder: an environment "site" of three
//! sensors, until its standard input closes; it then says the counters of its endpoint.

use std::io::{BufRead, BufReader};
use std::path::Path;
use std::process::{Child, ChildStdin, ChildStdout, Command as Process, Stdio};

/// The host, running.
pub struct Host {
    child: Child,
    stdin: Option<ChildStdin>,
    stdout: BufReader<ChildStdout>,
}

impl Host {
    /// Starts the program in the namespace, its rendezvous folder under this folder, and waits until it runs.
    pub fn start(program: &Path, folder: &Path, namespace: &str) -> Self {
        Self::start_with(program, folder, namespace, &[])
    }

    /// Started with more arguments: `zenoh <port>` to join Zenoh, listening on 127.0.0.1:<port>; `labo` last for the
    /// actions, a display in "site" and a second environment "labo".
    pub fn start_with(program: &Path, folder: &Path, namespace: &str, arguments: &[&str]) -> Self {
        let mut child = Process::new(program).arg(namespace).args(arguments).env("CAM_LOCAL_DIR", folder).stdin(Stdio::piped()).stdout(Stdio::piped()).spawn().unwrap();
        let stdin = child.stdin.take();
        let mut stdout = BufReader::new(child.stdout.take().unwrap());
        let mut line = String::new();
        stdout.read_line(&mut line).unwrap();
        assert!(line.starts_with("ready "), "the host said {line:?}");
        Self { child, stdin, stdout }
    }

    /// Closes its standard input and returns what it said at the end: the counters of its endpoint.
    pub fn stop(mut self) -> String {
        drop(self.stdin.take());
        let mut output = String::new();
        for line in (&mut self.stdout).lines() {
            output.push_str(&line.unwrap());
            output.push('\n');
        }
        assert!(self.child.wait().unwrap().success(), "{output}");
        output
    }
}
