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

//! The scenario file: the environments of a namespace by name, their agents by name and type, and the state each one
//! saved (what its `save_state()` gives), in JSON with its version, `"cam-scenario": 1`. The window saves the namespace
//! it reads into one and loads one back into the environments of the same names; the example Wanderers starts from one
//! (`--scenario`). A job does it over the readings and the outcomes of the window: saving pauses the environments an
//! instant, where the window may act, so that an agent on its way from one to another is neither missed nor written
//! twice; loading pauses them, replaces the agents of the environments the file names, then lets them run again.

use crate::scene::WanderersReading;
// Defined with the scene, which reads the states; its path here stays
pub use crate::scene::SavedStates;
use cam_console::app::quoted;
use cam_console::model::{AgentRow, AgentState, EnvironmentReading, Lang, Reading, counted, number};
use cam_console::reader::{Act, Action, Names, Outcome};
use serde_json::{Value, json};
use std::collections::{HashMap, HashSet};
use std::io::ErrorKind;
use std::path::{Path, PathBuf};

/// The version of the file this window writes and reads.
pub const VERSION: u64 = 1;

/// The readings a job waits at most, for the environments to be still or for the states it asked: then it gives up.
pub const JOB_READINGS: u32 = 30;

/// An agent of a scenario.
#[derive(Debug, Clone, PartialEq)]
pub struct SavedAgent {
    /// Its name.
    pub name: String,
    /// The wire name of its type.
    pub agent_type: String,
    /// What its `save_state()` gave; none when the file gives none: it starts as its constructor makes it.
    pub saved_state: Option<Value>,
}

/// An environment of a scenario.
#[derive(Debug, Clone, PartialEq)]
pub struct SavedEnvironment {
    /// Its name.
    pub name: String,
    /// Its agents.
    pub agents: Vec<SavedAgent>,
}

/// A scenario: environments by name, and their agents.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Scenario {
    /// The environments, in the order of the file.
    pub environments: Vec<SavedEnvironment>,
}

/// What is wrong in a text that should be a scenario.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Flaw {
    /// Not JSON: what the parser said.
    Json(String),
    /// No version.
    NoVersion,
    /// No environment.
    NoEnvironments,
    /// An environment without a name.
    EnvironmentName,
    /// Two environments of the same name.
    TwoEnvironments(String),
    /// The agents of an environment, by its name, are not a list.
    Agents(String),
    /// An agent of an environment, by its name, without a name.
    AgentName(String),
    /// An agent, by its name, without a type.
    AgentType(String),
    /// The saved state of an agent, by its name, is not an object.
    SavedState(String),
}

impl Flaw {
    /// The flaw in words.
    pub fn said(&self, lang: Lang) -> String {
        match self {
            Self::Json(message) => lang.pick(&format!("ce n'est pas du JSON ({message})"), &format!("it is not JSON ({message})")).to_string(),
            Self::NoVersion => lang.pick("pas de version « cam-scenario »", "no \"cam-scenario\" version").to_string(),
            Self::NoEnvironments => lang.pick("aucun environnement", "no environment").to_string(),
            Self::EnvironmentName => lang.pick("un environnement sans nom", "an environment without a name").to_string(),
            Self::TwoEnvironments(name) => {
                let name = quoted(name, lang);
                lang.pick(&format!("deux environnements nommés {name}"), &format!("two environments named {name}")).to_string()
            }
            Self::Agents(environment) => {
                let environment = quoted(environment, lang);
                lang.pick(&format!("les agents de {environment} ne sont pas une liste"), &format!("the agents of {environment} are not a list")).to_string()
            }
            Self::AgentName(environment) => {
                let environment = quoted(environment, lang);
                lang.pick(&format!("un agent de {environment} sans nom"), &format!("an agent of {environment} without a name")).to_string()
            }
            Self::AgentType(agent) => {
                let agent = quoted(agent, lang);
                lang.pick(&format!("l'agent {agent} sans type"), &format!("the agent {agent} without a type")).to_string()
            }
            Self::SavedState(agent) => {
                let agent = quoted(agent, lang);
                lang.pick(&format!("l'état enregistré de {agent} n'est pas un objet"), &format!("the saved state of {agent} is not an object")).to_string()
            }
        }
    }
}

