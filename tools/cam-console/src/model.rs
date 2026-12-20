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

//! The view model of the console (the dashboard, P1): from the successive readings of the administration channel, what
//! each part shows. Pure functions, tested without a window: the rates come from two readings, never from a guess.

use cam_protocol::action::{self, Aim};
use cam_protocol::admin::{EnvironmentInfo, MessageContent};
use cam_protocol::error::{Error, ErrorKind};
use cam_protocol::request;
use serde_json::Value;
use std::collections::VecDeque;

pub use cam_protocol::lang::Lang;

/// What an action does to an environment (docs/ADMIN.md); the agents and the destination by their ids.
#[derive(Debug, Clone, PartialEq)]
pub enum Action {
    /// No more turns; the environment still answers.
    Pause,
    /// The turns go on again.
    Resume,
    /// One turn, then paused.
    Step,
    /// An agent of a type the program registered, with the state given to its `load_state()`.
    Add {
        /// The wire name of its type.
        agent_type: String,
        /// Its name.
        name: String,
        /// Its saved state, when one is given.
        saved_state: Option<Value>,
    },
    /// An agent stops and leaves, at the turn boundary.
    Remove {
        /// Its id.
        agent: String,
    },
    /// An agent goes to another environment of the namespace.
    Move {
        /// Its id.
        agent: String,
        /// The id of the destination.
        to: String,
    },
    /// An environment of the program of the environment asked, made by the factory of that program.
    Create {
        /// Its name.
        name: String,
    },
    /// The simulation ends at the turn boundary; the program decides what comes next.
    Stop,
    /// A message to an agent, outside the channel: not an action of the channel, any role may send it.
    Send {
        /// Its id.
        agent: String,
        /// The content, a text or JSON.
        content: MessageContent,
    },
}

impl Action {
    /// The request of the channel; none for a message, which is not one.
    pub fn request(&self) -> Option<Value> {
        Some(match self {
            Self::Pause => request::pause(),
            Self::Resume => request::resume(),
            Self::Step => request::step(1),
            Self::Add { agent_type, name, saved_state } => request::add(agent_type, name, saved_state.as_ref()),
            Self::Remove { agent } => request::remove(agent),
            Self::Move { agent, to } => request::move_agent(agent, to),
            Self::Create { name } => request::create(name),
            Self::Stop => request::stop(),
            Self::Send { .. } => return None,
        })
    }
}

/// The state of an agent, as the administration channel says it.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum AgentState {
    /// `alive`.
    Alive,
    /// `transit`: on its way to another environment.
    Transit,
    /// `dead`.
    Dead,
    /// A state this console does not know.
    Other(String),
}

impl AgentState {
    /// The state of an answer.
    pub fn of(value: &Value) -> Self {
        match value.as_str() {
            Some("alive") => Self::Alive,
            Some("transit") => Self::Transit,
            Some("dead") => Self::Dead,
            other => Self::Other(other.unwrap_or("·").to_string()),
        }
    }

    /// The state in words.
    pub fn word(&self, lang: Lang) -> String {
        match self {
            Self::Alive => lang.pick("vivant", "alive").into(),
            Self::Transit => lang.pick("en transit", "in transit").into(),
            Self::Dead => lang.pick("mort", "dead").into(),
            Self::Other(state) => state.clone(),
        }
    }
}

/// An agent of the answer `agents`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AgentRow {
    /// Its id.
    pub id: String,
    /// Its name.
    pub name: String,
    /// The wire name of its type, when it has one.
    pub type_name: Option<String>,
    /// Its state.
    pub state: AgentState,
}

impl AgentRow {
    /// The agents of an answer `agents`.
    pub fn of_answer(answer: &Value) -> Vec<Self> {
        answer["agents"]
            .as_array()
            .map(|agents| {
                agents
                    .iter()
                    .map(|agent| Self {
                        id: agent["id"].as_str().unwrap_or_default().to_string(),
                        name: agent["name"].as_str().unwrap_or_default().to_string(),
                        type_name: agent["type"].as_str().map(String::from),
                        state: AgentState::of(&agent["state"]),
                    })
                    .collect()
            })
            .unwrap_or_default()
    }
}

/// What was read of one environment.
#[derive(Debug, Clone, PartialEq)]
pub struct EnvironmentReading {
    /// Its presence.
    pub info: EnvironmentInfo,
    /// Its answer `environment`, when it answered.
    pub environment: Option<Value>,
    /// Its agents, when it answered `agents`.
    pub agents: Option<Vec<AgentRow>>,
    /// The agent types it accepts, when it answered `types`: none from an environment older than the actions.
    pub types: Option<Vec<String>>,
}

impl EnvironmentReading {
    /// Its agents: those of its answer `agents` when it answered, otherwise those its presence announced (a presence
    /// can be older than the agents added since).
    pub fn agent_count(&self) -> usize {
        self.agents.as_ref().map_or(self.info.agents, Vec::len)
    }
}

