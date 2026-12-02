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

//! The commands of `cam` that read the administration channel (docs/ADMIN.md), on the machine bus.

use crate::cli::{Command, Options};
use crate::output::{agent_state, cell, fields, label, mode, pretty, table};
use crate::text::{Lang, Msg};
use cam_protocol::admin::{AdminClient, ClientConfig, EnvironmentInfo};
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

/// Run a command that reads the administration channel.
pub fn run(options: &Options) -> Outcome {
    let mut client = join(options)?;
    let outcome = match &options.command {
        Command::EnvList => Ok(env_list(&client, options)),
        Command::EnvInfo(environment) => env_info(&mut client, options, environment),
        Command::AgentList(environment) => agent_list(&mut client, options, environment),
        Command::AgentInfo(environment, agent) => agent_info(&mut client, options, environment, agent),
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

/// The answer of an environment, or the message of its error field.
fn ask(client: &mut AdminClient, options: &Options, environment: &EnvironmentInfo, request: &Value) -> Result<Value, String> {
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
    match answer.get("error").and_then(Value::as_str) {
        None => Ok(answer),
        Some("administration off") => Err(Msg::AdminOff.format(options.lang, &[&environment.name])),
        Some(other) => Err(options.lang.pick(&format!("Erreur de « {} » : {other}", environment.name), &format!("Error from \"{}\": {other}", environment.name)).to_string()),
    }
}

fn request(operation: &str) -> Value {
    json!({"cam-admin": 1, "op": operation})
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
    let answer = ask(client, options, &environment, &request("environment"))?;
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
    let answer = ask(client, options, &environment, &request("agents"))?;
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
    let agents = ask(client, options, &environment, &request("agents"))?;
    let id = agent_id(agents["agents"].as_array().map_or(&[][..], Vec::as_slice), agent, &environment.name, options.lang)?;
    let mut one = request("agent");
    one["id"] = Value::String(id);
    let answer = ask(client, options, &environment, &one)?;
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
}
