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

//! The commands of `cam` that read and act through the administration channel (docs/ADMIN.md), and the message sent to
//! an agent, on the network of the options.

use crate::cli::{Command, Options};
use crate::output::{agent_state, cell, fields, label, mode, pretty, role, table, yes_no};
use crate::text::{Lang, Msg};
use cam_protocol::admin::{AdminClient, ClientConfig, EnvironmentInfo, MessageContent};
use cam_protocol::request;
use cam_protocol::{Error, ErrorKind};
use serde_json::{Value, json};
use std::time::Duration;

/// How long the environments are awaited after the links are up, when nothing more comes.
pub const QUIET: Duration = Duration::from_millis(150);

/// What a command gives: its text on success, or its message on failure (exit code 1).
pub type Outcome = Result<String, String>;

/// Join the namespace of the options.
pub fn join(options: &Options) -> Result<AdminClient, String> {
    let config = ClientConfig { namespace: options.namespace.clone(), network: options.network.clone(), ..ClientConfig::default() };
    let mut client = AdminClient::join(config).map_err(|error| describe(&error, options))?;
    client.discover(QUIET, options.timeout);
    Ok(client)
}

/// Run a command that reads or acts through the administration channel, or sends a message.
pub fn run(options: &Options) -> Outcome {
    let mut client = join(options)?;
    let outcome = match &options.command {
        Command::EnvList => Ok(env_list(&client, options)),
        Command::EnvInfo(environment) => env_info(&mut client, options, environment),
        Command::EnvPause(environment) => env_pause_or_resume(&mut client, options, environment, true),
        Command::EnvResume(environment) => env_pause_or_resume(&mut client, options, environment, false),
        Command::EnvStep(environment, turns) => env_step(&mut client, options, environment, *turns),
        Command::TypeList(environment) => type_list(&mut client, options, environment),
        Command::AgentList(environment) => agent_list(&mut client, options, environment),
        Command::AgentInfo(environment, agent) => agent_info(&mut client, options, environment, agent),
        Command::AgentAdd(environment, agent_type, name, saved_state) => agent_add(&mut client, options, environment, (agent_type, name), saved_state.as_ref()),
        Command::AgentRemove(environment, agent) => agent_remove(&mut client, options, environment, agent),
        Command::AgentMove(environment, agent, destination) => agent_move(&mut client, options, environment, agent, destination),
        Command::MsgSend(environment, agent, content) => msg_send(&mut client, options, environment, agent, content),
        Command::Doctor | Command::Help | Command::Version => Ok(String::new()),
    };
    client.leave();
    outcome
}

/// An error of the protocol library, said in the language asked.
pub fn describe(error: &Error, options: &Options) -> String {
    let lang = options.lang;
    match error.kind {
        ErrorKind::UnknownEnvironment => lang.pick(
            &format!("Aucun environnement de ce nom dans l'espace « {} » ({}). `cam env list` les donne.", options.namespace, error.message),
            &format!("No such environment in namespace \"{}\" ({}). `cam env list` lists them.", options.namespace, error.message),
        )
        .to_string(),
        ErrorKind::Ambiguous => lang
            .pick(&format!("{} : donne l'id complet.", error.message), &format!("{}: give the whole id.", error.message))
            .to_string(),
        ErrorKind::Timeout => lang
            .pick(&format!("Pas de réponse à temps ({}). Essaie un --timeout plus long.", error.message), &format!("No answer in time ({}). Try a longer --timeout.", error.message))
            .to_string(),
        ErrorKind::InvalidConfiguration => lang
            .pick(
                &format!("Espace invalide « {} » : lettres minuscules, chiffres et « - », 32 caractères au plus.", options.namespace),
                &format!("Invalid namespace \"{}\": lowercase letters, digits and \"-\", 32 characters at most.", options.namespace),
            )
            .to_string(),
        ErrorKind::Io => lang
            .pick(&format!("Le dossier de rendez-vous n'est pas utilisable : {}", error.message), &format!("The rendezvous folder cannot be used: {}", error.message))
            .to_string(),
        ErrorKind::Unreachable => lang.pick(&format!("Réseau injoignable : {}", error.message), &format!("Network not reached: {}", error.message)).to_string(),
        ErrorKind::InvalidUrl => lang.pick(&format!("URL refusée : {}", error.message), &format!("URL refused: {}", error.message)).to_string(),
        ErrorKind::NotSupported => lang.pick(&format!("Pas pris en charge par les outils : {}", error.message), &format!("Not supported by the tools: {}", error.message)).to_string(),
        _ => lang.pick(&format!("Erreur : {}", error.message), &format!("Error: {}", error.message)).to_string(),
    }
}