/// One reading of the namespace, as the reader thread makes it.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Reading {
    /// When, in milliseconds since the console started.
    pub at_ms: u64,
    /// The namespace read.
    pub namespace: String,
    /// The network in a few words (`Zenoh · tcp/10.0.0.2:7447`), none for the loopback of the machine.
    pub network: Option<String>,
    /// The processes linked.
    pub processes: usize,
    /// The environments, in the order of their names.
    pub environments: Vec<EnvironmentReading>,
    /// The answer `agent` of the agent selected: its environment id and the answer.
    pub agent: Option<(String, Value)>,
    /// Why the namespace could not be read, when it could not.
    pub error: Option<Error>,
}

/// An error of the protocol library, said in the language of the window: the words of `cam`, without its hints for the
/// command line. The message of the library, in English, stays as the detail.
pub fn said(error: &Error, namespace: &str, lang: Lang) -> String {
    let message = &error.message;
    match error.kind {
        ErrorKind::UnknownEnvironment => lang.pick(&format!("Aucun environnement de ce nom dans l'espace « {namespace} » ({message})"), &format!("No such environment in namespace \"{namespace}\" ({message})")).to_string(),
        ErrorKind::Timeout => lang.pick(&format!("Pas de réponse à temps ({message})"), &format!("No answer in time ({message})")).to_string(),
        ErrorKind::InvalidConfiguration => lang
            .pick(
                &format!("Espace invalide « {namespace} » : lettres minuscules, chiffres et « - », 32 caractères au plus."),
                &format!("Invalid namespace \"{namespace}\": lowercase letters, digits and \"-\", 32 characters at most."),
            )
            .to_string(),
        ErrorKind::Io => lang.pick(&format!("Le dossier de rendez-vous n'est pas utilisable : {message}"), &format!("The rendezvous folder cannot be used: {message}")).to_string(),
        ErrorKind::Unreachable => lang.pick(&format!("Réseau injoignable : {message}"), &format!("Network not reached: {message}")).to_string(),
        ErrorKind::InvalidUrl => lang.pick(&format!("URL refusée : {message}"), &format!("URL refused: {message}")).to_string(),
        ErrorKind::NotSupported => lang.pick(&format!("Pas pris en charge par les outils : {message}"), &format!("Not supported by the tools: {message}")).to_string(),
        _ => lang.pick(&format!("Erreur : {message}"), &format!("Error: {message}")).to_string(),
    }
}

/// The mode of an environment.
pub fn mode(answer: &Value, lang: Lang) -> String {
    match answer["mode"].as_str() {
        Some("parallel") => lang.pick("Parallèle", "Parallel").into(),
        Some("sequential") => lang.pick("Séquentiel", "Sequential").into(),
        Some("sequential_random") => lang.pick("Séquentiel aléatoire", "Sequential random").into(),
        other => other.unwrap_or("·").into(),
    }
}

/// A count of a counter of the transport of an environment (`statistics` of the answer `environment`).
fn counter(answer: &Value, name: &str) -> u64 {
    answer["statistics"][name].as_u64().unwrap_or(0)
}

/// The short form of a node id, as the console shows it: its first 8 characters.
pub fn short_node(node: &str) -> String {
    node.chars().take(8).collect()
}

/// A count and its noun agreed, in the language asked: « 1 agent », « 0 agent », "0 agents".
pub fn counted(count: usize, lang: Lang, french: (&str, &str), english: (&str, &str)) -> String {
    format!("{} {}", number(count as f64, 0, lang), lang.agree(count, french, english))
}

/// A number in the language asked: a decimal comma in French, a point in English; at most one decimal for a figure.
pub fn number(value: f64, decimals: usize, lang: Lang) -> String {
    let text = format!("{value:.decimals$}");
    let (whole, fraction) = text.split_once('.').map_or((text.as_str(), None), |(whole, fraction)| (whole, Some(fraction)));
    let negative = whole.starts_with('-');
    let digits: Vec<char> = whole.trim_start_matches('-').chars().collect();
    let separator = lang.pick("\u{202f}", ",");
    let mut grouped = String::new();
    for (index, digit) in digits.iter().enumerate() {
        if index > 0 && (digits.len() - index).is_multiple_of(3) {
            grouped.push_str(separator);
        }
        grouped.push(*digit);
    }
    let sign = if negative { "-" } else { "" };
    match fraction {
        Some(fraction) => format!("{sign}{grouped}{}{fraction}", lang.pick(",", ".")),
        None => format!("{sign}{grouped}"),
    }
}

/// A value of an agent (an observable, a field of a state) in words: a number in the language, a boolean as a word, a
/// text as it is, nothing as « · », anything else as compact JSON.
pub fn value(value: &Value, lang: Lang) -> String {
    match value {
        Value::Null => "·".into(),
        Value::Bool(true) => lang.pick("oui", "yes").into(),
        Value::Bool(false) => lang.pick("non", "no").into(),
        Value::Number(figure) if figure.is_f64() => {
            let text = figure.to_string();
            let decimals = text.split_once('.').map_or(0, |(_, fraction)| fraction.len());
            number(figure.as_f64().unwrap_or_default(), decimals.max(1), lang)
        }
        Value::Number(figure) => figure.as_f64().map_or_else(|| figure.to_string(), |whole| number(whole, 0, lang)),
        Value::String(text) => text.clone(),
        other => other.to_string(),
    }
}

