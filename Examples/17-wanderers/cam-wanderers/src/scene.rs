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

//! The map without its window: what it reads (every agent with its observables, several times a second) and the map
//! drawn from it: the environments as zones in a grid, their agents as dots at the x and y they publish, what a drop
//! does, a move or why not, and the landing of a wanderer where it was dropped. The point under the pointer is egui's
//! (the topmost wins), the dots being widgets.

use cam_console::model::{AgentRow, AgentState, Dashboard, EnvironmentCard, EnvironmentReading, Lang, Reading};
use cam_console::reader::{Act, Action, Names, NamespaceSurvey, ReaderConfig, Selection, Survey};
use cam_protocol::Error;
use cam_protocol::action::{self, Aim};
use cam_protocol::admin::AdminClient;
use cam_protocol::request;
use cam_protocol::request::MessageContent;
use eframe::egui::{Pos2, Rect, Vec2, pos2, vec2};
use serde_json::{Value, json};
use std::collections::HashMap;
use std::sync::Arc;
use std::sync::atomic::{AtomicBool, Ordering};

/// The states the agents saved, by the ids of their environment and their own: what `save_state()` gave, `null` when it
/// failed.
pub type SavedStates = HashMap<(String, String), Value>;

/// The place of each agent that publishes one, x and y from 0 to 1, by the ids of its environment and its own.
pub type Positions = HashMap<(String, String), (f64, f64)>;

/// The walls of each agent that tells them, true when they are open, by the ids of its environment and its own.
pub type Walls = HashMap<(String, String), bool>;

/// One reading of the window: that of the console (the environments, their answers, their agents and the types they
/// accept), the place of the agents, and their walls.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct WanderersReading {
    /// The environments as the console reads them.
    pub reading: Reading,
    /// The place of the agents that publish one.
    pub positions: Positions,
    /// The walls of the agents that tell them: the observable `walls` of the wanderers, "open" or "closed".
    pub walls: Walls,
    /// The states the agents saved, when the window asked them for this reading (it saves a scenario).
    pub saved_states: Option<SavedStates>,
}

/// How often the answers `types` are read again, in milliseconds: the types change seldom, the places of the agents at
/// every turn. The answer `environment` is read at every reading: a saving decides on it which environments it pauses
/// and lets run again.
const KEPT_FOR_MS: u64 = 1000;

/// What the window reads: every agent of every environment with its observables, in one request to each, all of them
/// asked before any answer is awaited, with the answer `environment` of each; the answers `types` once a second; and,
/// when the window asks
/// for them, the states the agents save, one request `agent` to each, all of them asked before any answer is awaited.
#[derive(Debug, Default)]
pub struct WanderersSurvey {
    /// The types of each environment, by its id.
    kept: HashMap<String, Option<Vec<String>>>,
    /// When they were read.
    kept_at: Option<u64>,
    /// The window to wake when a reading is handed to it.
    window: Option<eframe::egui::Context>,
    /// Raised by the window for the states of the agents at the next reading, lowered by that reading.
    states_wanted: Arc<AtomicBool>,
}

impl WanderersSurvey {
    /// The survey of a window, woken at each reading: it draws each one as it comes.
    pub fn waking(window: eframe::egui::Context) -> Self {
        Self { window: Some(window), ..Self::default() }
    }

    /// The flag the window raises for the states of the agents at the next reading.
    pub fn states_wanted(&self) -> Arc<AtomicBool> {
        Arc::clone(&self.states_wanted)
    }
}

/// The states of the agents alive or on their way in the answers `agents` of environments, by the ids of their
/// environment and their own: one request `agent` to each agent, all of them asked before any answer is awaited.
fn states_of(client: &mut AdminClient, config: &ReaderConfig, answers: &[(String, Option<Value>)]) -> SavedStates {
    let agents: Vec<(String, String)> = answers
        .iter()
        .filter_map(|(environment, answer)| Some((environment, AgentRow::of_answer(answer.as_ref()?))))
        .flat_map(|(environment, rows)| rows.into_iter().filter(|row| matches!(row.state, AgentState::Alive | AgentState::Transit)).map(move |row| (environment.clone(), row.id)))
        .collect();
    let requests: Vec<(String, Value)> = agents.iter().map(|(environment, agent)| (environment.clone(), request::agent(agent))).collect();
    client.ask_all(&requests, config.timeout).into_iter().zip(agents).filter_map(|(answer, key)| Some((key, answer.ok()?.get("saved_state")?.clone()))).collect()
}

