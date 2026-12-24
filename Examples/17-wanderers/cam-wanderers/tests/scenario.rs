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

//! The scenario file without a window: written then read back the same, what is wrong in a file that is not one, the
//! scenario of a reading (each agent once), what a loading does in a namespace, and the jobs that save and load over
//! the readings and the outcomes of the window: the pauses first, the states once nothing moves, the zones let run
//! again.

#[path = "fixtures/zones.rs"]
mod fixture;
#[path = "fixtures/states.rs"]
mod saved;
#[path = "../../../../tools/support/temporary_folder.rs"]
mod temporary_folder;

use cam_console::model::{AgentState, Lang};
use cam_console::reader::{Act, Action, Names, Outcome};
use cam_wanderers::scenario::{Flaw, JOB_READINGS, Job, LoadPlan, SavedAgent, SavedEnvironment, Scenario, ScenarioError, Step};
use cam_wanderers::scene::WanderersReading;
use fixture::{agent_id, moved, wanderer, with_zone, zone_id, zones};
use saved::states;
use serde_json::{Value, json};
use std::io::ErrorKind;
use std::path::{Path, PathBuf};
use temporary_folder::TemporaryFolder;

/// A folder of its own for the files of a test.
fn folder(name: &str) -> TemporaryFolder {
    let folder = TemporaryFolder::new(std::env::temp_dir().join(format!("cam-wanderers-scenario-{name}-{}", std::process::id())));
    std::fs::create_dir_all(&folder).unwrap();
    folder
}

fn agent(name: &str, state: Option<Value>) -> SavedAgent {
    SavedAgent { name: name.into(), agent_type: "Wanderer".into(), saved_state: state }
}

/// Two zones of the file: zone-1 with two wanderers, zone-9 with one, unknown to the readings of the tests.
fn two_zones() -> Scenario {
    Scenario {
        environments: vec![
            SavedEnvironment { name: "zone-1".into(), agents: vec![agent("a", Some(json!({"x": 0.1, "y": 0.2, "heading": 1.0, "walls": "open"}))), agent("b", None)] },
            SavedEnvironment { name: "zone-9".into(), agents: vec![agent("c", Some(json!({"x": 0.5})))] },
        ],
    }
}

#[test]
fn a_scenario_written_is_read_back_the_same_and_nothing_is_left_beside_it() {
    let folder = folder("write");
    let path = folder.join("scenario.json");
    let mut scenario = two_zones();
    scenario.environments.push(SavedEnvironment { name: "zone-2".into(), agents: Vec::new() });
    let written = scenario.write(&path).unwrap();
    assert!(written.is_absolute() && written.ends_with("scenario.json"), "{written:?}");
    assert_eq!(Scenario::read(&path).unwrap(), scenario);
    assert_eq!(scenario.agents(), 3);
    let text = std::fs::read_to_string(&path).unwrap();
    let value: Value = serde_json::from_str(&text).unwrap();
    assert_eq!(value["cam-scenario"], 1);
    assert_eq!(value, scenario.to_json());
    assert!(value["environments"][0]["agents"][1].get("saved_state").is_none(), "{text}");
    // Written again over it: the file replaced, no file beside it
    scenario.environments.pop();
    scenario.write(&path).unwrap();
    assert_eq!(Scenario::read(&path).unwrap(), scenario);
    let names: Vec<String> = std::fs::read_dir(&folder).unwrap().map(|entry| entry.unwrap().file_name().to_string_lossy().into_owned()).collect();
    assert_eq!(names, ["scenario.json"]);
}

