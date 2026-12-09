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

//! The states the wanderers of a reading saved, as the toy reads them to save a scenario: for the tests of the scenario
//! and of the window.

use cam_toy::scenario::SavedStates;
use cam_toy::scene::ToyReading;
use serde_json::json;

/// The states the wanderers of a reading saved, as Wanderers gives them: their place, a heading, their walls.
pub fn states(reading: &ToyReading) -> SavedStates {
    reading.positions.iter().map(|(key, (x, y))| (key.clone(), json!({"x": x, "y": y, "heading": 0.0, "walls": "closed"}))).collect()
}
