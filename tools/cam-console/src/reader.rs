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
//! protocol v1 does not push yet), makes the actions the window asks and reads again at once, and hands each reading
//! and each outcome to the window, which never waits for the network.

use crate::model::{AgentRow, EnvironmentReading, Lang, Reading, said};
use cam_protocol::action::{self, Aim};
use cam_protocol::admin::{AdminClient, ClientConfig, MessageContent};
use cam_protocol::network::Network;
use cam_protocol::request;
use cam_protocol::{Error, ErrorKind};
use serde_json::Value;
use std::sync::mpsc::{Receiver, RecvTimeoutError, Sender, channel};
use std::thread::JoinHandle;
use std::time::{Duration, Instant};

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

/// The names an action is said with, those a person sees: the environment, the agent, its type, the destination.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct Names {
    /// The environment asked.
    pub environment: String,
    /// The agent the action is about.
    pub agent: String,
    /// The type of the agent added.
    pub agent_type: String,
    /// The environment an agent moves to, or the environment created.
    pub destination: String,
}

impl Names {
    /// The names as the phrases of the actions take them.
    pub fn aim(&self) -> Aim<'_> {
        Aim { environment: &self.environment, agent: &self.agent, agent_type: &self.agent_type, destination: &self.destination }
    }
}

/// An action asked of an environment, by its id.
#[derive(Debug, Clone, PartialEq)]
pub struct Act {
    /// The id of the environment.
    pub environment: String,
    /// What it does.
    pub action: Action,
    /// The names it is said with.
    pub names: Names,
}

/// What an action gave: the answer of the environment (with its field `error` when it refused), or the error of the
/// library (no answer in time, an environment gone). A message sent gives `null`.
#[derive(Debug, Clone, PartialEq)]
pub struct Outcome {
    /// The action.
    pub act: Act,
    /// Its answer or its error.
    pub result: Result<Value, Error>,
}

impl Outcome {
    /// True when the environment did what was asked.
    pub fn succeeded(&self) -> bool {
        matches!(&self.result, Ok(answer) if answer.get("error").is_none())
    }

    /// What happened, in the words of `cam` (`cam_protocol::action`), in the language asked.
    pub fn said(&self, namespace: &str, lang: Lang) -> String {
        let aim = self.act.names.aim();
        match (&self.result, self.act.action.request()) {
            (Err(error), _) => said(error, namespace, lang),
            (Ok(answer), _) if answer.get("error").is_some() => action::refusal(answer, &aim, lang),
            (Ok(_), None) => action::sent(&aim, lang),
            (Ok(answer), Some(request)) => action::done(&request, answer, &aim, lang),
        }
    }
}

/// What the window asks the reader.
#[derive(Debug, Clone, PartialEq)]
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
    /// Make an action, give its outcome, then read at once.
    Act(Act),
    /// Leave the namespace and end.
    Stop,
}

/// How the reader reads.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReaderConfig {
    /// The namespace read first.
    pub namespace: String,
    /// The network: the loopback of the machine by default.
    pub network: Network,
    /// Why the text given was neither a namespace nor a URL that can be read: the reader says it instead of reading.
    pub refused: Option<Error>,
    /// The time between the starts of two readings: a reading that lasts longer is followed by the next at once.
    pub period: Duration,
    /// How long each answer is awaited.
    pub timeout: Duration,
}

impl Default for ReaderConfig {
    fn default() -> Self {
        Self { namespace: "default".into(), network: Network::default(), refused: None, period: Duration::from_secs(1), timeout: Duration::from_secs(2) }
    }
}

impl ReaderConfig {
    /// What a person wrote in the field of the namespace: a namespace of the machine (`site`) or a URL
    /// (`zenoh://host:7447/site`).
    pub fn of_text(text: &str) -> Self {
        match Network::of_text(text, "default") {
            Ok((network, namespace)) => Self { namespace, network, ..Self::default() },
            Err(error) => Self { namespace: text.trim().to_string(), refused: Some(error), ..Self::default() },
        }
    }
}

