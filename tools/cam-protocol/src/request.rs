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

//! The requests of the administration channel (docs/ADMIN.md), one function per operation: the JSON object that
//! `AdminClient::ask` sends to an environment. The tools build every request here, so that they all speak the same
//! version of the channel.

use serde_json::{Value, json};

/// The version of the administration channel these requests speak.
pub const VERSION: u32 = 1;

/// The content of a message to an agent, as MessageContent of the C++: a text (`Message::as_text()` reads it) or JSON
/// (`Message::as_json()`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum MessageContent {
    /// A text, encoded in UTF-8.
    Text(String),
    /// A JSON value.
    Json(Value),
}

fn operation(name: &str) -> Value {
    json!({"cam-admin": VERSION, "op": name})
}

/// `environment`: the environment itself, its mode, its turn boundaries, whether it is paused, the role of the client
/// and the counters of its transport.
pub fn environment() -> Value {
    operation("environment")
}

/// `agents`: its agents.
pub fn agents() -> Value {
    operation("agents")
}

/// `agents` with `"observables": true`: its agents, each with the observables it published, in one answer.
pub fn agents_observed() -> Value {
    let mut request = operation("agents");
    request["observables"] = true.into();
    request
}

/// `agent`: one agent, by its id: its observables and its saved state.
pub fn agent(id: &str) -> Value {
    let mut request = operation("agent");
    request["id"] = id.into();
    request
}

/// `types`: the agent types it accepts, that `add` builds and a migration brings.
pub fn types() -> Value {
    operation("types")
}

/// `pause`: run no more turns; the channel still answers.
pub fn pause() -> Value {
    operation("pause")
}

/// `resume`: run the turns again.
pub fn resume() -> Value {
    operation("resume")
}

/// `step`: run `turns` turns (1 to 2147483647), then hold.
pub fn step(turns: u32) -> Value {
    let mut request = operation("step");
    request["turns"] = turns.into();
    request
}

/// `add`: an agent of a type, built from its name; `saved_state`, when given, goes to its `load_state()`.
pub fn add(agent_type: &str, name: &str, saved_state: Option<&Value>) -> Value {
    let mut request = operation("add");
    request["type"] = agent_type.into();
    request["name"] = name.into();
    if let Some(saved_state) = saved_state {
        request["saved_state"] = saved_state.clone();
    }
    request
}

/// `remove`: one agent, by its id.
pub fn remove(id: &str) -> Value {
    let mut request = operation("remove");
    request["id"] = id.into();
    request
}

/// `move`: the migration of an agent, by its id, to the environment `to`, by its id (`move` is a keyword of Rust).
pub fn move_agent(id: &str, to: &str) -> Value {
    let mut request = operation("move");
    request["id"] = id.into();
    request["to"] = to.into();
    request
}

/// `send`: a message to an agent, by its id, a text or JSON; the answer says that it was given, not what the agent does.
pub fn send(id: &str, content: &MessageContent) -> Value {
    let mut request = operation("send");
    request["id"] = id.into();
    request["content"] = match content {
        MessageContent::Text(text) => text.as_str().into(),
        MessageContent::Json(value) => value.clone(),
    };
    request
}

/// `create`: an environment of the program, named; the environment asked passes it to the factory of its program.
pub fn create(name: &str) -> Value {
    let mut request = operation("create");
    request["name"] = name.into();
    request
}

/// `stop`: the simulation ends at the next turn boundary; the program decides what comes next.
pub fn stop() -> Value {
    operation("stop")
}

#[cfg(test)]
mod tests {
    use super::*;

    fn written(text: &str) -> Value {
        serde_json::from_str(text).unwrap()
    }

    #[test]
    fn each_request_is_the_one_of_the_documentation() {
        // The examples of docs/ADMIN.md, as they are written there
        assert_eq!(environment(), written(r#"{"cam-admin": 1, "op": "environment"}"#));
        assert_eq!(agents(), written(r#"{"cam-admin": 1, "op": "agents"}"#));
        assert_eq!(agents_observed(), written(r#"{"cam-admin": 1, "op": "agents", "observables": true}"#));
        assert_eq!(agent("MmNKy9XnjAp6KcS"), written(r#"{"cam-admin": 1, "op": "agent", "id": "MmNKy9XnjAp6KcS"}"#));
        assert_eq!(types(), written(r#"{"cam-admin": 1, "op": "types"}"#));
        assert_eq!(pause(), written(r#"{"cam-admin": 1, "op": "pause"}"#));
        assert_eq!(step(3), written(r#"{"cam-admin": 1, "op": "step", "turns": 3}"#));
        assert_eq!(resume(), written(r#"{"cam-admin": 1, "op": "resume"}"#));
        let state = json!({"celsius": 19.0});
        assert_eq!(add("Sensor", "sensor-4", Some(&state)), written(r#"{"cam-admin": 1, "op": "add", "type": "Sensor", "name": "sensor-4", "saved_state": {"celsius": 19.0}}"#));
        assert_eq!(remove("MmNKy9XnjAp6KcS"), written(r#"{"cam-admin": 1, "op": "remove", "id": "MmNKy9XnjAp6KcS"}"#));
        assert_eq!(send("MmNKy9XnjAp6KcS", &MessageContent::Text("hello".into())), written(r#"{"cam-admin": 1, "op": "send", "id": "MmNKy9XnjAp6KcS", "content": "hello"}"#));
        assert_eq!(move_agent("MmNKy9XnjAp6KcS", "7d0c1d5e-3a7b-4a8e-9a43-2b1b8f6c7d10"), written(r#"{"cam-admin": 1, "op": "move", "id": "MmNKy9XnjAp6KcS", "to": "7d0c1d5e-3a7b-4a8e-9a43-2b1b8f6c7d10"}"#));
        assert_eq!(create("zone-5"), written(r#"{"cam-admin": 1, "op": "create", "name": "zone-5"}"#));
        assert_eq!(stop(), written(r#"{"cam-admin": 1, "op": "stop"}"#));
    }

    #[test]
    fn an_agent_added_without_a_state_sends_none() {
        assert_eq!(add("Sensor", "sensor-4", None), written(r#"{"cam-admin": 1, "op": "add", "type": "Sensor", "name": "sensor-4"}"#));
        // A saved state may be any JSON value, null included: it is sent as given
        assert_eq!(add("Sensor", "sensor-4", Some(&Value::Null))["saved_state"], Value::Null);
        assert!(add("Sensor", "sensor-4", Some(&Value::Null)).as_object().unwrap().contains_key("saved_state"));
    }
}