/// Why a scenario could not be read or written.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ScenarioError {
    /// The file could not be read: the kind of the error of the system, and its words.
    Unreadable(PathBuf, ErrorKind, String),
    /// The file could not be written.
    Unwritable(PathBuf, ErrorKind, String),
    /// The text of the file is not a scenario.
    NotAScenario(PathBuf, Flaw),
    /// A scenario of another version.
    Version(PathBuf, u64),
}

/// Removes the file beside a scenario that could not be written.
#[expect(clippy::let_underscore_must_use, reason = "the error of the writing is the one to say")]
fn remove_unfinished(beside: &Path) {
    let _ = std::fs::remove_file(beside);
}

/// An error of the system in words: the usual ones said, the others as the system says them.
fn system(kind: ErrorKind, message: &str, lang: Lang) -> String {
    match kind {
        ErrorKind::NotFound => lang.pick("il n'existe pas", "it does not exist").to_string(),
        ErrorKind::PermissionDenied => lang.pick("accès refusé", "access denied").to_string(),
        ErrorKind::IsADirectory => lang.pick("c'est un dossier", "it is a folder").to_string(),
        _ => message.to_string(),
    }
}

impl ScenarioError {
    /// The error in words, as the banner says it.
    pub fn said(&self, lang: Lang) -> String {
        match self {
            Self::Unreadable(path, kind, message) => {
                let (path, why) = (path.display(), system(*kind, message, lang));
                lang.pick(&format!("Le fichier {path} ne se lit pas : {why}."), &format!("The file {path} cannot be read: {why}.")).to_string()
            }
            Self::Unwritable(path, kind, message) => {
                let (path, why) = (path.display(), system(*kind, message, lang));
                lang.pick(&format!("Le fichier {path} ne s'écrit pas : {why}."), &format!("The file {path} cannot be written: {why}.")).to_string()
            }
            Self::NotAScenario(path, flaw) => {
                let (path, flaw) = (path.display(), flaw.said(lang));
                lang.pick(&format!("{path} n'est pas un scénario : {flaw}."), &format!("{path} is not a scenario: {flaw}.")).to_string()
            }
            Self::Version(path, version) => {
                let path = path.display();
                lang.pick(&format!("{path} est un scénario de version {version} ; cette fenêtre lit la version {VERSION}."), &format!("{path} is a scenario of version {version}; this window reads version {VERSION}.")).to_string()
            }
        }
    }
}

impl SavedAgent {
    /// The agent as the file holds it: no `saved_state` when it has none.
    fn to_json(&self) -> Value {
        let mut agent = json!({"name": self.name, "type": self.agent_type});
        if let Some(state) = &self.saved_state {
            agent["saved_state"] = state.clone();
        }
        agent
    }

    /// An agent of an environment of the file, by its name, or what is wrong in it.
    fn of_json(agent: &Value, environment: &str) -> Result<Self, Flaw> {
        let name = agent.get("name").and_then(Value::as_str).ok_or_else(|| Flaw::AgentName(environment.into()))?;
        let agent_type = agent.get("type").and_then(Value::as_str).ok_or_else(|| Flaw::AgentType(name.into()))?;
        // An object, as the example Wanderers reads it: `save_state()` gives one
        let saved_state = match agent.get("saved_state") {
            None => None,
            Some(state) if state.is_object() => Some(state.clone()),
            Some(_) => return Err(Flaw::SavedState(name.into())),
        };
        Ok(Self { name: name.into(), agent_type: agent_type.into(), saved_state })
    }
}

impl Scenario {
    /// The agents of every environment.
    pub fn agents(&self) -> usize {
        self.environments.iter().map(|environment| environment.agents.len()).sum()
    }

    /// The scenario as JSON, as the file holds it.
    pub fn to_json(&self) -> Value {
        let environments: Vec<Value> = self.environments.iter().map(|environment| json!({"name": environment.name, "agents": environment.agents.iter().map(SavedAgent::to_json).collect::<Vec<_>>()})).collect();
        json!({"cam-scenario": VERSION, "environments": environments})
    }