/// The environment and the agent selected in the window (ids), for a survey that reads them in detail.
pub type Selection = (Option<String>, Option<String>);

/// What a reader reads once a period, and what it hands over when the namespace cannot be joined: the console reads an
/// overview of the namespace ([`NamespaceSurvey`]), another window (the toy of the examples) the positions of every
/// agent. The thread, the actions and their outcomes stay those of the console.
pub trait Survey: Send + 'static {
    /// What one reading gives the window.
    type Reading: Send + 'static;

    /// The name the client announces in the namespace.
    fn client_name(&self) -> &str;

    /// One reading, `at_ms` after the reader started.
    fn read(&mut self, client: &mut AdminClient, config: &ReaderConfig, selection: &Selection, at_ms: u64) -> Self::Reading;

    /// The reading that says why the namespace could not be joined.
    fn failed(&mut self, config: &ReaderConfig, error: Error, at_ms: u64) -> Self::Reading;

    /// Called once a reading is handed to the window: a window that draws each reading as it comes is woken here.
    fn handed(&mut self) {}
}

/// The survey of the console: the environments, their answer `environment`, their agents and types, and the agent
/// selected in detail.
#[derive(Debug, Clone, Copy, Default)]
pub struct NamespaceSurvey;

impl Survey for NamespaceSurvey {
    type Reading = Reading;

    fn client_name(&self) -> &str {
        "cam-console"
    }

    fn read(&mut self, client: &mut AdminClient, config: &ReaderConfig, selection: &Selection, at_ms: u64) -> Reading {
        read(client, config, selection, at_ms)
    }

    fn failed(&mut self, config: &ReaderConfig, error: Error, at_ms: u64) -> Reading {
        Reading { at_ms, namespace: config.namespace.clone(), network: config.network.describe(), error: Some(error), ..Reading::default() }
    }
}

/// The reader thread, seen from the window; the console's survey unless another is given.
pub struct Reader<S: Survey = NamespaceSurvey> {
    commands: Sender<Command>,
    readings: Receiver<S::Reading>,
    outcomes: Receiver<Outcome>,
    thread: Option<JoinHandle<()>>,
}

impl Reader {
    /// Start reading, as the console reads.
    pub fn spawn(config: ReaderConfig) -> Self {
        Self::spawn_with(config, NamespaceSurvey)
    }
}

impl<S: Survey> Reader<S> {
    /// Start reading with a survey of its own.
    pub fn spawn_with(config: ReaderConfig, survey: S) -> Self {
        let (commands, commands_in) = channel();
        let (readings_out, readings) = channel();
        let (outcomes_out, outcomes) = channel();
        let thread = std::thread::spawn(move || run(config, survey, &commands_in, &readings_out, &outcomes_out));
        Self { commands, readings, outcomes, thread: Some(thread) }
    }

    /// Ask something of the reader.
    pub fn send(&self, command: Command) {
        let _ = self.commands.send(command);
    }

    /// The last reading made since the previous call, without waiting.
    pub fn latest(&self) -> Option<S::Reading> {
        self.readings.try_iter().last()
    }

    /// The next reading, waiting at most `timeout` (the tests).
    pub fn next(&self, timeout: Duration) -> Option<S::Reading> {
        self.readings.recv_timeout(timeout).ok()
    }

    /// The outcomes of the actions made since the previous call, in order, without waiting: none is lost.
    pub fn outcomes(&self) -> Vec<Outcome> {
        self.outcomes.try_iter().collect()
    }

    /// The next outcome, waiting at most `timeout` (the tests).
    pub fn next_outcome(&self, timeout: Duration) -> Option<Outcome> {
        self.outcomes.recv_timeout(timeout).ok()
    }
}