/// The role of the console in an environment, from its answer `environment` (docs/ADMIN.md).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Role {
    /// `act`: every action.
    Act,
    /// `read`: it reads only.
    Read,
    /// `none`: every request is refused.
    None,
    /// No role said: an environment older than the actions, or one that did not answer.
    Unknown,
}

impl Role {
    /// The role an answer `environment` says.
    fn of(answer: Option<&Value>) -> Self {
        match answer.and_then(|answer| answer["role"].as_str()) {
            Some("act") => Self::Act,
            Some("read") => Self::Read,
            Some("none") => Self::None,
            _ => Self::Unknown,
        }
    }
}

/// What the bar of an environment and the actions on its agents may do, or why not, in words.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Controls {
    /// Paused: the bar offers Resume rather than Pause.
    pub paused: bool,
    /// The actions of the channel (pause, resume, a turn, add, move, remove), or why they cannot be made.
    pub act: Result<(), String>,
    /// A message to an agent, or why not: not an action of the channel, any role sends one.
    pub send: Result<(), String>,
}

/// A card of an environment, on the dashboard.
#[derive(Debug, Clone, PartialEq)]
pub struct EnvironmentCard {
    /// Its id.
    pub id: String,
    /// Its name.
    pub name: String,
    /// Its mode in words, or « · » when it did not answer.
    pub mode: String,
    /// Its agents, from its presence.
    pub agents: usize,
    /// Its agents by state, when it answered `agents`: alive, in transit, dead.
    pub states: Option<(usize, usize, usize)>,
    /// Its turns per second, from the turn boundaries of two readings; 0 when it is held (paused, or with no agent).
    pub turns_per_second: Option<f64>,
    /// The messages its transport counted lost.
    pub lost: u64,
    /// Its process, short.
    pub node: String,
    /// True when it did not answer its administration service.
    pub silent: bool,
    /// True when its administration is off.
    pub admin_off: bool,
    /// True when it is paused.
    pub paused: bool,
    /// The role of the console in it.
    pub role: Role,
    /// The agent types it accepts, when it answered `types`.
    pub types: Option<Vec<String>>,
}

impl EnvironmentCard {
    /// What can be done in this environment, or why not; `busy` while an action asked of it has no outcome yet.
    pub fn controls(&self, busy: bool, lang: Lang) -> Controls {
        if busy {
            let busy = Err(lang.pick("Action en cours…", "Action in progress…").to_string());
            return Controls { paused: self.paused, act: busy.clone(), send: busy };
        }
        let name = self.name.as_str();
        let act = if self.silent {
            Err(lang.pick(&format!("« {name} » ne répond pas : aucune action possible."), &format!("\"{name}\" does not answer: no action can be made.")).to_string())
        } else if self.admin_off {
            Err(action::refusal(&serde_json::json!({"error": "administration off"}), &Aim { environment: name, ..Aim::default() }, lang))
        } else {
            match self.role {
                Role::Act => Ok(()),
                Role::Read => Err(lang.pick("Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).", "Read only: this network does not open the actions (docs/ADMIN.md).").to_string()),
                Role::None => Err(lang.pick(&format!("Aucun droit dans « {name} » depuis ce réseau (docs/ADMIN.md)."), &format!("No rights in \"{name}\" from this network (docs/ADMIN.md).")).to_string()),
                Role::Unknown => Err(lang.pick("Actions non prises en charge par cet environnement.", "Actions not supported by this environment.").to_string()),
            }
        };
        Controls { paused: self.paused, act, send: Ok(()) }
    }
}

/// What is wrong in the fields of the dialog that adds an agent, each said under its field.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct AddErrors {
    /// The type.
    pub agent_type: Option<String>,
    /// The name.
    pub name: Option<String>,
    /// The saved state.
    pub saved_state: Option<String>,
}

/// JSON that cannot be read, the detail of serde in English.
fn unreadable(error: &serde_json::Error, lang: Lang) -> String {
    lang.pick(&format!("JSON illisible : {error}"), &format!("Unreadable JSON: {error}")).to_string()
}

/// The action that adds an agent, from the fields of its dialog, or what is wrong in them: a type chosen, a name, a saved
/// state that is JSON when one is written.
pub fn check_add(agent_type: &str, name: &str, saved_state: &str, lang: Lang) -> Result<Action, AddErrors> {
    let name = name.trim();
    let state = saved_state.trim();
    let read = (!state.is_empty()).then(|| serde_json::from_str::<Value>(state)).transpose();
    let errors = AddErrors {
        agent_type: agent_type.is_empty().then(|| lang.pick("Choisis un type.", "Choose a type.").to_string()),
        name: name.is_empty().then(|| lang.pick("Donne un nom à l'agent.", "Give the agent a name.").to_string()),
        saved_state: read.as_ref().err().map(|error| unreadable(error, lang)),
    };
    match read {
        Ok(saved_state) if errors == AddErrors::default() => Ok(Action::Add { agent_type: agent_type.to_string(), name: name.to_string(), saved_state }),
        _ => Err(errors),
    }
}

/// The action that sends a message to an agent, as a text or as JSON, or what is wrong in it.
pub fn check_message(agent: &str, text: &str, as_json: bool, lang: Lang) -> Result<Action, String> {
    if text.trim().is_empty() {
        return Err(lang.pick("Écris un message.", "Write a message.").to_string());
    }
    let content = if as_json { MessageContent::Json(serde_json::from_str(text).map_err(|error| unreadable(&error, lang))?) } else { MessageContent::Text(text.to_string()) };
    Ok(Action::Send { agent: agent.to_string(), content })
}