impl Survey for WanderersSurvey {
    type Reading = WanderersReading;

    fn client_name(&self) -> &str {
        "cam-wanderers"
    }

    fn read(&mut self, client: &mut AdminClient, config: &ReaderConfig, _selection: &Selection, at_ms: u64) -> WanderersReading {
        client.discover(std::time::Duration::from_millis(10), std::time::Duration::from_millis(500));
        let infos = client.environments();
        let again = self.kept_at.is_none_or(|kept_at| at_ms.saturating_sub(kept_at) >= KEPT_FOR_MS) || infos.iter().any(|info| !self.kept.contains_key(&info.id));
        let mut requests: Vec<(String, Value)> = infos.iter().map(|info| (info.id.clone(), request::agents_observed())).collect();
        requests.extend(infos.iter().map(|info| (info.id.clone(), request::environment())));
        if again {
            requests.extend(infos.iter().map(|info| (info.id.clone(), request::types())));
        }
        let mut answers = client.ask_all(&requests, config.timeout).into_iter().map(Result::ok);
        let agents: Vec<Option<Value>> = infos.iter().map(|_| answers.next().flatten()).collect();
        let environment_answers: Vec<Option<Value>> = infos.iter().map(|_| answers.next().flatten()).collect();
        if again {
            self.kept = infos.iter().map(|info| (info.id.clone(), answers.next().flatten().and_then(|answer| types_of(&answer)))).collect();
            self.kept_at = Some(at_ms);
        }
        let saved_states = self.states_wanted.swap(false, Ordering::SeqCst).then(|| {
            let answers: Vec<(String, Option<Value>)> = infos.iter().map(|info| info.id.clone()).zip(agents.iter().cloned()).collect();
            states_of(client, config, &answers)
        });
        let mut positions = Positions::new();
        let mut walls = Walls::new();
        let mut environments = Vec::new();
        for ((info, answer), environment) in infos.into_iter().zip(agents).zip(environment_answers) {
            if let Some(answer) = &answer {
                positions.extend(positions_of(answer).into_iter().map(|(agent, place)| ((info.id.clone(), agent), place)));
                walls.extend(walls_in(answer).into_iter().map(|(agent, open)| ((info.id.clone(), agent), open)));
            }
            let types = self.kept.get(&info.id).cloned().flatten();
            environments.push(EnvironmentReading { agents: answer.as_ref().map(AgentRow::of_answer), info, environment, types });
        }
        let reading = Reading { at_ms, namespace: config.namespace.clone(), network: config.network.describe(), processes: client.linked_nodes().len(), environments, agent: None, error: None };
        WanderersReading { reading, positions, walls, saved_states }
    }

    fn failed(&mut self, config: &ReaderConfig, error: Error, at_ms: u64) -> WanderersReading {
        WanderersReading { reading: NamespaceSurvey.failed(config, error, at_ms), ..WanderersReading::default() }
    }

    fn handed(&mut self) {
        if let Some(window) = &self.window {
            window.request_repaint();
        }
    }
}

/// The agent types of an answer `types`; none from a refusal (an environment older than the actions).
fn types_of(answer: &Value) -> Option<Vec<String>> {
    Some(answer["types"].as_array()?.iter().filter_map(Value::as_str).map(String::from).collect())
}

/// The place of the agents of an answer `agents` asked with their observables: those that publish a number `x` and a
/// number `y`, by id.
pub fn positions_of(answer: &Value) -> Vec<(String, (f64, f64))> {
    let Some(agents) = answer["agents"].as_array() else {
        return Vec::new();
    };
    agents
        .iter()
        .filter_map(|agent| {
            let observables = &agent["observables"];
            Some((agent["id"].as_str()?.to_string(), (observables["x"].as_f64()?, observables["y"].as_f64()?)))
        })
        .collect()
}