/// What a request aims at, to say its errors with names: the environment and, for an action on an agent, the agent, its
/// type and the environment it goes to.
#[derive(Debug, Default, Clone, Copy)]
struct Aim<'a> {
    environment: &'a str,
    agent: &'a str,
    agent_type: &'a str,
    destination: &'a str,
}

impl<'a> Aim<'a> {
    fn at(environment: &'a EnvironmentInfo) -> Self {
        Self { environment: &environment.name, ..Self::default() }
    }
}

/// The error of an answer said in the language asked: the errors of docs/ADMIN.md that a command meets, with what to
/// do; any other as the channel wrote it.
fn refusal(answer: &Value, aim: &Aim, lang: Lang) -> String {
    let error = answer["error"].as_str().unwrap_or("·");
    let operation = answer["op"].as_str().unwrap_or("·");
    match error {
        "administration off" => Msg::AdminOff.format(lang, &[aim.environment]),
        "not allowed" => Msg::NotAllowed.format(lang, &[aim.environment, operation, &role(answer["role"].as_str().unwrap_or("·"), lang)]),
        "unknown agent" => Msg::UnknownAgent.format(lang, &[aim.agent, aim.environment]),
        "unknown agent type" if operation == "move" => Msg::CannotTravel.format(lang, &[aim.agent]),
        "unknown agent type" => Msg::UnknownType.format(lang, &[aim.environment, aim.agent_type, aim.environment]),
        "unknown destination" => Msg::UnknownDestination.format(lang, &[aim.environment, aim.destination]),
        "already in this environment" => Msg::AlreadyThere.format(lang, &[aim.agent, aim.environment]),
        "in transit" => Msg::InTransit.format(lang, &[aim.agent]),
        "not connected" => Msg::NotConnected.format(lang, &[aim.environment]),
        "the name cam-admin is reserved for the administration service" => Msg::ReservedName.text(lang).to_string(),
        other if other.starts_with("unknown operation") => Msg::UnknownOperation.format(lang, &[aim.environment, operation]),
        other => lang.pick(&format!("Erreur de « {} » : {other}", aim.environment), &format!("Error from \"{}\": {other}", aim.environment)).to_string(),
    }
}

/// The answer of an environment, or the message of its error field.
fn ask(client: &mut AdminClient, options: &Options, environment: &EnvironmentInfo, request: &Value, aim: &Aim) -> Result<Value, String> {
    let answer = client.ask(&environment.id, request, options.timeout).map_err(|error| {
        if error.kind == ErrorKind::Timeout {
            let milliseconds = options.timeout.as_millis().to_string();
            options
                .lang
                .pick(
                    &format!("Pas de réponse de « {} » en {milliseconds} ms : environnement bloqué dans un tour, ou essaie un --timeout plus long.", environment.name),
                    &format!("No answer from \"{}\" within {milliseconds} ms: an environment stuck in a turn, or try a longer --timeout.", environment.name),
                )
                .to_string()
        } else {
            describe(&error, options)
        }
    })?;
    if answer.get("error").is_some() {
        return Err(refusal(&answer, aim, options.lang));
    }
    Ok(answer)
}

/// The environment a text names, or what to do when none or several match.
fn find(client: &AdminClient, options: &Options, query: &str) -> Result<EnvironmentInfo, String> {
    client.find(query).map_err(|error| match error.kind {
        ErrorKind::UnknownEnvironment => options
            .lang
            .pick(
                &format!("Aucun environnement « {query} » dans l'espace « {} ». `cam env list` les donne.", options.namespace),
                &format!("No environment \"{query}\" in namespace \"{}\". `cam env list` lists them.", options.namespace),
            )
            .to_string(),
        ErrorKind::Ambiguous => {
            let ids: Vec<String> = client
                .environments()
                .into_iter()
                .filter(|environment| environment.name == query || environment.id.starts_with(query))
                .map(|environment| environment.id)
                .collect();
            options
                .lang
                .pick(
                    &format!("Plusieurs environnements correspondent à « {query} » : {} ; donne l'id complet.", ids.join(", ")),
                    &format!("Several environments match \"{query}\": {}; give the whole id.", ids.join(", ")),
                )
                .to_string()
        }
        _ => describe(&error, options),
    })
}