/// The tiles of the dashboard.
#[derive(Debug, Clone, PartialEq)]
pub struct Tiles {
    /// The environments online.
    pub environments: usize,
    /// The processes they run in.
    pub processes: usize,
    /// The agents, from the presences.
    pub agents: usize,
    /// The agents in transit, of the environments that answered.
    pub in_transit: usize,
    /// The messages received per second by all the environments, from two readings.
    pub messages_per_second: Option<f64>,
    /// The last values of that rate, oldest first, for the small chart.
    pub messages_history: Vec<f64>,
    /// The messages counted lost by all the environments.
    pub lost: u64,
    /// The environments that lost messages.
    pub lost_in: Vec<String>,
}

/// The agent shown on the right.
#[derive(Debug, Clone, PartialEq)]
pub struct AgentPanel {
    /// Its name.
    pub name: String,
    /// Its id.
    pub id: String,
    /// The wire name of its type, or « · ».
    pub type_name: String,
    /// Its state.
    pub state: AgentState,
    /// Its environment.
    pub environment: String,
    /// The id of its environment.
    pub environment_id: String,
    /// Its process, short.
    pub node: String,
    /// Its observables, by name, in words.
    pub observables: Vec<(String, String)>,
    /// Its saved state, as indented JSON, or nothing.
    pub saved_state: Option<String>,
}

/// How many values of the rate the small chart keeps (one per reading: a minute at one reading per second).
pub const HISTORY: usize = 60;

/// The dashboard, kept from reading to reading.
#[derive(Debug, Default)]
pub struct Dashboard {
    previous: Option<Reading>,
    current: Option<Reading>,
    history: VecDeque<f64>,
}

impl Dashboard {
    /// Take a new reading.
    pub fn update(&mut self, reading: Reading) {
        self.previous = self.current.take();
        self.current = Some(reading);
        if let Some(rate) = self.messages_per_second() {
            self.history.push_back(rate);
            while self.history.len() > HISTORY {
                self.history.pop_front();
            }
        }
    }

    /// The last reading.
    pub fn reading(&self) -> Option<&Reading> {
        self.current.as_ref()
    }

    /// The seconds between the last two readings, when there are two.
    fn elapsed(&self) -> Option<f64> {
        let (previous, current) = (self.previous.as_ref()?, self.current.as_ref()?);
        let elapsed = current.at_ms.checked_sub(previous.at_ms)? as f64 / 1000.0;
        (elapsed > 0.0).then_some(elapsed)
    }

    /// The answer `environment` of an environment in the previous reading.
    fn previous_answer(&self, id: &str) -> Option<&Value> {
        self.previous.as_ref()?.environments.iter().find(|environment| environment.info.id == id)?.environment.as_ref()
    }

    /// The messages received per second by all the environments that answered twice.
    fn messages_per_second(&self) -> Option<f64> {
        let elapsed = self.elapsed()?;
        let current = self.current.as_ref()?;
        let mut received = 0_u64;
        let mut any = false;
        for environment in &current.environments {
            if let (Some(now), Some(before)) = (environment.environment.as_ref(), self.previous_answer(&environment.info.id)) {
                received += counter(now, "received").saturating_sub(counter(before, "received"));
                any = true;
            }
        }
        any.then(|| received as f64 / elapsed)
    }

    /// The tiles; none before the first reading, nor when the last one failed: no figure for a namespace not read.
    pub fn tiles(&self) -> Option<Tiles> {
        let current = self.current.as_ref().filter(|current| current.error.is_none())?;
        let mut nodes: Vec<&str> = current.environments.iter().map(|environment| environment.info.node_id.as_str()).collect();
        nodes.sort_unstable();
        nodes.dedup();
        let lost_in: Vec<String> = current
            .environments
            .iter()
            .filter(|environment| environment.environment.as_ref().is_some_and(|answer| counter(answer, "lost") > 0))
            .map(|environment| environment.info.name.clone())
            .collect();
        Some(Tiles {
            environments: current.environments.len(),
            processes: nodes.len(),
            agents: current.environments.iter().map(EnvironmentReading::agent_count).sum(),
            in_transit: current.environments.iter().flat_map(|environment| environment.agents.iter().flatten()).filter(|agent| agent.state == AgentState::Transit).count(),
            messages_per_second: self.messages_per_second(),
            messages_history: self.history.iter().copied().collect(),
            lost: current.environments.iter().filter_map(|environment| environment.environment.as_ref()).map(|answer| counter(answer, "lost")).sum(),
            lost_in,
        })
    }