/// The walls of the agents of an answer `agents` asked with their observables: those that publish `walls`, "open" or
/// "closed", by id; true when they are open.
pub fn walls_in(answer: &Value) -> Vec<(String, bool)> {
    let Some(agents) = answer["agents"].as_array() else {
        return Vec::new();
    };
    agents
        .iter()
        .filter_map(|agent| {
            let open = match agent["observables"]["walls"].as_str()? {
                "open" => true,
                "closed" => false,
                _ => return None,
            };
            Some((agent["id"].as_str()?.to_string(), open))
        })
        .collect()
}

/// What the agents say of their walls: how many are open, of how many that tell them.
pub fn walls_of(walls: &Walls) -> (usize, usize) {
    (walls.values().filter(|open| **open).count(), walls.len())
}

/// The message that holds a wanderer at a place of its zone, x and y from 0 to 1: it stands there, still, until half a
/// second after the last one.
pub fn hold_message((x, y): (f64, f64)) -> MessageContent {
    MessageContent::Json(json!({"hold": {"x": x, "y": y}}))
}

/// The message that opens the walls of a wanderer, or closes them.
pub fn walls_message(open: bool) -> MessageContent {
    MessageContent::Json(json!({"walls": if open { "open" } else { "closed" }}))
}

/// True when a reading shows the agent alive in that environment: there, not on its way.
pub fn alive_in(reading: &WanderersReading, environment: &str, agent: &str) -> bool {
    row_in(&reading.reading, environment, agent).is_some_and(|(_, row)| row.state == AgentState::Alive)
}

/// The row of an agent in an environment of a reading, with the name of the environment.
pub(crate) fn row_in<'a>(reading: &'a Reading, environment: &str, agent: &str) -> Option<(&'a str, &'a AgentRow)> {
    let shown = reading.environments.iter().find(|shown| shown.info.id == environment)?;
    Some((shown.info.name.as_str(), shown.agents.as_ref()?.iter().find(|row| row.id == agent)?))
}

/// The radius of the disk of an agent, in points: a disk of 16 points.
pub const DOT_RADIUS: f32 = 8.0;

/// How far from its centre the disk of an agent is caught, in points: more than the disk, for a hand that is not exact,
/// a target of 24 points (WCAG 2.5.8); the list of the agents of a zone, in buttons of 32 points, offers the same.
pub const CATCH_RADIUS: f32 = 12.0;

/// The space between two zones, in points.
pub const GAP: f32 = 16.0;

/// The band at the top of a zone for its name, in points.
pub const HEADER: f32 = 36.0;

/// The band at the bottom of a zone for the agents without a place, in points.
pub const UNPLACED: f32 = 28.0;

/// The margin between the sides of a zone and where its agents walk, in points.
pub const INSET: f32 = 14.0;

/// The space between the name of an agent and its disk, or the side of its zone, in points.
pub const TAG_GAP: f32 = 6.0;

/// An agent, drawn.
#[derive(Debug, Clone, PartialEq)]
pub struct Dot {
    /// Its id.
    pub id: String,
    /// Its name.
    pub name: String,
    /// The wire name of its type, when it has one.
    pub type_name: Option<String>,
    /// Its state.
    pub state: AgentState,
    /// Its place, x and y from 0 to 1, when it publishes one.
    pub position: Option<(f64, f64)>,
    /// The centre of its disk.
    pub centre: Pos2,
}

/// An environment, drawn.
#[derive(Debug, Clone, PartialEq)]
pub struct Zone {
    /// What the console says of it: its id, its name, its agents, its role, the types it accepts.
    pub card: EnvironmentCard,
    /// Where it is drawn.
    pub rect: Rect,
    /// Where its agents walk: x and y from 0 to 1 go from its top left corner to its bottom right one.
    pub field: Rect,
    /// Its agents, in the order of their names: the last is drawn on top.
    pub dots: Vec<Dot>,
}

/// An agent caught by the pointer, carried to a zone: what egui keeps while it is dragged.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Carried {
    /// The id of its environment.
    pub environment: String,
    /// Its id.
    pub agent: String,
    /// Its name.
    pub name: String,
}

/// What a drop does.
#[derive(Debug, Clone, PartialEq)]
pub enum Dropped {
    /// Dropped in its own zone: no move; a wanderer is sent the place where it was dropped.
    Stays,
    /// The move, asked of its environment.
    Moves(Act),
    /// Why it cannot go there, in words.
    Refused(String),
}

/// The map: the zones, in the order of their names.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Scene {
    /// The zones.
    pub zones: Vec<Zone>,
}