    /// The text of the file: an environment by block, an agent by line, its fields in the order a person reads them
    /// (name, type, state).
    pub fn text(&self) -> String {
        let mut text = format!("{{\n  \"cam-scenario\": {VERSION},\n  \"environments\": [");
        for (rank, environment) in self.environments.iter().enumerate() {
            text += if rank == 0 { "\n" } else { ",\n" };
            text += &format!("    {{\n      \"name\": {},\n      \"agents\": [", Value::from(environment.name.as_str()));
            for (rank, agent) in environment.agents.iter().enumerate() {
                text += if rank == 0 { "\n" } else { ",\n" };
                text += &format!("        {{\"name\": {}, \"type\": {}", Value::from(agent.name.as_str()), Value::from(agent.agent_type.as_str()));
                if let Some(state) = &agent.saved_state {
                    text += &format!(", \"saved_state\": {state}");
                }
                text += "}";
            }
            text += if environment.agents.is_empty() { "]\n    }" } else { "\n      ]\n    }" };
        }
        text += "\n  ]\n}\n";
        text
    }

    /// The scenario of the text of a file, or what is wrong in it.
    pub fn of_text(text: &str, path: &Path) -> Result<Self, ScenarioError> {
        let flaw = |flaw| ScenarioError::NotAScenario(path.to_path_buf(), flaw);
        let value: Value = serde_json::from_str(text).map_err(|error| flaw(Flaw::Json(error.to_string())))?;
        let version = value.get("cam-scenario").and_then(Value::as_u64).ok_or_else(|| flaw(Flaw::NoVersion))?;
        if version != VERSION {
            return Err(ScenarioError::Version(path.to_path_buf(), version));
        }
        let environments = value.get("environments").and_then(Value::as_array).filter(|environments| !environments.is_empty()).ok_or_else(|| flaw(Flaw::NoEnvironments))?;
        let mut scenario = Self::default();
        for environment in environments {
            let name = environment.get("name").and_then(Value::as_str).ok_or_else(|| flaw(Flaw::EnvironmentName))?;
            if scenario.environments.iter().any(|known| known.name == name) {
                return Err(flaw(Flaw::TwoEnvironments(name.into())));
            }
            let agents = match environment.get("agents") {
                None => Vec::new(),
                Some(Value::Array(agents)) => agents.iter().map(|agent| SavedAgent::of_json(agent, name)).collect::<Result<_, _>>().map_err(flaw)?,
                Some(_) => return Err(flaw(Flaw::Agents(name.into()))),
            };
            scenario.environments.push(SavedEnvironment { name: name.into(), agents });
        }
        Ok(scenario)
    }

    /// The scenario of a file.
    pub fn read(path: &Path) -> Result<Self, ScenarioError> {
        let text = std::fs::read_to_string(path).map_err(|error| ScenarioError::Unreadable(path.to_path_buf(), error.kind(), error.to_string()))?;
        Self::of_text(&text, path)
    }

    /// Write the scenario to a file: first beside it (its name and `.tmp`), then renamed over it, so that a file is
    /// never half written. Gives the full path written.
    pub fn write(&self, path: &Path) -> Result<PathBuf, ScenarioError> {
        let unwritable = |error: std::io::Error| ScenarioError::Unwritable(path.to_path_buf(), error.kind(), error.to_string());
        let full = std::path::absolute(path).map_err(unwritable)?;
        let mut beside = full.clone().into_os_string();
        beside.push(".tmp");
        let beside = PathBuf::from(beside);
        if let Err(error) = std::fs::write(&beside, self.text()).and_then(|()| std::fs::rename(&beside, &full)) {
            remove_unfinished(&beside);
            return Err(unwritable(error));
        }
        Ok(full)
    }

