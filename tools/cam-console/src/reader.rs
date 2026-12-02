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

//! The reader thread of the console: it owns the administration client, reads the namespace once a period (the
//! protocol v1 does not push yet), and hands each reading to the window, which never waits for the network.

use crate::model::{AgentRow, EnvironmentReading, Reading};
use cam_protocol::admin::{AdminClient, ClientConfig};
use serde_json::{Value, json};
use std::path::PathBuf;
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, channel};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

/// What the window asks the reader.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Command {
    /// Read another namespace.
    Namespace(String),
    /// Read the agents of an environment and one agent of it in detail (ids); read now.
    Select {
        /// The environment selected.
        environment: Option<String>,
        /// The agent selected in it.
        agent: Option<String>,
    },
    /// Leave the namespace and end.
    Stop,
}

/// How the reader reads.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReaderConfig {
    /// The namespace read first.
    pub namespace: String,
    /// The folder of the rendezvous folders, in place of CAM_LOCAL_DIR.
    pub local_dir: Option<PathBuf>,
    /// The time between two readings.
    pub period: Duration,
    /// How long each answer is awaited.
    pub timeout: Duration,
}

impl Default for ReaderConfig {
    fn default() -> Self {
        Self { namespace: "default".into(), local_dir: None, period: Duration::from_secs(1), timeout: Duration::from_secs(2) }
    }
}

/// The reader thread, seen from the window.
pub struct Reader {
    commands: Sender<Command>,
    readings: Receiver<Reading>,
    thread: Option<JoinHandle<()>>,
}

impl Reader {
    /// Start reading.
    pub fn spawn(config: ReaderConfig) -> Self {
        let (commands, commands_in) = channel();
        let (readings_out, readings) = channel();
        let thread = std::thread::spawn(move || run(config, &commands_in, &readings_out));
        Self { commands, readings, thread: Some(thread) }
    }

    /// Ask something of the reader.
    pub fn send(&self, command: Command) {
        let _ = self.commands.send(command);
    }

    /// The last reading made since the previous call, without waiting.
    pub fn latest(&self) -> Option<Reading> {
        self.readings.try_iter().last()
    }

    /// The next reading, waiting at most `timeout` (the tests).
    pub fn next(&self, timeout: Duration) -> Option<Reading> {
        self.readings.recv_timeout(timeout).ok()
    }
}

impl Drop for Reader {
    fn drop(&mut self) {
        let _ = self.commands.send(Command::Stop);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

fn request(operation: &str) -> Value {
    json!({"cam-admin": 1, "op": operation})
}

/// One reading: the environments, their answer `environment`, their agents, and the agent selected.
fn read(client: &mut AdminClient, config: &ReaderConfig, namespace: &str, selection: &(Option<String>, Option<String>), start: Instant) -> Reading {
    client.discover(Duration::from_millis(50), Duration::from_millis(500));
    let mut environments = Vec::new();
    for info in client.environments() {
        let environment = client.ask(&info.id, &request("environment"), config.timeout).ok();
        let agents = client.ask(&info.id, &request("agents"), config.timeout).ok().map(|answer| AgentRow::of_answer(&answer));
        environments.push(EnvironmentReading { info, environment, agents });
    }
    let agent = match selection {
        (Some(environment), Some(agent)) => {
            let mut one = request("agent");
            one["id"] = Value::String(agent.clone());
            client.ask(environment, &one, config.timeout).ok().map(|answer| (environment.clone(), answer))
        }
        _ => None,
    };
    Reading {
        at_ms: u64::try_from(start.elapsed().as_millis()).unwrap_or(u64::MAX),
        namespace: namespace.to_string(),
        processes: client.linked_nodes().len(),
        environments,
        agent,
        error: None,
    }
}

fn run(config: ReaderConfig, commands: &Receiver<Command>, readings: &Sender<Reading>) {
    let start = Instant::now();
    let mut namespace = config.namespace.clone();
    let mut selection: (Option<String>, Option<String>) = (None, None);
    let mut client: Option<AdminClient> = None;
    loop {
        if client.is_none() {
            let joined = AdminClient::join(ClientConfig { namespace: namespace.clone(), name: "cam-console".into(), local_dir: config.local_dir.clone(), ..ClientConfig::default() });
            match joined {
                Ok(joined) => client = Some(joined),
                Err(error) => {
                    let failed = Reading { at_ms: u64::try_from(start.elapsed().as_millis()).unwrap_or(u64::MAX), namespace: namespace.clone(), error: Some(error), ..Reading::default() };
                    if readings.send(failed).is_err() {
                        return;
                    }
                }
            }
        }
        if let Some(joined) = client.as_mut()
            && readings.send(read(joined, &config, &namespace, &selection, start)).is_err()
        {
            break;
        }
        // Wait for the next reading; a command that changes what is shown reads at once
        match commands.recv_timeout(config.period) {
            Ok(Command::Stop) | Err(RecvTimeoutError::Disconnected) => break,
            Ok(Command::Namespace(other)) => {
                if other != namespace {
                    namespace = other;
                    selection = (None, None);
                    if let Some(joined) = client.take() {
                        joined.leave();
                    }
                }
            }
            Ok(Command::Select { environment, agent }) => selection = (environment, agent),
            Err(RecvTimeoutError::Timeout) => {}
        }
    }
    if let Some(joined) = client.take() {
        joined.leave();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_namespace_that_cannot_be_joined_gives_a_reading_that_says_why() {
        let reader = Reader::spawn(ReaderConfig { namespace: "Not Valid".into(), period: Duration::from_millis(50), ..ReaderConfig::default() });
        let reading = reader.next(Duration::from_secs(5)).unwrap();
        assert_eq!(reading.error.as_ref().map(|error| error.message.as_str()), Some("invalid namespace Not Valid"));
        assert!(reading.environments.is_empty());
    }

    #[test]
    fn an_empty_namespace_is_read_once_a_period_and_the_reader_ends_when_dropped() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-{}", std::process::id()));
        let reader = Reader::spawn(ReaderConfig { namespace: "nobody".into(), local_dir: Some(base.clone()), period: Duration::from_millis(100), ..ReaderConfig::default() });
        let first = reader.next(Duration::from_secs(5)).unwrap();
        let second = reader.next(Duration::from_secs(5)).unwrap();
        assert!(first.error.is_none() && first.environments.is_empty());
        assert!(second.at_ms >= first.at_ms + 90, "{} then {}", first.at_ms, second.at_ms);
        drop(reader);
        let _ = std::fs::remove_dir_all(&base);
    }
}