/// The columns and the rows of a grid of zones: as square as can be, more columns than rows.
pub fn grid(count: usize) -> (usize, usize) {
    if count == 0 {
        return (0, 0);
    }
    let columns = (1..=count).find(|columns| columns * columns >= count).unwrap_or(count);
    (columns, count.div_ceil(columns))
}

/// The rectangles of the zones in an area, row by row, a gap between them.
fn cells(area: Rect, count: usize) -> Vec<Rect> {
    let (columns, rows) = grid(count);
    if count == 0 {
        return Vec::new();
    }
    let size = vec2((area.width() - GAP * (columns - 1) as f32) / columns as f32, (area.height() - GAP * (rows - 1) as f32) / rows as f32);
    (0..count).map(|index| Rect::from_min_size(area.min + vec2((index % columns) as f32, (index / columns) as f32) * (size + vec2(GAP, GAP)), size)).collect()
}

/// Where the agents of a zone walk: under its name, above the band of the agents without a place.
fn field(rect: Rect) -> Rect {
    let min = rect.min + vec2(INSET, HEADER);
    Rect::from_min_max(min, (rect.max - vec2(INSET, UNPLACED)).max(min))
}

/// A place, x and y from 0 to 1, in a field; outside of 0 to 1, on its edge.
fn on_field(field: Rect, (x, y): (f64, f64)) -> Pos2 {
    field.min + vec2(x.clamp(0.0, 1.0) as f32 * field.width(), y.clamp(0.0, 1.0) as f32 * field.height())
}

/// The centre of the agent without a place of this rank, in the band at the bottom of its zone, side by side.
fn unplaced(rect: Rect, rank: usize) -> Pos2 {
    let x = rect.left() + INSET + CATCH_RADIUS + rank as f32 * 2.0 * CATCH_RADIUS;
    pos2(x.min(rect.right() - INSET), rect.bottom() - UNPLACED / 2.0)
}

impl Scene {
    /// The map of the last reading of the dashboard, the agents at their place, in an area.
    pub fn of(dashboard: &Dashboard, positions: &Positions, area: Rect, lang: Lang) -> Self {
        let mut cards = dashboard.cards(lang);
        cards.sort_by(|left, right| left.name.to_lowercase().cmp(&right.name.to_lowercase()).then_with(|| left.id.cmp(&right.id)));
        let rects = cells(area, cards.len());
        let zones = cards
            .into_iter()
            .zip(rects)
            .map(|(card, rect)| {
                let field = field(rect);
                let mut rank = 0;
                let dots = dashboard
                    .agents(&card.id, "")
                    .into_iter()
                    .map(|row| {
                        let position = positions.get(&(card.id.clone(), row.id.clone())).copied();
                        let centre = position.map_or_else(
                            || {
                                rank += 1;
                                unplaced(rect, rank - 1)
                            },
                            |position| on_field(field, position),
                        );
                        Dot { id: row.id, name: row.name, type_name: row.type_name, state: row.state, position, centre }
                    })
                    .collect();
                Zone { card, rect, field, dots }
            })
            .collect();
        Self { zones }
    }

    /// A zone, by the id of its environment.
    pub fn zone(&self, environment: &str) -> Option<&Zone> {
        self.zones.iter().find(|zone| zone.card.id == environment)
    }

    /// An agent and its zone, by their ids.
    pub fn dot(&self, environment: &str, agent: &str) -> Option<(&Zone, &Dot)> {
        let zone = self.zone(environment)?;
        Some((zone, zone.dots.iter().find(|dot| dot.id == agent)?))
    }