    /// The scenario of a reading and of the states of its agents: each agent written once, where it is alive, or where
    /// it is on its way when it is alive nowhere; the names of the agents left out, with no type or no state saved.
    pub fn of_reading(reading: &WanderersReading, states: &SavedStates) -> (Self, Vec<String>) {
        // Where each agent is written, by its id: the environment, and true where it is alive
        let mut chosen: HashMap<&str, (&str, bool)> = HashMap::new();
        for environment in &reading.reading.environments {
            for row in environment.agents.iter().flatten() {
                let alive = match row.state {
                    AgentState::Alive => true,
                    AgentState::Transit => false,
                    _ => continue,
                };
                if chosen.get(row.id.as_str()).is_none_or(|(_, there)| alive && !there) {
                    chosen.insert(&row.id, (&environment.info.id, alive));
                }
            }
        }
        let mut scenario = Self::default();
        let mut left = Vec::new();
        for environment in &reading.reading.environments {
            let mut agents = Vec::new();
            for row in environment.agents.iter().flatten() {
                if chosen.get(row.id.as_str()).is_none_or(|(there, _)| *there != environment.info.id) {
                    continue;
                }
                chosen.remove(row.id.as_str());
                let state = states.get(&(environment.info.id.clone(), row.id.clone())).filter(|state| state.is_object());
                match (&row.type_name, state) {
                    (Some(agent_type), Some(state)) => agents.push(SavedAgent { name: row.name.clone(), agent_type: agent_type.clone(), saved_state: Some(state.clone()) }),
                    _ => left.push(row.name.clone()),
                }
            }
            scenario.environments.push(SavedEnvironment { name: environment.info.name.clone(), agents });
        }
        (scenario, left)
    }
}

/// What loading a scenario does here: the environments of the file found in the namespace, by name, and those not
/// found.
#[derive(Debug, Clone, PartialEq)]
pub struct LoadPlan {
    /// The environments found, by the id of the environment of the same name, with what the file gives them.
    pub found: Vec<(String, SavedEnvironment)>,
    /// The environments of the file not found here.
    pub missing: Vec<SavedEnvironment>,
}

impl LoadPlan {
    /// What loading the scenario does in the namespace of a reading.
    pub fn of(scenario: &Scenario, reading: &Reading) -> Self {
        let mut plan = Self { found: Vec::new(), missing: scenario.environments.clone() };
        plan.find(reading);
        plan
    }

    /// The environments missing that a reading lists, found: true when none is missing any more.
    fn find(&mut self, reading: &Reading) -> bool {
        for environment in std::mem::take(&mut self.missing) {
            match reading.environments.iter().find(|here| here.info.name == environment.name) {
                Some(here) => self.found.push((here.info.id.clone(), environment)),
                None => self.missing.push(environment),
            }
        }
        self.missing.is_empty()
    }

    /// The environments of the file not found here, in words: each is created first, then given its agents.
    pub fn missing_said(&self, lang: Lang) -> Vec<String> {
        self.missing
            .iter()
            .map(|environment| {
                let name = quoted(&environment.name, lang);
                let with = match environment.agents.len() {
                    0 => String::new(),
                    count => {
                        let agents = counted(count, lang, ("agent", "agents"), ("agent", "agents"));
                        lang.pick(&format!(", avec {agents}"), &format!(", with {agents}")).to_string()
                    }
                };
                lang.pick(&format!("{name} n'existe pas ici : elle est créée d'abord{with}."), &format!("{name} does not exist here: it is created first{with}.")).to_string()
            })
            .collect()
    }

    /// The agents the file adds.
    pub fn added(&self) -> usize {
        self.found.iter().map(|(_, environment)| environment.agents.len()).sum()
    }

    /// The agents alive in the environments found, as a reading shows them.
    fn alive<'r>(&self, reading: &'r Reading) -> impl Iterator<Item = (&'r EnvironmentReading, &'r AgentRow)> {
        let found: Vec<&str> = self.found.iter().map(|(id, _)| id.as_str()).collect();
        reading.environments.iter().filter(move |environment| found.contains(&environment.info.id.as_str())).flat_map(|environment| environment.agents.iter().flatten().filter(|row| row.state == AgentState::Alive).map(move |row| (environment, row)))
    }

    /// The agents the environments found have in a reading: removed by the loading.
    pub fn removed(&self, reading: &Reading) -> usize {
        self.alive(reading).count()
    }

    /// The removals of the agents of the environments found, then the additions of those of the file, from a reading
    /// where nothing moves: all the removals first, so that an agent of the file is never added beside one of its name.
    pub fn acts(&self, reading: &Reading) -> Vec<Act> {
        let removals = self.alive(reading).map(|(environment, row)| Act {
            environment: environment.info.id.clone(),
            action: Action::Remove { agent: row.id.clone() },
            names: Names { environment: environment.info.name.clone(), agent: row.name.clone(), ..Names::default() },
        });
        let additions = self.found.iter().flat_map(|(id, environment)| {
            environment.agents.iter().map(move |agent| Act {
                environment: id.clone(),
                action: Action::Add { agent_type: agent.agent_type.clone(), name: agent.name.clone(), saved_state: agent.saved_state.clone() },
                names: Names { environment: environment.name.clone(), agent: agent.name.clone(), agent_type: agent.agent_type.clone(), ..Names::default() },
            })
        });
        removals.chain(additions).collect()
    }
}