fn env_list(client: &AdminClient, options: &Options) -> String {
    let environments = client.environments();
    if options.json {
        let list: Vec<Value> = environments
            .iter()
            .map(|environment| json!({"id": environment.id, "name": environment.name, "node": environment.node_id, "agents": environment.agents}))
            .collect();
        return Value::Array(list).to_string();
    }
    if environments.is_empty() {
        return Msg::NoEnvironment.format(options.lang, &[&options.namespace]);
    }
    let lang = options.lang;
    let mut header = vec![Msg::Name.text(lang), Msg::Agents.text(lang), Msg::Id.text(lang)];
    if options.verbose {
        header.extend([Msg::Node.text(lang), Msg::Version.text(lang)]);
    }
    let rows: Vec<Vec<String>> = environments
        .iter()
        .map(|environment| {
            let mut row = vec![environment.name.clone(), environment.agents.to_string(), environment.id.clone()];
            if options.verbose {
                row.extend([environment.node_id.clone(), format!("{}.{}", environment.version.0, environment.version.1)]);
            }
            row
        })
        .collect();
    table(&header, &rows)
}

fn env_info(client: &mut AdminClient, options: &Options, query: &str) -> Outcome {
    let environment = find(client, options, query)?;
    let answer = ask(client, options, &environment, &request::environment(), &Aim::at(&environment))?;
    if options.json {
        return Ok(answer.to_string());
    }
    let lang = options.lang;
    let pairs = vec![
        (label(Msg::Name, lang), cell(&answer["name"])),
        (label(Msg::Id, lang), cell(&answer["id"])),
        (Msg::Namespace.text(lang).to_string(), cell(&answer["namespace"])),
        (label(Msg::Node, lang), cell(&answer["node"])),
        (Msg::Mode.text(lang).to_string(), mode(answer["mode"].as_str().unwrap_or("·"), lang)),
        (Msg::Boundaries.text(lang).to_string(), cell(&answer["boundaries"])),
        (label(Msg::Agents, lang), cell(&answer["agents"])),
        (Msg::Paused.text(lang).to_string(), yes_no(&answer["paused"], lang)),
        (Msg::Role.text(lang).to_string(), role(answer["role"].as_str().unwrap_or("·"), lang)),
    ];
    let mut text = fields(&pairs);
    if options.verbose
        && let Some(statistics) = answer["statistics"].as_object().filter(|statistics| !statistics.is_empty())
    {
        let counters: Vec<(String, String)> = statistics.iter().map(|(name, value)| (format!("  {name}"), cell(value))).collect();
        text.push_str(&format!("\n{} :\n{}", Msg::Statistics.text(lang), fields(&counters)));
    }
    Ok(text)
}

fn agent_list(client: &mut AdminClient, options: &Options, query: &str) -> Outcome {
    let environment = find(client, options, query)?;
    let answer = ask(client, options, &environment, &request::agents(), &Aim::at(&environment))?;
    if options.json {
        return Ok(answer.to_string());
    }
    let agents = answer["agents"].as_array().cloned().unwrap_or_default();
    if agents.is_empty() {
        return Ok(Msg::NoAgent.format(options.lang, &[&environment.name]));
    }
    let lang = options.lang;
    let rows: Vec<Vec<String>> = agents
        .iter()
        .map(|agent| vec![cell(&agent["name"]), cell(&agent["type"]), agent_state(agent["state"].as_str().unwrap_or("·"), lang), cell(&agent["id"])])
        .collect();
    Ok(table(&[Msg::Name.text(lang), Msg::Type.text(lang), Msg::State.text(lang), Msg::Id.text(lang)], &rows))
}

/// The id of an agent named by its id or its name, from the agents of its environment.
fn agent_id(agents: &[Value], query: &str, environment: &str, lang: Lang) -> Result<String, String> {
    if agents.iter().any(|agent| agent["id"] == query) {
        return Ok(query.to_string());
    }
    let named: Vec<&Value> = agents.iter().filter(|agent| agent["name"] == query).collect();
    match named.as_slice() {
        [one] => Ok(cell(&one["id"])),
        [] => Err(Msg::UnknownAgent.format(lang, &[query, environment])),
        several => {
            let ids: Vec<String> = several.iter().map(|agent| cell(&agent["id"])).collect();
            Err(lang
                .pick(&format!("Plusieurs agents s'appellent « {query} » : {} ; donne son id.", ids.join(", ")), &format!("Several agents are named \"{query}\": {}; give its id.", ids.join(", ")))
                .to_string())
        }
    }
}