    /// What dropping an agent on a zone does; `busy` while an action asked of its zone has no outcome yet. The move is
    /// asked of the zone of the agent: its role there decides, as in the console; the zone dropped on must accept its
    /// type. In its own zone, it must be there still and not on its way.
    pub fn dropped(&self, carried: &Carried, onto: &str, busy: bool, lang: Lang) -> Dropped {
        let (Some(from), Some(to)) = (self.zone(&carried.environment), self.zone(onto)) else {
            return Dropped::Stays;
        };
        let aim = Aim { environment: &from.card.name, agent: &carried.name, agent_type: "", destination: &to.card.name };
        let refused = |error: &str, operation: &str, aim: &Aim| Dropped::Refused(action::refusal(&json!({"error": error, "op": operation}), aim, lang));
        let Some(dot) = from.dots.iter().find(|dot| dot.id == carried.agent) else {
            return refused("unknown agent", "move", &aim);
        };
        if dot.state == AgentState::Transit {
            return refused("in transit", "move", &aim);
        }
        // Its place is a message: the role holds it, an action waiting does not
        if from.card.id == to.card.id {
            return from.card.controls(false, lang).act.map_or_else(Dropped::Refused, |()| Dropped::Stays);
        }
        if let Err(why) = from.card.controls(busy, lang).act {
            return Dropped::Refused(why);
        }
        let Some(agent_type) = dot.type_name.as_deref() else {
            return refused("unknown agent type", "move", &aim);
        };
        if !to.card.types.as_ref().is_some_and(|types| types.iter().any(|accepted| accepted == agent_type)) {
            // Said as an add refused: the zone dropped on does not accept the type
            return refused("unknown agent type", "add", &Aim { environment: &to.card.name, agent_type, ..Aim::default() });
        }
        let names = Names { environment: from.card.name.clone(), agent: dot.name.clone(), destination: to.card.name.clone(), ..Names::default() };
        Dropped::Moves(Act { environment: from.card.id.clone(), action: Action::Move { agent: dot.id.clone(), to: to.card.id.clone() }, names })
    }

    /// True when the agent dropped on the zone would move there: the zone is lit while it is dragged.
    pub fn accepts(&self, carried: &Carried, onto: &str, busy: bool, lang: Lang) -> bool {
        matches!(self.dropped(carried, onto, busy, lang), Dropped::Moves(_))
    }

    /// The name proposed for an agent added: the stem and the number after the highest of the names `stem-N`.
    pub fn free_name(&self, stem: &str) -> String {
        next_name(self.zones.iter().flat_map(|zone| &zone.dots).map(|dot| dot.name.as_str()), stem)
    }

    /// The name of a zone to create: the stem and the number after the highest of the zones so named.
    pub fn free_zone_name(&self, stem: &str) -> String {
        next_name(self.zones.iter().map(|zone| zone.card.name.as_str()), stem)
    }
}

/// The stem and the number after the highest of the names so made.
fn next_name<'a>(names: impl Iterator<Item = &'a str>, stem: &str) -> String {
    let prefix = format!("{stem}-");
    let highest = names.filter_map(|name| name.strip_prefix(&prefix)?.parse::<u64>().ok()).max().unwrap_or(0);
    format!("{stem}-{}", highest + 1)
}

/// How many readings a wanderer dropped is drawn where it was dropped at most, about three seconds: if its place never
/// comes, it is drawn where the readings show it again.
pub const LANDING_READINGS: u32 = 30;

/// How close to where it was dropped a reading must show a wanderer for its landing to end, x and y from 0 to 1: a few
/// of its steps of 0.01.
pub const LANDED_WITHIN: f64 = 0.05;

impl Zone {
    /// The place, x and y from 0 to 1, of a point of the zone: where an agent dropped there walks; outside of its field,
    /// on its edge. Rounded to 4 decimals, as the wanderers publish theirs.
    pub fn place_at(&self, point: Pos2) -> (f64, f64) {
        let along = |value: f32, from: f32, size: f32| if size > 0.0 { f64::from((value - from) / size).clamp(0.0, 1.0) } else { 0.0 };
        let rounded = |value: f64| (value * 10000.0).round() / 10000.0;
        (rounded(along(point.x, self.field.left(), self.field.width())), rounded(along(point.y, self.field.top(), self.field.height())))
    }

    /// Where the name of one of its agents is written, on a tag of this size: above its disk; under it when the tag
    /// would cover the band of the name of the zone; never past the sides of the zone.
    pub fn tag_at(&self, centre: Pos2, size: Vec2) -> Rect {
        let mut tag = tag_above(centre, size);
        if tag.top() < self.rect.top() + HEADER {
            tag = tag.translate(vec2(0.0, 2.0 * (DOT_RADIUS + TAG_GAP) + size.y));
        }
        let (left, right) = (self.rect.left() + TAG_GAP, self.rect.right() - TAG_GAP);
        if tag.right() > right {
            tag = tag.translate(vec2(right - tag.right(), 0.0));
        }
        if tag.left() < left {
            tag = tag.translate(vec2(left - tag.left(), 0.0));
        }
        tag
    }
}