/// What a job does: save to a file, or load a scenario read from one.
#[derive(Debug, Clone, PartialEq)]
enum Task {
    Save(PathBuf),
    Load(LoadPlan),
}

/// Where a job is.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum Phase {
    /// The environments of a loading missing here asked, the outcomes awaited.
    Creating,
    /// The environments created, a reading that lists them awaited.
    Appearing,
    /// The first reading after it began awaited: the one that says which environments run (an older one may say
    /// paused those an earlier job let run again).
    Checking,
    /// The pauses sent, their outcomes awaited.
    Pausing,
    /// The environments paused: the readings to let go (one read before the pauses may come yet), then one where no
    /// agent is on its way.
    Settling(u32),
    /// The states of the agents asked, awaited in a reading.
    Asking,
    /// The scenario given to the window to write, the result awaited.
    Writing,
    /// The removals and additions of a loading sent, their outcomes awaited.
    Replacing,
    /// The environments it paused let run again, the outcomes awaited.
    Resuming,
}

/// What the window does next for a job.
#[derive(Debug, Clone, PartialEq)]
pub enum Step {
    /// Nothing yet.
    Waits,
    /// Ask the states of the agents at the next reading.
    AskStates,
    /// Send these actions.
    Sends(Vec<Act>),
    /// Write this scenario to this file, then give the result to [`Job::written`].
    Writes(Scenario, PathBuf),
    /// Ended: what the banner says, and true when it went as asked.
    Ends(String, bool),
}

/// The agents alive or on their way in a reading, by id.
fn listed(reading: &Reading) -> impl Iterator<Item = String> + '_ {
    reading.environments.iter().flat_map(|environment| environment.agents.iter().flatten()).filter(|row| matches!(row.state, AgentState::Alive | AgentState::Transit)).map(|row| row.id.clone())
}

/// A text ended as a sentence.
fn sentence(text: String) -> String {
    if text.ends_with(['.', '!', '?', '…']) { text } else { text + "." }
}

/// A saving or a loading, led over the readings and the outcomes of the window, as a landing is: the environments that
/// run paused, a reading where nothing moves, the work, then those it paused let run again, and them only.
#[derive(Debug, Clone, PartialEq)]
pub struct Job {
    task: Task,
    lang: Lang,
    namespace: String,
    /// The environments it paused, by id and name: let run again at the end.
    paused: Vec<(String, String)>,
    phase: Phase,
    /// The actions of this phase whose outcome is awaited.
    awaited: Vec<Act>,
    /// The readings left before it gives up, settling or asking.
    readings_left: u32,
    /// The agents alive or on their way in the readings since it began, by id: an agent between two environments is
    /// listed by neither an instant (the one it left let it go, the other has not taken it in yet), so a reading where
    /// one of them is listed nowhere is not one where nothing moves.
    seen: HashSet<String>,
    /// True when it read without a pause, where the window only reads: said with the result.
    unpaused: bool,
    /// The agents a loading added, and the environments it created, by name.
    added: usize,
    created: Vec<String>,
    /// What went wrong in the actions of this phase, in words.
    failures: Vec<String>,
    /// The scenario being written: its agents, its environments, and the agents left out by name.
    saving: Option<(usize, usize, Vec<String>)>,
    /// What the banner says at the end, and true when it went as asked.
    said: Option<(String, bool)>,
}