#[test]
fn a_file_that_is_not_a_scenario_says_why() {
    let path = Path::new("/somewhere/scenario.json");
    let flaw = |text: &str| match Scenario::of_text(text, path) {
        Err(ScenarioError::NotAScenario(_, flaw)) => flaw,
        other => panic!("{text}: {other:?}"),
    };
    assert!(matches!(flaw("not json"), Flaw::Json(_)));
    assert_eq!(flaw("[]"), Flaw::NoVersion);
    assert_eq!(flaw(r#"{"environments": []}"#), Flaw::NoVersion);
    assert_eq!(flaw(r#"{"cam-scenario": 1}"#), Flaw::NoEnvironments);
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": []}"#), Flaw::NoEnvironments);
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"agents": []}]}"#), Flaw::EnvironmentName);
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"name": "z"}, {"name": "z"}]}"#), Flaw::TwoEnvironments("z".into()));
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"name": "z", "agents": 3}]}"#), Flaw::Agents("z".into()));
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"name": "z", "agents": [{"type": "Wanderer"}]}]}"#), Flaw::AgentName("z".into()));
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"name": "z", "agents": [{"name": "a"}]}]}"#), Flaw::AgentType("a".into()));
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"name": "z", "agents": [{"name": "a", "type": "W", "saved_state": 3}]}]}"#), Flaw::SavedState("a".into()));
    assert_eq!(flaw(r#"{"cam-scenario": 1, "environments": [{"name": "z", "agents": [{"name": "a", "type": "W", "saved_state": null}]}]}"#), Flaw::SavedState("a".into()));
    // An environment without agents is an empty one
    let empty = Scenario::of_text(r#"{"cam-scenario": 1, "environments": [{"name": "z"}]}"#, path).unwrap();
    assert_eq!(empty.environments, [SavedEnvironment { name: "z".into(), agents: Vec::new() }]);

    let version = Scenario::of_text(r#"{"cam-scenario": 2, "environments": []}"#, path).unwrap_err();
    assert_eq!(version, ScenarioError::Version(path.into(), 2));
    assert_eq!(version.said(Lang::Fr), "/somewhere/scenario.json est un scénario de version 2 ; cette fenêtre lit la version 1.");
    assert_eq!(version.said(Lang::En), "/somewhere/scenario.json is a scenario of version 2; this window reads version 1.");
    let not = ScenarioError::NotAScenario(path.into(), Flaw::AgentType("a".into()));
    assert_eq!(not.said(Lang::Fr), "/somewhere/scenario.json n'est pas un scénario : l'agent « a » sans type.");
    assert_eq!(not.said(Lang::En), "/somewhere/scenario.json is not a scenario: the agent \"a\" without a type.");

    let missing = folder("missing").join("none.json");
    let error = Scenario::read(&missing).unwrap_err();
    assert!(matches!(&error, ScenarioError::Unreadable(_, ErrorKind::NotFound, _)), "{error:?}");
    assert_eq!(error.said(Lang::Fr), format!("Le fichier {} ne se lit pas : il n'existe pas.", missing.display()));
    assert_eq!(error.said(Lang::En), format!("The file {} cannot be read: it does not exist.", missing.display()));
    let unwritable = two_zones().write(&missing.join("in-a-file-that-does-not-exist.json")).unwrap_err();
    assert!(matches!(unwritable, ScenarioError::Unwritable(..)), "{unwritable:?}");
}

#[test]
fn a_reading_gives_each_agent_once_with_its_state_and_says_who_was_left_out() {
    let mut reading = zones("act");
    let saved = states(&reading);
    let (scenario, left) = Scenario::of_reading(&reading, &saved);
    assert!(left.is_empty(), "{left:?}");
    let names: Vec<&str> = scenario.environments.iter().map(|environment| environment.name.as_str()).collect();
    assert_eq!(names, ["zone-1", "zone-2", "zone-3", "zone-4"]);
    assert_eq!(scenario.agents(), 12);
    assert_eq!(scenario.environments[0].agents[1], agent("wanderer-2", Some(saved[&(zone_id(1), agent_id(2))].clone())));

    // Read in zone-1 on its way, then in zone-4 alive: written once, in zone-4, with the state read there
    let mut saved = saved;
    moved(&mut reading, 2, 4, (0.4, 0.4));
    saved.insert((zone_id(4), agent_id(2)), json!({"x": 0.4, "y": 0.4}));
    let mut on_its_way = wanderer(&mut reading, 1).clone();
    on_its_way.id = agent_id(2);
    on_its_way.name = "wanderer-2".into();
    on_its_way.state = AgentState::Transit;
    reading.reading.environments[0].agents.as_mut().unwrap().push(on_its_way);
    saved.insert((zone_id(1), agent_id(2)), json!({"x": 0.9}));
    // With no type, and with a state that failed (null): left out
    wanderer(&mut reading, 7).type_name = None;
    saved.insert((zone_id(3), agent_id(8)), Value::Null);
    let (scenario, left) = Scenario::of_reading(&reading, &saved);
    assert_eq!(left, ["wanderer-7", "wanderer-8"]);
    assert_eq!(scenario.agents(), 10);
    let twos: Vec<(&str, &SavedAgent)> = scenario.environments.iter().flat_map(|environment| environment.agents.iter().map(move |agent| (environment.name.as_str(), agent))).filter(|(_, agent)| agent.name == "wanderer-2").collect();
    assert_eq!(twos, [("zone-4", &agent("wanderer-2", Some(json!({"x": 0.4, "y": 0.4}))))]);

    // On its way only: written where it is on its way
    let mut reading = zones("act");
    wanderer(&mut reading, 5).state = AgentState::Transit;
    let (scenario, _) = Scenario::of_reading(&reading, &states(&reading));
    assert!(scenario.environments[1].agents.iter().any(|agent| agent.name == "wanderer-5"));
}

#[test]
fn a_load_finds_the_zones_by_name_removes_their_agents_then_adds_those_of_the_file() {
    let reading = zones("act");
    let plan = LoadPlan::of(&two_zones(), &reading.reading);
    assert_eq!(plan.found.iter().map(|(id, environment)| (id.as_str(), environment.name.as_str())).collect::<Vec<_>>(), [("e1", "zone-1")]);
    assert_eq!(plan.missing.iter().map(|environment| environment.name.as_str()).collect::<Vec<_>>(), ["zone-9"]);
    assert_eq!(plan.added(), 2);
    assert_eq!(plan.removed(&reading.reading), 3);
    let names = |agent: &str, agent_type: &str| Names { environment: "zone-1".into(), agent: agent.into(), agent_type: agent_type.into(), ..Names::default() };
    let act = |action: Action, names: Names| Act { environment: zone_id(1), action, names };
    assert_eq!(
        plan.acts(&reading.reading),
        [
            act(Action::Remove { agent: agent_id(1) }, names("wanderer-1", "")),
            act(Action::Remove { agent: agent_id(2) }, names("wanderer-2", "")),
            act(Action::Remove { agent: agent_id(3) }, names("wanderer-3", "")),
            act(Action::Add { agent_type: "Wanderer".into(), name: "a".into(), saved_state: Some(json!({"x": 0.1, "y": 0.2, "heading": 1.0, "walls": "open"})) }, names("a", "Wanderer")),
            act(Action::Add { agent_type: "Wanderer".into(), name: "b".into(), saved_state: None }, names("b", "Wanderer")),
        ]
    );
}

/// The answer of an action made.
fn made(act: &Act) -> Outcome {
    let op = match act.action {
        Action::Pause => "pause",
        Action::Resume => "resume",
        Action::Remove { .. } => "remove",
        Action::Add { .. } => "add",
        Action::Create { .. } => "create",
        _ => "other",
    };
    Outcome { act: act.clone(), result: Ok(json!({"cam-admin": 1, "op": op, "paused": op == "pause", "id": "Added0000000001", "name": act.names.agent, "type": "Wanderer", "state": "alive"})) }
}

/// The answer of an action refused.
fn refused(act: &Act, error: &str) -> Outcome {
    Outcome { act: act.clone(), result: Ok(json!({"cam-admin": 1, "error": error})) }
}

/// A job begun, then the first reading after it, where it decides what to pause.
fn begun((mut job, step): (Job, Step), reading: &WanderersReading) -> (Job, Step) {
    assert_eq!(step, Step::Waits);
    let step = job.on_reading(reading);
    (job, step)
}

fn sent(step: Step) -> Vec<Act> {
    match step {
        Step::Sends(acts) => acts,
        other => panic!("{other:?}"),
    }
}

/// The ids and the actions of what a step sends.
fn aimed(acts: &[Act]) -> Vec<(String, Action)> {
    acts.iter().map(|act| (act.environment.clone(), act.action.clone())).collect()
}

/// All the outcomes but the last: each awaited, nothing to do yet; then what the last one gives.
fn outcomes(job: &mut Job, outcomes: Vec<Outcome>) -> Step {
    let count = outcomes.len();
    let mut last = None;
    for (rank, outcome) in outcomes.into_iter().enumerate() {
        let step = job.on_outcome(&outcome).expect("an action of the job");
        if rank + 1 < count {
            assert_eq!(step, Step::Waits);
        } else {
            last = Some(step);
        }
    }
    last.unwrap()
}

#[test]
fn saving_pauses_the_running_zones_reads_the_states_once_nothing_moves_then_lets_only_them_run_again() {
    let mut reading = zones("act");
    reading.reading.environments[2].environment.as_mut().unwrap()["paused"] = json!(true);
    let path = PathBuf::from("/somewhere/scenario.json");
    let (mut job, step) = begun(Job::save(path.clone(), &reading.reading, Lang::Fr), &reading);
    assert!(job.saves());
    let pauses = sent(step);
    assert_eq!(aimed(&pauses), [(zone_id(1), Action::Pause), (zone_id(2), Action::Pause), (zone_id(4), Action::Pause)]);
    // Nothing asked while the pauses have no outcome
    assert_eq!(job.on_reading(&reading), Step::Waits);
    // Another action of the window is not one of the job
    let other = Act { environment: zone_id(1), action: Action::Send { agent: agent_id(1), content: cam_wanderers::scene::walls_message(true) }, names: Names::default() };
    assert_eq!(job.on_outcome(&made(&other)), None);
    assert_eq!(outcomes(&mut job, pauses.iter().map(made).collect()), Step::Waits);
    // A reading that may have been read before the pauses is let go; then an agent on its way holds it back
    assert_eq!(job.on_reading(&reading), Step::Waits);
    let mut moving = reading.clone();
    wanderer(&mut moving, 4).state = AgentState::Transit;
    assert_eq!(job.on_reading(&moving), Step::Waits);
    assert_eq!(job.on_reading(&reading), Step::AskStates);
    // Asked again until a reading brings them
    assert_eq!(job.on_reading(&reading), Step::AskStates);
    let with_states = WanderersReading { saved_states: Some(states(&reading)), ..reading.clone() };
    let Step::Writes(scenario, to) = job.on_reading(&with_states) else { panic!("no scenario to write") };
    assert_eq!((scenario.agents(), to), (12, path.clone()));
    let resumes = sent(job.written(Ok(path)));
    assert_eq!(aimed(&resumes), [(zone_id(1), Action::Resume), (zone_id(2), Action::Resume), (zone_id(4), Action::Resume)]);
    assert_eq!(outcomes(&mut job, resumes.iter().map(made).collect()), Step::Ends("Scénario enregistré : 12 agents dans 4 zones, /somewhere/scenario.json.".into(), true));
}

#[test]
fn where_the_window_only_reads_saving_asks_the_states_at_once_writes_each_agent_once_and_says_it_read_without_a_pause() {
    let mut reading = zones("read");
    let (mut job, step) = begun(Job::save(PathBuf::from("/somewhere/scenario.json"), &reading.reading, Lang::En), &reading);
    assert_eq!(step, Step::AskStates);
    let mut saved = states(&reading);
    moved(&mut reading, 2, 4, (0.4, 0.4));
    saved.insert((zone_id(4), agent_id(2)), json!({"x": 0.4}));
    let mut on_its_way = wanderer(&mut reading, 1).clone();
    on_its_way.id = agent_id(2);
    on_its_way.state = AgentState::Transit;
    reading.reading.environments[0].agents.as_mut().unwrap().push(on_its_way);
    wanderer(&mut reading, 9).type_name = None;
    let Step::Writes(scenario, path) = job.on_reading(&WanderersReading { saved_states: Some(saved), ..reading }) else { panic!("no scenario to write") };
    assert_eq!(scenario.agents(), 11);
    assert_eq!(
        job.written(Ok(path)),
        Step::Ends("Scenario saved: 11 agents in 4 zones, /somewhere/scenario.json. Not saved (no type or no state): wanderer-9. Read without a pause: an agent going from one zone to another may be missing.".into(), true)
    );
}

#[test]
fn a_saving_given_up_or_not_written_lets_the_zones_it_paused_run_again_and_says_why() {
    // Agents on their way for too long
    let reading = zones("act");
    let (mut job, step) = begun(Job::save(PathBuf::from("scenario.json"), &reading.reading, Lang::Fr), &reading);
    let pauses = sent(step);
    outcomes(&mut job, pauses.iter().map(made).collect());
    let mut moving = reading.clone();
    wanderer(&mut moving, 4).state = AgentState::Transit;
    for _ in 1..JOB_READINGS {
        assert_eq!(job.on_reading(&moving), Step::Waits);
    }
    let resumes = sent(job.on_reading(&moving));
    assert_eq!(resumes.len(), 4);
    assert_eq!(outcomes(&mut job, resumes.iter().map(made).collect()), Step::Ends("Enregistrement abandonné : des agents restaient en route.".into(), false));

    // A pause refused: the others let run again, the refusal said
    let (mut job, step) = begun(Job::save(PathBuf::from("scenario.json"), &reading.reading, Lang::En), &reading);
    let pauses = sent(step);
    let mut answers: Vec<Outcome> = pauses.iter().map(made).collect();
    answers[1] = refused(&pauses[1], "not allowed");
    let resumes = sent(outcomes(&mut job, answers));
    assert_eq!(aimed(&resumes), [(zone_id(1), Action::Resume), (zone_id(3), Action::Resume), (zone_id(4), Action::Resume)]);
    let Step::Ends(said, false) = outcomes(&mut job, resumes.iter().map(made).collect()) else { panic!("not ended") };
    assert!(said.starts_with("Saving given up: "), "{said}");

    // The file not written: said, the zones let run again
    let (mut job, step) = begun(Job::save(PathBuf::from("scenario.json"), &reading.reading, Lang::En), &reading);
    outcomes(&mut job, sent(step).iter().map(made).collect());
    job.on_reading(&reading);
    assert_eq!(job.on_reading(&reading), Step::AskStates);
    assert!(matches!(job.on_reading(&WanderersReading { saved_states: Some(states(&reading)), ..reading.clone() }), Step::Writes(..)));
    let error = ScenarioError::Unwritable(PathBuf::from("/nowhere/scenario.json"), ErrorKind::PermissionDenied, "denied".into());
    let resumes = sent(job.written(Err(error)));
    assert_eq!(outcomes(&mut job, resumes.iter().map(made).collect()), Step::Ends("The file /nowhere/scenario.json cannot be written: access denied.".into(), false));
}

#[test]
fn loading_creates_the_zones_missing_here_pauses_every_zone_replaces_the_agents_of_the_zones_of_the_file_then_lets_them_run_again() {
    let reading = zones("act");
    let plan = LoadPlan::of(&two_zones(), &reading.reading);
    assert_eq!(plan.missing_said(Lang::Fr), ["« zone-9 » n'existe pas ici : elle est créée d'abord, avec 1 agent."]);
    let (mut job, step) = begun(Job::load(plan, &reading.reading, Lang::Fr), &reading);
    assert!(!job.saves());
    // zone-9 asked of the first zone, then awaited until a reading lists it
    let creates = sent(step);
    let names = Names { environment: "zone-1".into(), destination: "zone-9".into(), ..Names::default() };
    assert_eq!(creates, [Act { environment: zone_id(1), action: Action::Create { name: "zone-9".into() }, names }]);
    assert_eq!(outcomes(&mut job, creates.iter().map(made).collect()), Step::Waits);
    assert_eq!(job.on_reading(&reading), Step::Waits);
    let reading = with_zone(reading, 9);
    let pauses = sent(job.on_reading(&reading));
    assert_eq!(pauses.len(), 5);
    assert_eq!(outcomes(&mut job, pauses.iter().map(made).collect()), Step::Waits);
    assert_eq!(job.on_reading(&reading), Step::Waits);
    let acts = sent(job.on_reading(&reading));
    assert_eq!(acts, LoadPlan::of(&two_zones(), &reading.reading).acts(&reading.reading));
    assert_eq!(acts[5].environment, zone_id(9));
    // The second wanderer of the file refused
    let mut answers: Vec<Outcome> = acts.iter().map(made).collect();
    answers[4] = refused(&acts[4], "unknown agent type");
    let resumes = sent(outcomes(&mut job, answers));
    assert_eq!(resumes.len(), 5);
    let Step::Ends(said, false) = outcomes(&mut job, resumes.iter().map(made).collect()) else { panic!("not ended") };
    assert!(said.starts_with("Scénario chargé en partie : 2 agents ajoutés sur 3. "), "{said}");
    assert!(said.ends_with(" Zone créée : « zone-9 »."), "{said}");

    // Everything as asked
    let plan = LoadPlan::of(&Scenario { environments: vec![two_zones().environments[0].clone()] }, &reading.reading);
    let (mut job, step) = begun(Job::load(plan, &reading.reading, Lang::En), &reading);
    outcomes(&mut job, sent(step).iter().map(made).collect());
    job.on_reading(&reading);
    let acts = sent(job.on_reading(&reading));
    let resumes = sent(outcomes(&mut job, acts.iter().map(made).collect()));
    assert_eq!(outcomes(&mut job, resumes.iter().map(made).collect()), Step::Ends("Scenario loaded: 2 agents in 1 zone.".into(), true));

    // A zone without agents, there as in the file: nothing to replace, the zones run again at once
    let empty = Scenario { environments: vec![SavedEnvironment { name: "zone-9".into(), agents: Vec::new() }] };
    let (mut job, step) = begun(Job::load(LoadPlan::of(&empty, &reading.reading), &reading.reading, Lang::En), &reading);
    outcomes(&mut job, sent(step).iter().map(made).collect());
    job.on_reading(&reading);
    let resumes = sent(job.on_reading(&reading));
    assert!(resumes.len() == 5 && resumes.iter().all(|act| act.action == Action::Resume), "{resumes:?}");
    assert_eq!(outcomes(&mut job, resumes.iter().map(made).collect()), Step::Ends("Scenario loaded: 0 agents in 1 zone.".into(), true));
}

#[test]
fn a_loading_gives_up_before_any_pause_when_a_zone_is_not_created_or_does_not_come() {
    let reading = zones("act");
    // Refused: said, nothing paused
    let (mut job, step) = begun(Job::load(LoadPlan::of(&two_zones(), &reading.reading), &reading.reading, Lang::En), &reading);
    let creates = sent(step);
    let Step::Ends(said, false) = outcomes(&mut job, vec![refused(&creates[0], "this program creates no environment")]) else { panic!("not ended") };
    assert_eq!(said, "Loading given up: The program of \"zone-1\" creates no environment: it gave it no factory (set_environment_factory).");
    // Created, but never listed
    let (mut job, step) = begun(Job::load(LoadPlan::of(&two_zones(), &reading.reading), &reading.reading, Lang::En), &reading);
    outcomes(&mut job, sent(step).iter().map(made).collect());
    for _ in 1..JOB_READINGS {
        assert_eq!(job.on_reading(&reading), Step::Waits);
    }
    assert_eq!(job.on_reading(&reading), Step::Ends("Loading given up: the zones created did not come.".into(), false));
}

#[test]
fn an_agent_seen_before_and_listed_nowhere_holds_the_job_back_until_it_arrives() {
    // Between two zones: the one it left let it go, the one it goes to does not list it yet
    let reading = zones("act");
    let mut between = reading.clone();
    between.reading.environments[0].agents.as_mut().unwrap().retain(|row| row.id != agent_id(2));
    let mut arrived = reading.clone();
    moved(&mut arrived, 2, 4, (0.1, 0.5));
    let (mut job, step) = begun(Job::save(PathBuf::from("scenario.json"), &reading.reading, Lang::Fr), &reading);
    outcomes(&mut job, sent(step).iter().map(made).collect());
    assert_eq!(job.on_reading(&reading), Step::Waits);
    assert_eq!(job.on_reading(&between), Step::Waits);
    assert_eq!(job.on_reading(&arrived), Step::AskStates);
    // The states of a reading where it is nowhere are asked again
    assert_eq!(job.on_reading(&WanderersReading { saved_states: Some(states(&between)), ..between.clone() }), Step::AskStates);
    let Step::Writes(scenario, _) = job.on_reading(&WanderersReading { saved_states: Some(states(&arrived)), ..arrived.clone() }) else { panic!("no scenario to write") };
    assert_eq!(scenario.agents(), 12);

    // A loading holds back the same way: no removal sent while one is listed nowhere
    let plan = LoadPlan::of(&Scenario { environments: vec![two_zones().environments[0].clone()] }, &reading.reading);
    let (mut job, step) = begun(Job::load(plan, &reading.reading, Lang::Fr), &reading);
    outcomes(&mut job, sent(step).iter().map(made).collect());
    assert_eq!(job.on_reading(&reading), Step::Waits);
    assert_eq!(job.on_reading(&between), Step::Waits);
    assert!(matches!(job.on_reading(&arrived), Step::Sends(_)));
}

#[test]
fn a_job_decides_what_to_pause_on_the_first_reading_after_it_began_not_on_an_older_one() {
    // Read before the click, at the end of an earlier saving: zone-1 and zone-2 still said paused
    let mut before = zones("act");
    for environment in before.reading.environments.iter_mut().take(2) {
        environment.environment.as_mut().unwrap()["paused"] = json!(true);
    }
    let (mut job, step) = Job::save(PathBuf::from("scenario.json"), &before.reading, Lang::Fr);
    assert_eq!(step, Step::Waits);
    let pauses = sent(job.on_reading(&zones("act")));
    assert_eq!(aimed(&pauses), (1..=4).map(|zone| (zone_id(zone), Action::Pause)).collect::<Vec<_>>());
    // No zone read: given up, nothing written
    let (mut job, _) = Job::save(PathBuf::from("scenario.json"), &before.reading, Lang::En);
    assert_eq!(job.on_reading(&WanderersReading::default()), Step::Ends("Saving given up: no zone answered.".into(), false));
}

#[cfg(unix)]
#[test]
fn a_file_written_again_is_replaced_whole_so_a_reader_of_the_old_one_still_reads_it_whole() {
    use std::io::Read;
    let folder = folder("replace");
    let path = folder.join("scenario.json");
    let old = two_zones();
    old.write(&path).unwrap();
    let mut reader = std::fs::File::open(&path).unwrap();
    let mut new = two_zones();
    new.environments.push(SavedEnvironment { name: "zone-2".into(), agents: vec![agent("wanderer-9", None)] });
    new.write(&path).unwrap();
    // Renamed over the old file, not written into it: what was opened before is the old file, whole
    let mut text = String::new();
    reader.read_to_string(&mut text).unwrap();
    assert_eq!(Scenario::of_text(&text, &path).unwrap(), old);
    assert_eq!(Scenario::read(&path).unwrap(), new);
}
