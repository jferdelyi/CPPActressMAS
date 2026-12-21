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

//! A site in two readings, a second apart, as the reader would give them: for the window tests and the captures.

use cam_console::model::{AgentRow, EnvironmentReading, Reading};
use cam_protocol::admin::EnvironmentInfo;
use serde_json::{Value, json};

/// What the presence of an environment says.
pub fn info(id: &str, name: &str, node: &str, agents: usize) -> EnvironmentInfo {
    EnvironmentInfo { id: id.into(), name: name.into(), node_id: node.into(), agents, timestamp_ms: 0, version: (1, 1) }
}

/// The answer `environment` of an environment: its mode, its turn boundaries, running, the role act of a client of the
/// machine, and the counters of its transport.
pub fn answer(mode: &str, boundaries: u64, received: u64, lost: u64) -> Value {
    json!({"cam-admin": 1, "op": "environment", "mode": mode, "boundaries": boundaries, "paused": false, "role": "act",
           "statistics": {"sent": received / 2, "received": received, "delivered": received, "duplicates": 0, "out_of_order": 0, "lost": lost, "rejected": 0, "unknown_destination": 0}})
}

/// The ids of the twelve charging stations.
pub const AGENT_IDS: [&str; 12] =
    ["Qm7tR2xK9pLw4Za", "b8NvX3cJ6hYe1Uf", "Kp2Ws9dT5mGq7Rn", "7fK2pQ9xL4mN8rT", "Zx4Lc8Vb1Nm6Qw3", "Hj5Gf2Ds9Ap3Lk7", "Tr6Ye1Uw8Io4Pq2", "Mn3Bv7Cx5Za9Sd1", "Fg8Hj2Kl6Qw4Er9", "Yu1Io5Pa3Sd7Fg2", "Wq9Er3Ty7Ui1Op5", "Lk4Jh8Gf2Ds6Az0"];

/// The agent types an environment accepts.
pub fn types(names: &[&str]) -> Option<Vec<String>> {
    Some(names.iter().map(|name| (*name).to_string()).collect())
}

/// Two readings of a site, a second apart: three environments on two processes, twelve charging stations, one in
/// transit, two messages lost in the storage, and the station 07 in detail. A station can go to the storage, which
/// accepts its type, not to the supervisor.
pub fn site() -> Vec<Reading> {
    let bornes: Vec<AgentRow> = AgentRow::of_answer(&json!({"agents": (1..=12).map(|i| json!({
        "id": AGENT_IDS[i - 1], "name": format!("borne-{i:02}"), "type": "BorneRecharge", "state": if i == 9 { "transit" } else { "alive" }})).collect::<Vec<_>>()}));
    let batteries = AgentRow::of_answer(&json!({"agents": (1..=3).map(|i| json!({"id": format!("Bat{i}xxxxxxxxxxx"), "name": format!("batterie-0{i}"), "type": "Batterie", "state": "alive"})).collect::<Vec<_>>()}));
    let manager = AgentRow::of_answer(&json!({"agents": [{"id": "Gs1xxxxxxxxxxxx", "name": "gestionnaire-site", "type": "Superviseur", "state": "alive"}]}));
    let reading = |at_ms: u64, step: u64| Reading {
        at_ms,
        namespace: "site-lyon-nord".into(),
        network: None,
        processes: 2,
        environments: vec![
            EnvironmentReading {
                info: info("e1", "bornes-recharge", "4c6a4504-f5cb-4229-8df7-d92be3a54262", 12),
                environment: Some(answer("parallel", 18_508 + 24 * step, 10_000 + 318 * step, 0)),
                agents: Some(bornes.clone()),
                types: types(&["BorneRecharge"]),
            },
            EnvironmentReading {
                info: info("e3", "stockage", "9e1b77d2-1a2b-4c3d-8e9f-a0b1c2d3e4f5", 3),
                environment: Some(answer("sequential_random", 9_204 + 10 * step, 2_000 + 48 * step, 2)),
                agents: Some(batteries.clone()),
                types: types(&["Batterie", "BorneRecharge"]),
            },
            EnvironmentReading {
                info: info("e2", "superviseur", "4c6a4504-f5cb-4229-8df7-d92be3a54262", 1),
                environment: Some(answer("sequential", 18_506 + 24 * step, 1_000 + 46 * step, 0)),
                agents: Some(manager.clone()),
                types: types(&["Superviseur"]),
            },
        ],
        agent: (step == 1).then(|| {
            (
                "e1".to_string(),
                json!({"cam-admin": 1, "op": "agent", "id": AGENT_IDS[6], "name": "borne-07", "type": "BorneRecharge", "state": "alive",
            "observables": {"puissance_kw": 22.0, "consigne_kw": 18.0, "vehicule_branche": true}, "saved_state": {"puissance_kw": 22.0, "consigne_kw": 18.0, "session_kwh": 14.6}}),
            )
        }),
        error: None,
    };
    vec![reading(0, 0), reading(1000, 1)]
}