    /// The cards of the environments, in the order of their names.
    pub fn cards(&self, lang: Lang) -> Vec<EnvironmentCard> {
        let Some(current) = self.current.as_ref() else {
            return Vec::new();
        };
        let elapsed = self.elapsed();
        current
            .environments
            .iter()
            .map(|environment| {
                let answer = environment.environment.as_ref();
                let off = answer.and_then(|answer| answer["error"].as_str()) == Some("administration off");
                // A refusal (administration off, the role none) has no mode and no boundaries
                let refused = answer.is_some_and(|answer| answer.get("error").is_some());
                let paused = answer.is_some_and(|answer| answer["paused"] == true);
                // Held, paused or with no agent, it plays no turn: its boundaries count the times it woke to answer
                let held = paused || environment.agent_count() == 0;
                let turns_per_second = match (answer, self.previous_answer(&environment.info.id), elapsed) {
                    (Some(_), Some(_), Some(_)) if held && !refused => Some(0.0),
                    (Some(now), Some(before), Some(elapsed)) if !refused => {
                        let boundaries = |answer: &Value| answer["boundaries"].as_u64().unwrap_or(0);
                        Some(boundaries(now).saturating_sub(boundaries(before)) as f64 / elapsed)
                    }
                    _ => None,
                };
                let states = environment.agents.as_ref().map(|agents| {
                    let count = |state: AgentState| agents.iter().filter(|agent| agent.state == state).count();
                    (count(AgentState::Alive), count(AgentState::Transit), count(AgentState::Dead))
                });
                EnvironmentCard {
                    id: environment.info.id.clone(),
                    name: environment.info.name.clone(),
                    mode: answer.filter(|_| !refused).map_or_else(|| "·".to_string(), |answer| mode(answer, lang)),
                    agents: environment.agent_count(),
                    states,
                    turns_per_second,
                    lost: answer.map_or(0, |answer| counter(answer, "lost")),
                    node: short_node(&environment.info.node_id),
                    silent: answer.is_none(),
                    admin_off: off,
                    paused,
                    role: Role::of(answer),
                    types: environment.types.clone(),
                }
            })
            .collect()
    }

    /// The agents of an environment whose name contains the search, in the order of their names; case ignored in both.
    pub fn agents(&self, environment_id: &str, search: &str) -> Vec<AgentRow> {
        let search = search.trim().to_lowercase();
        let mut agents: Vec<AgentRow> = self
            .current
            .iter()
            .flat_map(|reading| reading.environments.iter())
            .filter(|environment| environment.info.id == environment_id)
            .flat_map(|environment| environment.agents.iter().flatten().cloned())
            .filter(|agent| search.is_empty() || agent.name.to_lowercase().contains(&search))
            .collect();
        agents.sort_by(|left, right| left.name.to_lowercase().cmp(&right.name.to_lowercase()).then_with(|| left.id.cmp(&right.id)));
        agents
    }

    /// The environments an agent of a type can move to, by id and name, in the order of their names: the others of the
    /// namespace that accept its type; or why it cannot travel.
    pub fn destinations(&self, environment_id: &str, agent_type: Option<&str>, lang: Lang) -> Result<Vec<(String, String)>, String> {
        let Some(agent_type) = agent_type else {
            return Err(lang.pick("Son type n'est pas enregistré : il ne peut pas voyager.", "Its type is not registered: it cannot travel.").to_string());
        };
        let mut found: Vec<(String, String)> = self
            .current
            .iter()
            .flat_map(|reading| reading.environments.iter())
            .filter(|environment| environment.info.id != environment_id && environment.types.as_ref().is_some_and(|types| types.iter().any(|accepted| accepted == agent_type)))
            .map(|environment| (environment.info.id.clone(), environment.info.name.clone()))
            .collect();
        found.sort_by(|left, right| left.1.to_lowercase().cmp(&right.1.to_lowercase()).then_with(|| left.0.cmp(&right.0)));
        if found.is_empty() {
            return Err(lang.pick(&format!("Aucun autre environnement n'accepte le type {agent_type}."), &format!("No other environment accepts the type {agent_type}.")).to_string());
        }
        Ok(found)
    }