/// Where the name of an agent is written, on a tag of this size, when nothing is around: centred above its disk.
pub fn tag_above(centre: Pos2, size: Vec2) -> Rect {
    Rect::from_center_size(centre - vec2(0.0, DOT_RADIUS + TAG_GAP + size.y / 2.0), size)
}

/// A wanderer dropped at a point of a zone: drawn there from the drop. Once a reading shows it alive in that zone, its
/// place is sent to it in a message, `{"place": {"x": 0.8, "y": 0.25}}`; it is drawn there until a reading shows it
/// there, at most [`LANDING_READINGS`] readings.
#[derive(Debug, Clone, PartialEq)]
pub struct Landing {
    /// The id of the wanderer.
    pub agent: String,
    /// The id of the zone it was dropped on.
    pub onto: String,
    /// Where it was dropped, x and y from 0 to 1.
    pub place: (f64, f64),
    /// The message of its place, to its zone.
    send: Act,
    /// True once the message is given to be sent.
    sent: bool,
    /// True once it ended: it stays ended.
    done: bool,
    /// The readings left.
    left: u32,
}

/// What a reading does to a landing.
#[derive(Debug, Clone, PartialEq)]
pub enum Landed {
    /// On its way, or not shown where it was dropped yet.
    Waits,
    /// Alive in the zone it was dropped on: the message of its place, to send.
    Sends(Act),
    /// Shown where it was dropped, or awaited too long: drawn where the readings show it.
    Done,
}

impl Landing {
    /// What a reading does: the message of its place once the wanderer is alive in the zone, the end once it is shown
    /// where it was dropped or after [`LANDING_READINGS`] readings.
    pub fn on_reading(&mut self, reading: &WanderersReading) -> Landed {
        self.left = self.left.saturating_sub(1);
        if self.done {
            return Landed::Done;
        }
        let alive = alive_in(reading, &self.onto, &self.agent);
        if alive && !self.sent {
            self.sent = true;
            return Landed::Sends(self.send.clone());
        }
        let (x, y) = self.place;
        let there = alive && reading.positions.get(&(self.onto.clone(), self.agent.clone())).is_some_and(|(at_x, at_y)| ((at_x - x).powi(2) + (at_y - y).powi(2)).sqrt() <= LANDED_WITHIN);
        self.done = (self.sent && there) || self.left == 0;
        if self.done { Landed::Done } else { Landed::Waits }
    }
}

impl Scene {
    /// The landing of an agent dropped at a point of a zone; none on a zone not drawn.
    pub fn landing(&self, carried: &Carried, onto: &str, point: Pos2) -> Option<Landing> {
        let zone = self.zone(onto)?;
        let place = zone.place_at(point);
        let content = MessageContent::Json(json!({"place": {"x": place.0, "y": place.1}}));
        let names = Names { environment: zone.card.name.clone(), agent: carried.name.clone(), ..Names::default() };
        let send = Act { environment: onto.to_string(), action: Action::Send { agent: carried.agent.clone(), content }, names };
        Some(Landing { agent: carried.agent.clone(), onto: onto.to_string(), place, send, sent: false, done: false, left: LANDING_READINGS })
    }

    /// An agent drawn at a place of a zone, wherever the reading shows it: a wanderer that landed there, until a reading
    /// shows it there.
    pub fn land(&mut self, agent: &str, onto: &str, place: (f64, f64)) {
        if self.zone(onto).is_none() {
            return;
        }
        // Taken from every zone that shows it, on its way or come already: the one of the zone dropped on first
        let mut landed: Option<Dot> = None;
        for zone in &mut self.zones {
            if let Some(index) = zone.dots.iter().position(|dot| dot.id == agent) {
                let dot = zone.dots.remove(index);
                if landed.is_none() || zone.card.id == onto {
                    landed = Some(dot);
                }
            }
        }
        let (Some(mut dot), Some(zone)) = (landed, self.zones.iter_mut().find(|zone| zone.card.id == onto)) else {
            return;
        };
        dot.position = Some(place);
        dot.centre = on_field(zone.field, place);
        // Drawn last: on top of the agents of its new zone
        zone.dots.push(dot);
    }
}