impl Job {
    fn new(task: Task, reading: &Reading, lang: Lang) -> Self {
        Self {
            task,
            lang,
            namespace: reading.namespace.clone(),
            paused: Vec::new(),
            phase: Phase::Checking,
            awaited: Vec::new(),
            readings_left: JOB_READINGS,
            seen: listed(reading).collect(),
            unpaused: false,
            added: 0,
            created: Vec::new(),
            failures: Vec::new(),
            saving: None,
            said: None,
        }
    }

    /// Save the namespace of a reading to a file. At the next reading, the environments that run are paused, or, where
    /// the window only reads, the states asked at once.
    pub fn save(path: PathBuf, reading: &Reading, lang: Lang) -> (Self, Step) {
        (Self::new(Task::Save(path), reading, lang), Step::Waits)
    }

    /// Load a scenario into the namespace of a reading. At the next reading, the environments of the file missing here
    /// are asked of the first environment, then, once a reading lists them, the environments that run are paused.
    pub fn load(plan: LoadPlan, reading: &Reading, lang: Lang) -> (Self, Step) {
        (Self::new(Task::Load(plan), reading, lang), Step::Waits)
    }

    /// The first reading after it began: the pauses of the environments that run, or the states asked at once where
    /// the window only reads and saves.
    fn check(&mut self, reading: &Reading) -> Step {
        if reading.environments.is_empty() {
            return self.give_up(self.lang.pick("aucune zone n'a répondu.", "no zone answered."));
        }
        if let Task::Load(plan) = &self.task
            && !plan.missing.is_empty()
        {
            let asker = &reading.environments[0].info;
            let creates: Vec<Act> = plan
                .missing
                .iter()
                .map(|environment| Act { environment: asker.id.clone(), action: Action::Create { name: environment.name.clone() }, names: Names { environment: asker.name.clone(), destination: environment.name.clone(), ..Names::default() } })
                .collect();
            self.created = plan.missing.iter().map(|environment| environment.name.clone()).collect();
            self.phase = Phase::Creating;
            self.awaited.clone_from(&creates);
            return Step::Sends(creates);
        }
        let acts = reading.environments.iter().all(|environment| environment.environment.as_ref().is_some_and(|answer| answer["role"] == "act"));
        if self.saves() && !acts {
            self.unpaused = true;
            return self.ask();
        }
        self.pause(reading)
    }

    /// True for a saving, false for a loading.
    pub fn saves(&self) -> bool {
        matches!(self.task, Task::Save(_))
    }

    /// The pauses of the environments of a reading that run (or did not say), or the settling at once when none does.
    fn pause(&mut self, reading: &Reading) -> Step {
        let pauses: Vec<Act> = reading
            .environments
            .iter()
            .filter(|environment| environment.environment.as_ref().is_none_or(|answer| answer["paused"] != true))
            .map(|environment| Act { environment: environment.info.id.clone(), action: Action::Pause, names: Names { environment: environment.info.name.clone(), ..Names::default() } })
            .collect();
        if pauses.is_empty() {
            return self.settle(0);
        }
        self.phase = Phase::Pausing;
        self.awaited.clone_from(&pauses);
        Step::Sends(pauses)
    }

    /// Readings to let go, then one where nothing moves.
    fn settle(&mut self, let_go: u32) -> Step {
        self.phase = Phase::Settling(let_go);
        self.readings_left = JOB_READINGS;
        Step::Waits
    }

    /// The states asked at the next reading.
    fn ask(&mut self) -> Step {
        self.phase = Phase::Asking;
        self.readings_left = JOB_READINGS;
        Step::AskStates
    }

    /// The job given up for a reason: the environments it paused let run again.
    fn give_up(&mut self, reason: &str) -> Step {
        let given_up = if self.saves() { self.lang.pick("Enregistrement abandonné", "Saving given up") } else { self.lang.pick("Chargement abandonné", "Loading given up") };
        let colon = self.lang.pick(" : ", ": ");
        self.said = Some((format!("{given_up}{colon}{reason}"), false));
        self.resume()
    }