    /// The agent selected, from the last answer `agent`.
    pub fn agent(&self, lang: Lang) -> Option<AgentPanel> {
        let current = self.current.as_ref()?;
        let (environment_id, answer) = current.agent.as_ref()?;
        if answer.get("error").is_some() {
            return None;
        }
        let environment = current.environments.iter().find(|environment| &environment.info.id == environment_id)?;
        let observables = answer["observables"]
            .as_object()
            .map(|observables| observables.iter().map(|(name, observed)| (name.clone(), value(observed, lang))).collect())
            .unwrap_or_default();
        Some(AgentPanel {
            name: answer["name"].as_str().unwrap_or_default().to_string(),
            id: answer["id"].as_str().unwrap_or_default().to_string(),
            type_name: answer["type"].as_str().unwrap_or("·").to_string(),
            state: AgentState::of(&answer["state"]),
            environment: environment.info.name.clone(),
            environment_id: environment.info.id.clone(),
            node: short_node(&environment.info.node_id),
            observables,
            saved_state: (!answer["saved_state"].is_null()).then(|| serde_json::to_string_pretty(&answer["saved_state"]).unwrap_or_default()),
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn info(id: &str, name: &str, node: &str, agents: usize) -> EnvironmentInfo {
        EnvironmentInfo { id: id.into(), name: name.into(), node_id: node.into(), agents, timestamp_ms: 0, version: (1, 1) }
    }

    fn answer(boundaries: u64, received: u64, lost: u64) -> Value {
        json!({"cam-admin": 1, "op": "environment", "mode": "parallel", "boundaries": boundaries, "statistics": {"received": received, "lost": lost}})
    }

    fn agents() -> Vec<AgentRow> {
        AgentRow::of_answer(&json!({"agents": [
            {"id": "b2", "name": "borne-02", "type": "BorneRecharge", "state": "alive"},
            {"id": "b1", "name": "borne-01", "type": null, "state": "transit"},
            {"id": "p1", "name": "Pompe-Nord", "type": "Pompe", "state": "dead"}]}))
    }

    fn reading(at_ms: u64, boundaries: u64, received: u64, lost: u64) -> Reading {
        Reading {
            at_ms,
            namespace: "site".into(),
            network: None,
            processes: 2,
            environments: vec![
                EnvironmentReading { info: info("e1", "bornes", "4c6a4504-aaaa", 3), environment: Some(answer(boundaries, received, 0)), agents: Some(agents()), types: None },
                EnvironmentReading { info: info("e2", "stockage", "9e1b77d2-bbbb", 1), environment: Some(answer(boundaries / 2, received, lost)), agents: None, types: None },
            ],
            agent: None,
            error: None,
        }
    }

    #[test]
    fn the_rates_come_from_two_readings_and_never_from_one() {
        let mut dashboard = Dashboard::default();
        dashboard.update(reading(0, 100, 1000, 0));
        assert_eq!(dashboard.tiles().unwrap().messages_per_second, None);
        assert_eq!(dashboard.cards(Lang::Fr)[0].turns_per_second, None);
        dashboard.update(reading(2000, 148, 1400, 2));
        let tiles = dashboard.tiles().unwrap();
        // 2 x 400 messages in 2 s
        assert_eq!(tiles.messages_per_second, Some(400.0));
        assert_eq!(tiles.messages_history, [400.0]);
        assert_eq!(dashboard.cards(Lang::Fr)[0].turns_per_second, Some(24.0));
        assert_eq!(dashboard.cards(Lang::Fr)[1].turns_per_second, Some(12.0));
    }

    #[test]
    fn a_held_environment_plays_no_turn_whatever_its_boundaries_say() {
        // Paused, or with no agent, it still wakes to answer and counts a boundary each time: no turn is played
        let held = |at_ms, boundaries| {
            let mut reading = reading(at_ms, boundaries, 0, 0);
            reading.environments[0].environment.as_mut().unwrap()["paused"] = json!(true);
            reading.environments[1].info.agents = 0;
            reading
        };
        let mut dashboard = Dashboard::default();
        dashboard.update(held(0, 100));
        dashboard.update(held(2000, 148));
        let cards = dashboard.cards(Lang::Fr);
        assert_eq!((cards[0].paused, cards[0].turns_per_second), (true, Some(0.0)));
        assert_eq!((cards[1].agents, cards[1].turns_per_second), (0, Some(0.0)));
    }

    #[test]
    fn the_tiles_count_environments_processes_agents_and_lost_messages() {
        let mut dashboard = Dashboard::default();
        dashboard.update(reading(0, 0, 0, 2));
        let tiles = dashboard.tiles().unwrap();
        assert_eq!((tiles.environments, tiles.processes, tiles.agents, tiles.in_transit), (2, 2, 4, 1));
        assert_eq!((tiles.lost, tiles.lost_in.clone()), (2, vec!["stockage".to_string()]));
    }

    #[test]
    fn the_agents_are_counted_from_their_answer_when_the_presence_is_older() {
        // A presence sent before the agents were added says 0; the answer `agents` lists 3: the tile and the card say 3
        let mut dashboard = Dashboard::default();
        let mut early = reading(0, 0, 0, 0);
        early.environments[0].info.agents = 0;
        dashboard.update(early);
        assert_eq!(dashboard.tiles().unwrap().agents, 4);
        assert_eq!(dashboard.cards(Lang::Fr)[0].agents, 3);
    }

    #[test]
    fn the_errors_of_a_network_are_said_as_cam_says_them() {
        let unreachable = Error::new(ErrorKind::Unreachable, "no zenoh peer reached at tcp/10.0.0.2:7447");
        assert_eq!(said(&unreachable, "site", Lang::Fr), "Réseau injoignable : no zenoh peer reached at tcp/10.0.0.2:7447");
        assert_eq!(said(&unreachable, "site", Lang::En), "Network not reached: no zenoh peer reached at tcp/10.0.0.2:7447");
        assert_eq!(said(&Error::new(ErrorKind::InvalidUrl, "unknown zenoh mode: router"), "site", Lang::Fr), "URL refusée : unknown zenoh mode: router");
    }

    #[test]
    fn a_namespace_that_could_not_be_read_has_no_tiles() {
        let mut dashboard = Dashboard::default();
        dashboard.update(reading(0, 0, 0, 0));
        dashboard.update(Reading { at_ms: 1000, namespace: "site".into(), error: Some(Error::new(ErrorKind::Timeout, "no answer")), ..Reading::default() });
        assert!(dashboard.tiles().is_none());
        assert_eq!(said(dashboard.reading().unwrap().error.as_ref().unwrap(), "site", Lang::Fr), "Pas de réponse à temps (no answer)");
    }

    #[test]
    fn a_card_counts_its_agents_by_state_and_shows_its_mode_and_process() {
        let mut dashboard = Dashboard::default();
        dashboard.update(reading(0, 0, 0, 0));
        let card = &dashboard.cards(Lang::Fr)[0];
        assert_eq!((card.states, card.mode.as_str(), card.node.as_str()), (Some((1, 1, 1)), "Parallèle", "4c6a4504"));
        assert_eq!(dashboard.cards(Lang::En)[0].mode, "Parallel");
        assert_eq!(dashboard.cards(Lang::Fr)[1].states, None);
    }

    #[test]
    fn an_environment_that_does_not_answer_or_whose_administration_is_off_says_so() {
        let mut current = reading(0, 0, 0, 0);
        current.environments[0].environment = None;
        current.environments[1].environment = Some(json!({"cam-admin": 1, "error": "administration off"}));
        let mut dashboard = Dashboard::default();
        dashboard.update(current);
        let cards = dashboard.cards(Lang::Fr);
        assert!(cards[0].silent && !cards[0].admin_off && cards[0].mode == "·");
        assert!(!cards[1].silent && cards[1].admin_off && cards[1].mode == "·");
    }

    #[test]
    fn the_agents_are_sorted_by_name_and_filtered_by_a_part_of_it() {
        let mut dashboard = Dashboard::default();
        dashboard.update(reading(0, 0, 0, 0));
        let names = |search: &str| dashboard.agents("e1", search).into_iter().map(|agent| agent.name).collect::<Vec<_>>();
        assert_eq!(names(""), ["borne-01", "borne-02", "Pompe-Nord"]);
        assert_eq!(names("BORNE"), ["borne-01", "borne-02"]);
        assert_eq!(names("pompe"), ["Pompe-Nord"]);
        assert!(names("vanne").is_empty());
        assert!(dashboard.agents("unknown", "").is_empty());
    }

    #[test]
    fn the_agent_panel_says_its_values_in_the_language_asked() {
        let mut current = reading(0, 0, 0, 0);
        current.agent = Some(("e1".into(), json!({"cam-admin": 1, "op": "agent", "id": "b2", "name": "borne-02", "type": "BorneRecharge", "state": "alive",
            "observables": {"puissance_kw": 22.0, "branche": true, "compteur": 12345}, "saved_state": {"session_kwh": 14.6}})));
        let mut dashboard = Dashboard::default();
        dashboard.update(current);
        let panel = dashboard.agent(Lang::Fr).unwrap();
        assert_eq!((panel.environment.as_str(), panel.node.as_str(), panel.type_name.as_str()), ("bornes", "4c6a4504", "BorneRecharge"));
        assert_eq!(panel.observables, [("branche".to_string(), "oui".to_string()), ("compteur".into(), "12\u{202f}345".into()), ("puissance_kw".into(), "22,0".into())]);
        assert_eq!(dashboard.agent(Lang::En).unwrap().observables[2].1, "22.0");
        assert!(panel.saved_state.unwrap().contains("\"session_kwh\": 14.6"));
    }

    #[test]
    fn numbers_take_the_marks_of_the_language() {
        assert_eq!(number(1234567.0, 0, Lang::Fr), "1\u{202f}234\u{202f}567");
        assert_eq!(number(1234.5, 1, Lang::En), "1,234.5");
        assert_eq!(number(-0.25, 2, Lang::Fr), "-0,25");
        assert_eq!(value(&json!(null), Lang::Fr), "·");
        assert_eq!(value(&json!([1, 2]), Lang::Fr), "[1,2]");
    }

    /// A card of the first environment, its answer `environment` given.
    fn card_of(answer: Option<Value>) -> EnvironmentCard {
        let mut current = reading(0, 0, 0, 0);
        current.environments[0].environment = answer;
        let mut dashboard = Dashboard::default();
        dashboard.update(current);
        dashboard.cards(Lang::Fr).remove(0)
    }

    #[test]
    fn the_role_and_the_pause_of_a_card_come_from_its_answer() {
        let card = card_of(Some(json!({"cam-admin": 1, "op": "environment", "mode": "parallel", "paused": true, "role": "act"})));
        assert_eq!((card.paused, card.role), (true, Role::Act));
        assert_eq!(card_of(Some(json!({"cam-admin": 1, "op": "environment", "paused": false, "role": "read"}))).role, Role::Read);
        // An environment older than the actions says no role
        assert_eq!(card_of(Some(answer(0, 0, 0))).role, Role::Unknown);
        // The role none refuses even `environment`: no mode, no rate from a refusal
        let refused = card_of(Some(json!({"cam-admin": 1, "op": "environment", "error": "not allowed", "role": "none"})));
        assert_eq!((refused.role, refused.mode.as_str(), refused.turns_per_second), (Role::None, "·", None));
        assert_eq!(card_of(None).role, Role::Unknown);
    }

    #[test]
    fn the_controls_say_what_can_be_done_or_why_not() {
        let with = |answer: Option<Value>, busy: bool, lang: Lang| card_of(answer).controls(busy, lang);
        let acting = json!({"cam-admin": 1, "op": "environment", "paused": true, "role": "act"});
        assert_eq!(with(Some(acting.clone()), false, Lang::Fr), Controls { paused: true, act: Ok(()), send: Ok(()) });
        let busy = Err("Action en cours…".to_string());
        assert_eq!(with(Some(acting), true, Lang::Fr), Controls { paused: true, act: busy.clone(), send: busy });
        let reason = |answer: Option<Value>, lang: Lang| with(answer, false, lang).act.unwrap_err();
        assert_eq!(reason(Some(json!({"cam-admin": 1, "op": "environment", "role": "read"})), Lang::Fr), "Lecture seule : ce réseau n'ouvre pas les actions (docs/ADMIN.md).");
        assert_eq!(reason(Some(json!({"cam-admin": 1, "op": "environment", "role": "read"})), Lang::En), "Read only: this network does not open the actions (docs/ADMIN.md).");
        assert_eq!(reason(Some(answer(0, 0, 0)), Lang::Fr), "Actions non prises en charge par cet environnement.");
        assert_eq!(reason(Some(json!({"cam-admin": 1, "error": "administration off"})), Lang::Fr), "L'administration est coupée dans « bornes ».");
        assert_eq!(reason(Some(json!({"cam-admin": 1, "op": "environment", "error": "not allowed", "role": "none"})), Lang::Fr), "Aucun droit dans « bornes » depuis ce réseau (docs/ADMIN.md).");
        assert_eq!(reason(None, Lang::En), "\"bornes\" does not answer: no action can be made.");
        // A message is not an action of the channel: a reader sends one
        assert_eq!(with(Some(json!({"cam-admin": 1, "op": "environment", "role": "read"})), false, Lang::Fr).send, Ok(()));
    }

    #[test]
    fn an_agent_goes_only_to_another_environment_that_accepts_its_type() {
        let mut current = reading(0, 0, 0, 0);
        current.environments[0].types = Some(vec!["BorneRecharge".into(), "Pompe".into()]);
        current.environments[1].types = Some(vec!["Batterie".into(), "BorneRecharge".into()]);
        current.environments.push(EnvironmentReading { info: info("e3", "atelier", "9e1b77d2-bbbb", 0), environment: None, agents: None, types: Some(vec!["BorneRecharge".into()]) });
        current.environments.push(EnvironmentReading { info: info("e4", "ancien", "9e1b77d2-bbbb", 0), environment: None, agents: None, types: None });
        let mut dashboard = Dashboard::default();
        dashboard.update(current);
        let found = dashboard.destinations("e1", Some("BorneRecharge"), Lang::Fr).unwrap();
        assert_eq!(found, [("e3".to_string(), "atelier".to_string()), ("e2".into(), "stockage".into())]);
        assert_eq!(dashboard.destinations("e1", Some("Pompe"), Lang::Fr).unwrap_err(), "Aucun autre environnement n'accepte le type Pompe.");
        assert_eq!(dashboard.destinations("e1", Some("Pompe"), Lang::En).unwrap_err(), "No other environment accepts the type Pompe.");
        assert_eq!(dashboard.destinations("e1", None, Lang::Fr).unwrap_err(), "Son type n'est pas enregistré : il ne peut pas voyager.");
    }

    #[test]
    fn the_fields_of_an_action_are_read_before_anything_is_sent() {
        let errors = check_add("", " ", "", Lang::Fr).unwrap_err();
        assert_eq!((errors.agent_type.as_deref(), errors.name.as_deref(), errors.saved_state), (Some("Choisis un type."), Some("Donne un nom à l'agent."), None));
        let errors = check_add("Display", "display-2", "{\"last\":", Lang::Fr).unwrap_err();
        assert!(errors.saved_state.as_deref().is_some_and(|said| said.starts_with("JSON illisible : ")), "{errors:?}");
        assert!(errors.agent_type.is_none() && errors.name.is_none());
        assert_eq!(
            check_add("Display", " display-2 ", r#"{"last": "hi"}"#, Lang::Fr),
            Ok(Action::Add { agent_type: "Display".into(), name: "display-2".into(), saved_state: Some(json!({"last": "hi"})) })
        );
        assert_eq!(check_add("Display", "display-2", "  ", Lang::En), Ok(Action::Add { agent_type: "Display".into(), name: "display-2".into(), saved_state: None }));
        assert_eq!(check_message("A1", "bonjour", false, Lang::Fr), Ok(Action::Send { agent: "A1".into(), content: MessageContent::Text("bonjour".into()) }));
        assert_eq!(check_message("A1", r#"{"n": 1}"#, true, Lang::Fr), Ok(Action::Send { agent: "A1".into(), content: MessageContent::Json(json!({"n": 1})) }));
        assert!(check_message("A1", "{", true, Lang::En).unwrap_err().starts_with("Unreadable JSON: "));
        assert_eq!(check_message("A1", "", false, Lang::Fr).unwrap_err(), "Écris un message.");
    }

    #[test]
    fn the_history_of_the_rate_keeps_a_minute() {
        let mut dashboard = Dashboard::default();
        for second in 0..=(HISTORY as u64 + 5) {
            dashboard.update(reading(second * 1000, second, second * 10, 0));
        }
        let history = dashboard.tiles().unwrap().messages_history;
        assert_eq!(history.len(), HISTORY);
        assert!(history.iter().all(|rate| (*rate - 20.0).abs() < 1e-9));
    }
}
