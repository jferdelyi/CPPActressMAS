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

//! Four zones of wanderers, as the window reads them from the example Wanderers, without a network: for the tests of
//! the scene and of the window.

use cam_console::model::{AgentRow, EnvironmentReading, Reading};
use cam_protocol::admin::EnvironmentInfo;
use cam_wanderers::scene::{Positions, Walls, WanderersReading};
use serde_json::{Value, json};

/// The id of a zone, zone-1 to zone-4.
pub fn zone_id(zone: usize) -> String {
    format!("e{zone}")
}

/// The id of a wanderer, wanderer-1 to wanderer-12: fifteen characters, as an agent id.
pub fn agent_id(wanderer: usize) -> String {
    format!("Wanderer{wanderer:07}")
}

/// The answer `environment` of a zone: running, the role of the client given.
fn answer(role: &str) -> Value {
    json!({"cam-admin": 1, "op": "environment", "mode": "parallel", "boundaries": 0, "paused": false, "role": role})
}

/// Where a wanderer is: three places in each zone, apart.
fn place(wanderer: usize) -> (f64, f64) {
    let place = ((wanderer - 1) % 3) as f64;
    (0.2 + 0.3 * place, 0.3 + 0.2 * place)
}

/// Four zones, zone-1 to zone-4, of three wanderers each, wanderer-1 to wanderer-12, each at its place, its walls
/// closed; every zone accepts the type Wanderer, the client has the role given.
pub fn zones(role: &str) -> WanderersReading {
    let mut positions = Positions::new();
    let mut walls = Walls::new();
    let mut environments = Vec::new();
    for zone in 1..=4 {
        let mut rows = Vec::new();
        for wanderer in 3 * zone - 2..=3 * zone {
            positions.insert((zone_id(zone), agent_id(wanderer)), place(wanderer));
            walls.insert((zone_id(zone), agent_id(wanderer)), false);
            rows.push(json!({"id": agent_id(wanderer), "name": format!("wanderer-{wanderer}"), "type": "Wanderer", "state": "alive"}));
        }
        environments.push(EnvironmentReading {
            info: EnvironmentInfo { id: zone_id(zone), name: format!("zone-{zone}"), node_id: "4c6a4504-f5cb-4229-8df7-d92be3a54262".into(), agents: 3, timestamp_ms: 0, version: (1, 1) },
            environment: Some(answer(role)),
            agents: Some(AgentRow::of_answer(&json!({"agents": rows}))),
            types: Some(vec!["Wanderer".into()]),
        });
    }
    WanderersReading { reading: Reading { at_ms: 0, namespace: "wanderers".into(), network: None, processes: 1, environments, agent: None, error: None }, positions, walls, saved_states: None }
}

/// A reading where an empty zone, zone-n, came beside the others: as once created.
pub fn with_zone(mut reading: WanderersReading, zone: usize) -> WanderersReading {
    let answer = reading.reading.environments[0].environment.clone();
    reading.reading.environments.push(EnvironmentReading {
        info: EnvironmentInfo { id: zone_id(zone), name: format!("zone-{zone}"), node_id: "4c6a4504-f5cb-4229-8df7-d92be3a54262".into(), agents: 0, timestamp_ms: 0, version: (1, 1) },
        environment: answer,
        agents: Some(Vec::new()),
        types: Some(vec!["Wanderer".into()]),
    });
    reading
}

/// A wanderer of a reading, by its number, to change it for a test.
pub fn wanderer(reading: &mut WanderersReading, wanderer: usize) -> &mut AgentRow {
    let zone = (wanderer - 1) / 3;
    let rows = reading.reading.environments[zone].agents.as_mut().unwrap();
    rows.iter_mut().find(|row| row.id == agent_id(wanderer)).unwrap()
}

/// A wanderer of a reading moved to another zone, at a place, its walls with it: as a reading shows it once it came.
pub fn moved(reading: &mut WanderersReading, wanderer: usize, zone: usize, place: (f64, f64)) {
    let from = (wanderer - 1) / 3;
    let rows = reading.reading.environments[from].agents.as_mut().unwrap();
    let row = rows.remove(rows.iter().position(|row| row.id == agent_id(wanderer)).unwrap());
    reading.reading.environments[zone - 1].agents.as_mut().unwrap().push(row);
    reading.positions.remove(&(zone_id(from + 1), agent_id(wanderer)));
    reading.positions.insert((zone_id(zone), agent_id(wanderer)), place);
    let walls = reading.walls.remove(&(zone_id(from + 1), agent_id(wanderer))).unwrap_or_default();
    reading.walls.insert((zone_id(zone), agent_id(wanderer)), walls);
}