    /// The environments it paused let run again, or the end when it paused none.
    fn resume(&mut self) -> Step {
        self.failures.clear();
        let resumes: Vec<Act> = self.paused.iter().map(|(id, name)| Act { environment: id.clone(), action: Action::Resume, names: Names { environment: name.clone(), ..Names::default() } }).collect();
        if resumes.is_empty() {
            return self.end();
        }
        self.phase = Phase::Resuming;
        self.awaited.clone_from(&resumes);
        Step::Sends(resumes)
    }

    /// The end: what it says, with what failed in letting the environments run again.
    fn end(&mut self) -> Step {
        let (said, succeeded) = self.said.take().unwrap_or_default();
        if self.failures.is_empty() {
            return Step::Ends(said, succeeded);
        }
        Step::Ends(format!("{said} {}", self.failures.join(" ")), false)
    }

    /// An outcome of the window: what to do next when it is one of the actions of the job, none otherwise.
    pub fn on_outcome(&mut self, outcome: &Outcome) -> Option<Step> {
        let act = self.awaited.remove(self.awaited.iter().position(|act| *act == outcome.act)?);
        if !outcome.succeeded() {
            self.failures.push(sentence(outcome.said(&self.namespace, self.lang)));
        } else if self.phase == Phase::Pausing {
            self.paused.push((act.environment, act.names.environment));
        } else if matches!(act.action, Action::Add { .. }) {
            self.added += 1;
        }
        if !self.awaited.is_empty() {
            return Some(Step::Waits);
        }
        Some(match self.phase {
            Phase::Creating | Phase::Pausing if !self.failures.is_empty() => {
                let reason = self.failures.join(" ");
                self.give_up(&reason)
            }
            Phase::Creating => {
                self.phase = Phase::Appearing;
                self.readings_left = JOB_READINGS;
                Step::Waits
            }
            Phase::Pausing => self.settle(1),
            Phase::Replacing => {
                self.said = Some(self.loaded());
                self.resume()
            }
            Phase::Resuming => self.end(),
            _ => Step::Waits,
        })
    }

    /// A reading of the window: what to do next.
    pub fn on_reading(&mut self, reading: &WanderersReading) -> Step {
        if !self.unpaused {
            self.seen.extend(listed(&reading.reading));
        }
        if self.phase == Phase::Checking {
            return self.check(&reading.reading);
        }
        if self.phase == Phase::Appearing {
            return self.appearing(&reading.reading);
        }
        if !matches!(self.phase, Phase::Settling(_) | Phase::Asking) {
            return Step::Waits;
        }
        self.readings_left = self.readings_left.saturating_sub(1);
        // No agent on its way, and every agent seen listed somewhere
        let rows: Vec<&AgentRow> = reading.reading.environments.iter().flat_map(|environment| environment.agents.iter().flatten()).collect();
        let complete = self.unpaused || self.seen.iter().all(|id| rows.iter().any(|row| &row.id == id));
        let still = complete && rows.iter().all(|row| row.state != AgentState::Transit);
        match self.phase {
            Phase::Settling(let_go) if let_go > 0 => {
                self.phase = Phase::Settling(let_go - 1);
                Step::Waits
            }
            Phase::Settling(_) if still => self.settled(&reading.reading),
            Phase::Asking => self.asked(reading, complete),
            _ if self.readings_left == 0 => self.give_up(self.lang.pick("des agents restaient en route.", "agents were still on their way.")),
            _ => Step::Waits,
        }
    }

    /// The zones created awaited: once there, the environments that run are paused.
    fn appearing(&mut self, reading: &Reading) -> Step {
        if let Task::Load(plan) = &mut self.task
            && plan.find(reading)
        {
            return self.pause(reading);
        }
        self.readings_left = self.readings_left.saturating_sub(1);
        if self.readings_left == 0 {
            return self.give_up(self.lang.pick("les zones créées ne sont pas venues.", "the zones created did not come."));
        }
        Step::Waits
    }

    /// Nothing moves any more: a saving asks the states, a loading replaces the agents.
    fn settled(&mut self, reading: &Reading) -> Step {
        let acts = match &self.task {
            Task::Save(_) => return self.ask(),
            Task::Load(plan) => plan.acts(reading),
        };
        self.phase = Phase::Replacing;
        if acts.is_empty() {
            self.said = Some(self.loaded());
            return self.resume();
        }
        self.awaited.clone_from(&acts);
        Step::Sends(acts)
    }