fn agent_info(client: &mut AdminClient, options: &Options, query: &str, agent: &str) -> Outcome {
    let environment = find(client, options, query)?;
    let id = find_agent(client, options, &environment, agent)?;
    let answer = ask(client, options, &environment, &request::agent(&id), &Aim { agent, ..Aim::at(&environment) })?;
    if options.json {
        return Ok(answer.to_string());
    }
    let lang = options.lang;
    let pairs = vec![
        (label(Msg::Name, lang), cell(&answer["name"])),
        (label(Msg::Id, lang), cell(&answer["id"])),
        (label(Msg::Type, lang), cell(&answer["type"])),
        (label(Msg::State, lang), agent_state(answer["state"].as_str().unwrap_or("·"), lang)),
        (Msg::Observables.text(lang).to_string(), pretty(&answer["observables"])),
        (Msg::SavedState.text(lang).to_string(), pretty(&answer["saved_state"])),
    ];
    Ok(fields(&pairs))
}

/// The id of an agent of an environment, named by its id or its name, from the agents the environment lists.
fn find_agent(client: &mut AdminClient, options: &Options, environment: &EnvironmentInfo, agent: &str) -> Result<String, String> {
    let agents = ask(client, options, environment, &request::agents(), &Aim::at(environment))?;
    agent_id(agents["agents"].as_array().map_or(&[][..], Vec::as_slice), agent, &environment.name, options.lang)
}

/// `env pause` and `env resume`.
fn env_pause_or_resume(client: &mut AdminClient, options: &Options, query: &str, pause: bool) -> Outcome {
    let environment = find(client, options, query)?;
    let (asked, said) = if pause { (request::pause(), Msg::NowPaused) } else { (request::resume(), Msg::Resumed) };
    let answer = ask(client, options, &environment, &asked, &Aim::at(&environment))?;
    if options.json {
        return Ok(answer.to_string());
    }
    Ok(said.format(options.lang, &[&environment.name]))
}

fn env_step(client: &mut AdminClient, options: &Options, query: &str, turns: u32) -> Outcome {
    let environment = find(client, options, query)?;
    let answer = ask(client, options, &environment, &request::step(turns), &Aim::at(&environment))?;
    if options.json {
        return Ok(answer.to_string());
    }
    // The turns the environment says it runs
    let run = answer["turns"].as_u64().unwrap_or_else(|| u64::from(turns));
    let lang = options.lang;
    let noun = lang.agree(usize::try_from(run).unwrap_or(usize::MAX), ("tour", "tours"), ("turn", "turns"));
    Ok(Msg::Stepped.format(lang, &[&environment.name, &run.to_string(), noun]))
}

fn type_list(client: &mut AdminClient, options: &Options, query: &str) -> Outcome {
    let environment = find(client, options, query)?;
    let answer = ask(client, options, &environment, &request::types(), &Aim::at(&environment))?;
    if options.json {
        return Ok(answer.to_string());
    }
    let types: Vec<String> = answer["types"].as_array().map_or_else(Vec::new, |types| types.iter().map(cell).collect());
    if types.is_empty() {
        return Ok(Msg::NoType.format(options.lang, &[&environment.name]));
    }
    Ok(types.join("\n"))
}

fn agent_add(client: &mut AdminClient, options: &Options, query: &str, (agent_type, name): (&str, &str), saved_state: Option<&Value>) -> Outcome {
    let environment = find(client, options, query)?;
    let aim = Aim { agent: name, agent_type, ..Aim::at(&environment) };
    let answer = ask(client, options, &environment, &request::add(agent_type, name, saved_state), &aim)?;
    if options.json {
        return Ok(answer.to_string());
    }
    Ok(Msg::Added.format(options.lang, &[name, agent_type, &environment.name, &cell(&answer["id"])]))
}

fn agent_remove(client: &mut AdminClient, options: &Options, query: &str, agent: &str) -> Outcome {
    let environment = find(client, options, query)?;
    let id = find_agent(client, options, &environment, agent)?;
    let answer = ask(client, options, &environment, &request::remove(&id), &Aim { agent, ..Aim::at(&environment) })?;
    if options.json {
        return Ok(answer.to_string());
    }
    Ok(Msg::Removed.format(options.lang, &[agent, &environment.name]))
}

fn agent_move(client: &mut AdminClient, options: &Options, query: &str, agent: &str, destination: &str) -> Outcome {
    let environment = find(client, options, query)?;
    let destination = find(client, options, destination)?;
    let id = find_agent(client, options, &environment, agent)?;
    let aim = Aim { agent, destination: &destination.name, ..Aim::at(&environment) };
    let answer = ask(client, options, &environment, &request::move_agent(&id, &destination.id), &aim)?;
    if options.json {
        return Ok(answer.to_string());
    }
    Ok(Msg::Moving.format(options.lang, &[agent, &environment.name, &destination.name]))
}