impl<S: Survey> Drop for Reader<S> {
    fn drop(&mut self) {
        let _ = self.commands.send(Command::Stop);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

/// The answer of an environment to an action, or a message sent to one of its agents.
fn perform(client: &mut AdminClient, act: &Act, timeout: Duration) -> Result<Value, Error> {
    match (&act.action, act.action.request()) {
        (Action::Send { agent, content }, _) => client.send(&act.environment, agent, content).map(|()| Value::Null),
        (_, request) => client.ask(&act.environment, &request.unwrap_or_default(), timeout),
    }
}

/// The agent types an environment accepts, when it answered `types`: none from an environment older than the actions.
fn types(client: &mut AdminClient, environment: &str, timeout: Duration) -> Option<Vec<String>> {
    let answer = client.ask(environment, &request::types(), timeout).ok()?;
    let types = answer["types"].as_array()?;
    Some(types.iter().filter_map(Value::as_str).map(String::from).collect())
}

/// One reading: the environments, their answer `environment`, their agents and types, and the agent selected.
fn read(client: &mut AdminClient, config: &ReaderConfig, selection: &Selection, at_ms: u64) -> Reading {
    client.discover(Duration::from_millis(50), Duration::from_millis(500));
    let mut environments = Vec::new();
    for info in client.environments() {
        let environment = client.ask(&info.id, &request::environment(), config.timeout).ok();
        let agents = client.ask(&info.id, &request::agents(), config.timeout).ok().map(|answer| AgentRow::of_answer(&answer));
        let types = types(client, &info.id, config.timeout);
        environments.push(EnvironmentReading { info, environment, agents, types });
    }
    let agent = match selection {
        (Some(environment), Some(agent)) => {
            client.ask(environment, &request::agent(agent), config.timeout).ok().map(|answer| (environment.clone(), answer))
        }
        _ => None,
    };
    Reading {
        at_ms,
        namespace: config.namespace.clone(),
        network: config.network.describe(),
        processes: client.linked_nodes().len(),
        environments,
        agent,
        error: None,
    }
}

fn run<S: Survey>(mut config: ReaderConfig, mut survey: S, commands: &Receiver<Command>, readings: &Sender<S::Reading>, outcomes: &Sender<Outcome>) {
    let start = Instant::now();
    let at_ms = || u64::try_from(start.elapsed().as_millis()).unwrap_or(u64::MAX);
    let mut selection: Selection = (None, None);
    let mut client: Option<AdminClient> = None;
    // Why the namespace could not be joined, for an action asked meanwhile
    let mut failure: Option<Error> = None;
    'reading: loop {
        let started = Instant::now();
        if client.is_none() {
            let joined = match &config.refused {
                Some(refused) => Err(refused.clone()),
                None => AdminClient::join(ClientConfig { namespace: config.namespace.clone(), name: survey.client_name().into(), network: config.network.clone(), ..ClientConfig::default() }),
            };
            match joined {
                Ok(joined) => client = Some(joined),
                Err(error) => {
                    failure = Some(error.clone());
                    if readings.send(survey.failed(&config, error, at_ms())).is_err() {
                        return;
                    }
                    survey.handed();
                }
            }
        }
        if let Some(joined) = client.as_mut() {
            if readings.send(survey.read(joined, &config, &selection, at_ms())).is_err() {
                break;
            }
            survey.handed();
        }
        // Wait for the next reading, a period after this one started; a command that changes what is shown reads at
        // once
        let mut next = match commands.recv_timeout(config.period.saturating_sub(started.elapsed())) {
            Ok(command) => Some(command),
            Err(RecvTimeoutError::Timeout) => None,
            Err(RecvTimeoutError::Disconnected) => break,
        };
        // The commands already waiting behind it are made too, before a single reading: the messages sent to every
        // agent of a namespace at once do not wait a reading each
        while let Some(command) = next {
            match command {
                Command::Stop => break 'reading,
                Command::Namespace(text) => {
                    let wanted = ReaderConfig { period: config.period, timeout: config.timeout, ..ReaderConfig::of_text(&text) };
                    if wanted != config {
                        config = wanted;
                        selection = (None, None);
                        if let Some(joined) = client.take() {
                            joined.leave();
                        }
                        // The new namespace is joined and read before the commands that follow
                        continue 'reading;
                    }
                }
                Command::Select { environment, agent } => selection = (environment, agent),
                Command::Act(act) => {
                    let result = match client.as_mut() {
                        Some(joined) => perform(joined, &act, config.timeout),
                        None => Err(failure.clone().unwrap_or_else(|| Error::new(ErrorKind::Unreachable, "namespace not joined"))),
                    };
                    if outcomes.send(Outcome { act, result }).is_err() {
                        break 'reading;
                    }
                }
            }
            next = commands.try_recv().ok();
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
    fn a_text_is_read_as_a_namespace_or_as_a_url_and_a_url_badly_written_says_why() {
        let config = ReaderConfig::of_text("zenoh://10.0.0.2/site");
        assert_eq!((config.network.describe().as_deref(), config.namespace.as_str(), config.refused.is_none()), (Some("Zenoh · tcp/10.0.0.2:7447"), "site", true));
        assert_eq!(ReaderConfig::of_text("site").network, Network::default());
        let reader = Reader::spawn(ReaderConfig { period: Duration::from_millis(50), ..ReaderConfig::of_text("zenoh://?mode=router") });
        let reading = reader.next(Duration::from_secs(5)).unwrap();
        assert_eq!(reading.error.as_ref().map(|error| error.kind), Some(cam_protocol::ErrorKind::InvalidUrl));
    }

    #[test]
    fn an_empty_namespace_is_read_once_a_period_and_the_reader_ends_when_dropped() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-{}", std::process::id()));
        let reader = Reader::spawn(ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: Duration::from_millis(100), ..ReaderConfig::default() });
        let first = reader.next(Duration::from_secs(5)).unwrap();
        let second = reader.next(Duration::from_secs(5)).unwrap();
        let third = reader.next(Duration::from_secs(5)).unwrap();
        assert!(first.error.is_none() && first.environments.is_empty());
        // The first reading also joins the namespace, the next ones do not: the period is measured between them
        assert!(third.at_ms >= second.at_ms + 90, "{} then {}", second.at_ms, third.at_ms);
        drop(reader);
        let _ = std::fs::remove_dir_all(&base);
    }

    /// A survey of its own: the number of each reading, or the error it was given.
    struct Counting(u32);

    impl Survey for Counting {
        type Reading = Result<u32, String>;

        fn client_name(&self) -> &str {
            "counting"
        }

        fn read(&mut self, _client: &mut AdminClient, _config: &ReaderConfig, _selection: &Selection, _at_ms: u64) -> Self::Reading {
            self.0 += 1;
            Ok(self.0)
        }

        fn failed(&mut self, _config: &ReaderConfig, error: Error, _at_ms: u64) -> Self::Reading {
            Err(error.message)
        }
    }

    /// A survey whose reading lasts a while, and that counts the readings handed over.
    struct Slow {
        lasts: Duration,
        handed: std::sync::Arc<std::sync::atomic::AtomicU64>,
    }

    impl Survey for Slow {
        type Reading = Result<u64, String>;

        fn client_name(&self) -> &str {
            "slow"
        }

        fn read(&mut self, _client: &mut AdminClient, _config: &ReaderConfig, _selection: &Selection, at_ms: u64) -> Self::Reading {
            std::thread::sleep(self.lasts);
            Ok(at_ms)
        }

        fn failed(&mut self, _config: &ReaderConfig, error: Error, _at_ms: u64) -> Self::Reading {
            Err(error.message)
        }

        fn handed(&mut self) {
            self.handed.fetch_add(1, std::sync::atomic::Ordering::SeqCst);
        }
    }

    #[test]
    fn a_reading_starts_a_period_after_the_previous_one_started_or_at_once_when_it_lasted_longer() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-slow-{}", std::process::id()));
        // Each wrong cadence is at least 400 ms away from the right one: a loaded machine that wakes the reader 100 ms
        // late or more (a runner of the CI) still tells them apart. The first reading also joins the namespace (22 ms
        // on a runner of Windows), the next ones do not: the cadence is measured from the second reading on
        let config = ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: Duration::from_millis(600), ..ReaderConfig::default() };
        // A reading of 400 ms: the next starts 600 ms after it started, not 600 ms after it ended (1000 ms)
        let reader = Reader::spawn_with(config.clone(), Slow { lasts: Duration::from_millis(400), handed: std::sync::Arc::default() });
        let starts: Vec<u64> = (0..4).map(|_| reader.next(Duration::from_secs(5)).unwrap().unwrap()).collect();
        assert!(starts[1..].windows(2).all(|pair| (590..900).contains(&(pair[1] - pair[0]))), "{starts:?}");
        drop(reader);
        // A reading of 900 ms, longer than the period: the next starts at once, not 600 ms after it ended (1500 ms)
        let reader = Reader::spawn_with(config, Slow { lasts: Duration::from_millis(900), handed: std::sync::Arc::default() });
        let starts: Vec<u64> = (0..4).map(|_| reader.next(Duration::from_secs(5)).unwrap().unwrap()).collect();
        assert!(starts[1..].windows(2).all(|pair| (890..1200).contains(&(pair[1] - pair[0]))), "{starts:?}");
        drop(reader);
        let _ = std::fs::remove_dir_all(&base);
    }

    #[test]
    fn the_survey_is_told_of_each_reading_handed_to_the_window() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-handed-{}", std::process::id()));
        let told = |handed: &std::sync::Arc<std::sync::atomic::AtomicU64>, wanted: u64| {
            let until = std::time::Instant::now() + Duration::from_secs(2);
            while handed.load(std::sync::atomic::Ordering::SeqCst) < wanted && std::time::Instant::now() < until {
                std::thread::sleep(Duration::from_millis(5));
            }
            handed.load(std::sync::atomic::Ordering::SeqCst)
        };
        let handed = std::sync::Arc::default();
        let config = ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: Duration::from_secs(60), ..ReaderConfig::default() };
        let reader = Reader::spawn_with(config, Slow { lasts: Duration::ZERO, handed: std::sync::Arc::clone(&handed) });
        assert!(reader.next(Duration::from_secs(5)).is_some());
        assert_eq!(told(&handed, 1), 1);
        // A reading asked by a command: told too
        reader.send(Command::Select { environment: None, agent: None });
        assert!(reader.next(Duration::from_secs(5)).is_some());
        assert_eq!(told(&handed, 2), 2);
        drop(reader);
        // The reading that says why the namespace cannot be joined: told too
        let handed = std::sync::Arc::default();
        let refused = Reader::spawn_with(ReaderConfig { namespace: "Not Valid".into(), period: Duration::from_secs(60), ..ReaderConfig::default() }, Slow { lasts: Duration::ZERO, handed: std::sync::Arc::clone(&handed) });
        assert!(refused.next(Duration::from_secs(5)).is_some_and(|reading| reading.is_err()));
        assert_eq!(told(&handed, 1), 1);
        let _ = std::fs::remove_dir_all(&base);
    }

    #[test]
    fn a_reader_reads_with_the_survey_it_is_given_and_says_with_it_why_it_cannot() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-survey-{}", std::process::id()));
        let config = ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: Duration::from_millis(50), ..ReaderConfig::default() };
        let reader = Reader::spawn_with(config, Counting(0));
        assert_eq!(reader.next(Duration::from_secs(5)), Some(Ok(1)));
        assert_eq!(reader.next(Duration::from_secs(5)), Some(Ok(2)));
        drop(reader);
        let refused = Reader::spawn_with(ReaderConfig { namespace: "Not Valid".into(), ..ReaderConfig::default() }, Counting(0));
        assert_eq!(refused.next(Duration::from_secs(5)), Some(Err("invalid namespace Not Valid".to_string())));
        let _ = std::fs::remove_dir_all(&base);
    }

    fn act(action: Action) -> Act {
        Act { environment: "e1".into(), action, names: Names { environment: "site".into(), agent: "display-1".into(), agent_type: "Display".into(), destination: "labo".into() } }
    }

    #[test]
    fn each_action_asks_its_request_and_a_message_is_not_one() {
        assert_eq!(Action::Step.request(), Some(request::step(1)));
        assert_eq!(Action::Move { agent: "A1".into(), to: "E2".into() }.request(), Some(request::move_agent("A1", "E2")));
        assert_eq!(Action::Create { name: "zone-5".into() }.request(), Some(request::create("zone-5")));
        assert_eq!(Action::Stop.request(), Some(request::stop()));
        let state = serde_json::json!({"last": "hi"});
        assert_eq!(Action::Add { agent_type: "Display".into(), name: "display-2".into(), saved_state: Some(state.clone()) }.request(), Some(request::add("Display", "display-2", Some(&state))));
        assert_eq!(Action::Send { agent: "A1".into(), content: MessageContent::Text("hi".into()) }.request(), None);
    }

    #[test]
    fn an_outcome_is_said_as_cam_says_it_and_tells_whether_it_succeeded() {
        let done = Outcome { act: act(Action::Pause), result: Ok(serde_json::json!({"cam-admin": 1, "op": "pause", "paused": true})) };
        assert_eq!((done.said("site", Lang::Fr), done.succeeded()), ("En pause : site.".to_string(), true));
        let refused = Outcome { act: act(Action::Pause), result: Ok(serde_json::json!({"cam-admin": 1, "op": "pause", "error": "not allowed", "role": "read"})) };
        assert!(!refused.succeeded());
        assert!(refused.said("site", Lang::En).starts_with("\"site\" refuses pause: this client only has the role read."), "{}", refused.said("site", Lang::En));
        let sent = Outcome { act: act(Action::Send { agent: "A1".into(), content: MessageContent::Text("hi".into()) }), result: Ok(Value::Null) };
        assert_eq!((sent.said("site", Lang::Fr), sent.succeeded()), ("Envoyé à display-1 dans « site ».".to_string(), true));
        let late = Outcome { act: act(Action::Step), result: Err(Error::new(cam_protocol::ErrorKind::Timeout, "no answer from e1")) };
        assert_eq!((late.said("site", Lang::Fr), late.succeeded()), ("Pas de réponse à temps (no answer from e1)".to_string(), false));
    }

    #[test]
    fn an_action_gives_its_outcome_and_the_namespace_is_read_again_at_once() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-act-{}", std::process::id()));
        // A period far longer than the test: a reading before it can only come from the action
        let reader = Reader::spawn(ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: Duration::from_secs(60), ..ReaderConfig::default() });
        assert!(reader.next(Duration::from_secs(5)).is_some());
        reader.send(Command::Act(act(Action::Pause)));
        let outcome = reader.next_outcome(Duration::from_secs(5)).unwrap();
        assert_eq!(outcome.result.unwrap_err().kind, cam_protocol::ErrorKind::UnknownEnvironment);
        assert!(reader.next(Duration::from_secs(5)).is_some());
        assert!(reader.outcomes().is_empty());
        drop(reader);
        let _ = std::fs::remove_dir_all(&base);
    }

    #[test]
    fn the_commands_waiting_are_all_made_before_the_next_reading() {
        let base = cam_protocol::machine_bus::short_temp_dir().join(format!("cam-reader-waiting-{}", std::process::id()));
        // A period far longer than the test, and readings of 300 ms: the actions are asked while one is made
        let config = ReaderConfig { namespace: "nobody".into(), network: Network::Machine { local_dir: Some(base.clone()) }, period: Duration::from_secs(60), ..ReaderConfig::default() };
        let reader = Reader::spawn_with(config, Slow { lasts: Duration::from_millis(300), handed: std::sync::Arc::default() });
        assert!(reader.next(Duration::from_secs(5)).is_some());
        reader.send(Command::Select { environment: None, agent: None });
        std::thread::sleep(Duration::from_millis(100));
        for _ in 0..3 {
            reader.send(Command::Act(act(Action::Pause)));
        }
        assert!(reader.next(Duration::from_secs(5)).is_some());
        // The three, then a single reading
        assert!(reader.next(Duration::from_secs(5)).is_some());
        assert_eq!(reader.outcomes().len(), 3);
        drop(reader);
        let _ = std::fs::remove_dir_all(&base);
    }
}