    /// The states asked: written once they came with every agent, asked again otherwise.
    fn asked(&mut self, reading: &WanderersReading, complete: bool) -> Step {
        match (&reading.saved_states, &self.task) {
            (Some(states), Task::Save(path)) if complete => {
                let path = path.clone();
                let (scenario, left) = Scenario::of_reading(reading, states);
                self.saving = Some((scenario.agents(), scenario.environments.len(), left));
                self.phase = Phase::Writing;
                Step::Writes(scenario, path)
            }
            _ if self.readings_left == 0 => self.give_up(self.lang.pick("les états des agents ne sont pas venus.", "the states of the agents did not come.")),
            _ => Step::AskStates,
        }
    }

    /// The file written, or why not: the environments it paused let run again.
    pub fn written(&mut self, result: Result<PathBuf, ScenarioError>) -> Step {
        if self.phase != Phase::Writing {
            return Step::Waits;
        }
        self.said = Some(match result {
            Ok(path) => (self.saved(&path), true),
            Err(error) => (error.said(self.lang), false),
        });
        self.resume()
    }

    /// What a saving says, once its file is written.
    fn saved(&self, path: &Path) -> String {
        let lang = self.lang;
        let (agents, zones, left) = self.saving.as_ref().map_or((0, 0, &[][..]), |(agents, zones, left)| (*agents, *zones, &left[..]));
        let (agents, zones, path) = (counted(agents, lang, ("agent", "agents"), ("agent", "agents")), counted(zones, lang, ("zone", "zones"), ("zone", "zones")), path.display());
        let mut said = lang.pick(&format!("Scénario enregistré : {agents} dans {zones}, {path}."), &format!("Scenario saved: {agents} in {zones}, {path}.")).to_string();
        if !left.is_empty() {
            let names = left.join(", ");
            let not_saved = lang.agree(left.len(), ("Non enregistré", "Non enregistrés"), ("Not saved", "Not saved"));
            said += lang.pick(&format!(" {not_saved} (sans type ou sans état) : {names}."), &format!(" {not_saved} (no type or no state): {names}."));
        }
        if self.unpaused {
            said += lang.pick(" Lu sans pause : un agent qui passait d'une zone à l'autre peut manquer.", " Read without a pause: an agent going from one zone to another may be missing.");
        }
        said
    }

    /// What a loading says: what it added, what failed, the environments it created; true when it went as asked.
    fn loaded(&self) -> (String, bool) {
        let Task::Load(plan) = &self.task else {
            return (String::new(), false);
        };
        let lang = self.lang;
        let created = if self.created.is_empty() {
            String::new()
        } else {
            let (names, label) = (self.created.iter().map(|name| quoted(name, lang)).collect::<Vec<_>>().join(", "), lang.agree(self.created.len(), ("Zone créée", "Zones créées"), ("Zone created", "Zones created")));
            lang.pick(&format!(" {label} : {names}."), &format!(" {label}: {names}.")).to_string()
        };
        if self.failures.is_empty() {
            let (agents, zones) = (counted(self.added, lang, ("agent", "agents"), ("agent", "agents")), counted(plan.found.len(), lang, ("zone", "zones"), ("zone", "zones")));
            return (lang.pick(&format!("Scénario chargé : {agents} dans {zones}.{created}"), &format!("Scenario loaded: {agents} in {zones}.{created}")).to_string(), true);
        }
        let (added, asked) = (self.added, plan.added());
        let mut said = match lang {
            Lang::Fr => format!("Scénario chargé en partie : {} sur {}.", counted(added, lang, ("agent ajouté", "agents ajoutés"), ("", "")), number(asked as f64, 0, lang)),
            Lang::En => format!("Scenario loaded in part: {} of {} added.", number(added as f64, 0, lang), counted(asked, lang, ("", ""), ("agent", "agents"))),
        };
        for part in &self.failures {
            said += " ";
            said += part;
        }
        (said + &created, false)
    }
}