fn msg_send(client: &mut AdminClient, options: &Options, query: &str, agent: &str, content: &MessageContent) -> Outcome {
    let environment = find(client, options, query)?;
    let id = find_agent(client, options, &environment, agent)?;
    client.send(&environment.id, &id, content).map_err(|error| describe(&error, options))?;
    if options.json {
        let encoding = match content {
            MessageContent::Text(_) => "text",
            MessageContent::Json(_) => "json",
        };
        return Ok(json!({"sent": true, "environment": environment.id, "agent": id, "encoding": encoding}).to_string());
    }
    Ok(Msg::Sent.format(options.lang, &[agent, &environment.name]))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_agent_is_found_by_its_id_or_by_a_name_that_only_one_agent_has() {
        let agents = vec![json!({"id": "A1", "name": "sensor"}), json!({"id": "B2", "name": "pump"}), json!({"id": "C3", "name": "pump"})];
        assert_eq!(agent_id(&agents, "B2", "site", Lang::Fr).unwrap(), "B2");
        assert_eq!(agent_id(&agents, "sensor", "site", Lang::Fr).unwrap(), "A1");
        assert!(agent_id(&agents, "pump", "site", Lang::Fr).unwrap_err().contains("B2, C3"));
        assert_eq!(agent_id(&agents, "valve", "site", Lang::En).unwrap_err(), "No agent \"valve\" in \"site\".");
    }

    #[test]
    fn each_refusal_of_an_action_is_said_with_what_to_do() {
        let aim = Aim { environment: "site", agent: "display-1", agent_type: "Nothing", destination: "labo" };
        let said = |answer: Value, lang| refusal(&answer, &aim, lang);
        assert_eq!(
            said(json!({"cam-admin": 1, "op": "pause", "error": "not allowed", "role": "read"}), Lang::Fr),
            "« site » refuse pause : ce client n'a que le rôle lecture. Une action se fait depuis la machine, ou sur un réseau que l'environnement ouvre en action (docs/ADMIN.md)."
        );
        assert_eq!(
            said(json!({"cam-admin": 1, "op": "pause", "error": "not allowed", "role": "read"}), Lang::En),
            "\"site\" refuses pause: this client only has the role read. An action is made from the machine, or over a network that the environment opens to act (docs/ADMIN.md)."
        );
        for (error, operation, french, english) in [
            ("unknown operation pause", "pause", "« site » ne connaît pas pause : un environnement d'avant les actions, qui ne fait que lire.", "\"site\" does not know pause: an environment older than the actions, which can only be read."),
            ("unknown agent type", "add", "« site » n'accepte pas le type « Nothing ». `cam type list site` les donne.", "\"site\" does not accept the type \"Nothing\". `cam type list site` lists them."),
            ("unknown agent type", "move", "display-1 ne peut pas voyager : son type n'est pas enregistré (register_agent_type).", "display-1 cannot travel: its type is not registered (register_agent_type)."),
            ("unknown agent", "remove", "Aucun agent « display-1 » dans « site ».", "No agent \"display-1\" in \"site\"."),
            ("unknown destination", "move", "« site » ne voit pas « labo » en ligne.", "\"site\" does not see \"labo\" online."),
            ("already in this environment", "move", "display-1 est déjà dans « site ».", "display-1 is already in \"site\"."),
            ("in transit", "move", "display-1 est déjà en route.", "display-1 is already on its way."),
            ("not connected", "move", "« site » n'a pas de transport : il ne peut pas envoyer d'agent.", "\"site\" has no transport: it cannot send an agent away."),
            ("the name cam-admin is reserved for the administration service", "add", "Le nom cam-admin est réservé au service d'administration.", "The name cam-admin is reserved for the administration service."),
            ("administration off", "pause", "L'administration est coupée dans « site ».", "Administration is off in \"site\"."),
            ("load_state failed: bad", "add", "Erreur de « site » : load_state failed: bad", "Error from \"site\": load_state failed: bad"),
        ] {
            let answer = json!({"cam-admin": 1, "op": operation, "error": error});
            assert_eq!((said(answer.clone(), Lang::Fr), said(answer, Lang::En)), (french.to_string(), english.to_string()), "{error}");
        }
    }
}
