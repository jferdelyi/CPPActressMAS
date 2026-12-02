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

//! `cam doctor`, on the model of `ros2 doctor`: a line per check (ok, a warning or an error, with what to do), then
//! « 5 vérifications sur 5 passent » or the checks that failed; warnings do not fail. `--report` adds what a request for
//! help needs.

use crate::cli::Options;
use crate::commands::{QUIET, describe};
use crate::output::fields;
use crate::text::{Lang, Msg};
use cam_protocol::admin::{AdminClient, ClientConfig};
use cam_protocol::envelope::{VERSION_MAJOR, VERSION_MINOR};
use cam_protocol::machine_bus::{SocketReport, inspect, rendezvous_folder};
use serde_json::{Value, json};

/// How a check went.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Status {
    /// Nothing to do.
    Ok,
    /// Something to look at, which does not stop the system.
    Warning,
    /// Something that stops the system or the tools.
    Error,
}

/// One check and what it found.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Check {
    /// What is checked.
    pub name: Msg,
    /// How it went.
    pub status: Status,
    /// What was found, and what to do when it is not ok.
    pub detail: String,
}

impl Check {
    fn new(name: Msg, status: Status, detail: impl Into<String>) -> Self {
        Self { name, status, detail: detail.into() }
    }
}

/// The line of a check.
pub fn line(check: &Check, lang: Lang) -> String {
    let status = match check.status {
        Status::Ok => Msg::Ok,
        Status::Warning => Msg::Warning,
        Status::Error => Msg::Error,
    };
    format!("{:<9}  {} : {}", status.text(lang), check.name.text(lang), check.detail)
}

/// The last line: every check passed, or which ones failed.
pub fn summary(checks: &[Check], lang: Lang) -> String {
    let failed: Vec<&str> = checks.iter().filter(|check| check.status == Status::Error).map(|check| check.name.text(lang)).collect();
    let total = checks.len();
    match (failed.len(), lang) {
        (0, Lang::Fr) => format!("{total} vérifications sur {total} passent"),
        (0, Lang::En) => format!("All {total} checks passed"),
        (1, Lang::Fr) => format!("1 vérification sur {total} échoue : {}", failed[0]),
        (count, Lang::Fr) => format!("{count} vérifications sur {total} échouent : {}", failed.join(", ")),
        (count, Lang::En) => format!("{count}/{total} checks failed: {}", failed.join(", ")),
    }
}

/// A count and its noun, singular or plural, in the language asked.
fn plural(count: usize, lang: Lang, french: (&str, &str), english: (&str, &str)) -> String {
    let (singular, several) = match lang {
        Lang::Fr => french,
        Lang::En => english,
    };
    format!("{count} {}", if count > 1 { several } else { singular })
}

fn socket_name(report: &SocketReport) -> String {
    report.path.file_name().map_or_else(String::new, |name| name.to_string_lossy().into_owned())
}

/// Run the checks; the text to print and true when one failed.
pub fn run(options: &Options) -> (String, bool) {
    let lang = options.lang;
    let mut checks = Vec::new();
    let mut report = Vec::new();

    // 1. The rendezvous folder
    let folder = match rendezvous_folder(None, &options.namespace) {
        Ok(folder) => folder,
        Err(error) => {
            checks.push(Check::new(Msg::CheckFolder, Status::Error, describe(&error, options)));
            return finish(&checks, &report, options);
        }
    };
    let shown = folder.display().to_string();
    report.push(("folder".to_string(), shown.clone()));
    if folder.is_dir() {
        checks.push(Check::new(Msg::CheckFolder, Status::Ok, shown.clone()));
    } else {
        checks.push(Check::new(
            Msg::CheckFolder,
            Status::Warning,
            lang.pick(&format!("{shown} n'existe pas encore : aucun processus de l'espace n'a tourné ici"), &format!("{shown} does not exist yet: no process of the namespace ran here")),
        ));
    }

    // 2. The sockets, each one tried once before this process joins
    let sockets = inspect(&folder);
    let alive = sockets.iter().filter(|socket| socket.alive).count();
    let stale: Vec<String> = sockets.iter().filter(|socket| !socket.alive).map(socket_name).collect();
    let listening = plural(alive, lang, ("processus à l'écoute", "processus à l'écoute"), ("process listening", "processes listening"));
    if stale.is_empty() {
        checks.push(Check::new(Msg::CheckSockets, Status::Ok, listening));
    } else {
        checks.push(Check::new(
            Msg::CheckSockets,
            Status::Warning,
            lang.pick(
                &format!("{listening} ; laissées par un processus arrêté : {} (retirées à la connexion suivante)", stale.join(", ")),
                &format!("{listening}; left by a stopped process: {} (removed at the next connection)", stale.join(", ")),
            ),
        ));
    }
    for socket in &sockets {
        report.push((format!("socket {}", socket_name(socket)), format!("{} ({} s)", if socket.alive { "alive" } else { "stale" }, socket.age.as_secs())));
    }

    // 3. The links: every process listening says hello and announces its environments
    let config = ClientConfig { namespace: options.namespace.clone(), name: "cam-doctor".into(), ..ClientConfig::default() };
    let mut client = match AdminClient::join(config) {
        Ok(client) => client,
        Err(error) => {
            checks.push(Check::new(Msg::CheckLinks, Status::Error, describe(&error, options)));
            return finish(&checks, &report, options);
        }
    };
    client.discover(QUIET, options.timeout);
    let linked = client.linked_nodes();
    if linked.len() < alive {
        checks.push(Check::new(
            Msg::CheckLinks,
            Status::Error,
            lang.pick(
                &format!("{} liés sur {alive} à l'écoute : un processus accepte la connexion sans dire bonjour (une autre version ?)", linked.len()),
                &format!("{} linked out of {alive} listening: a process accepts the connection without a hello (another version?)", linked.len()),
            ),
        ));
    } else {
        checks.push(Check::new(Msg::CheckLinks, Status::Ok, plural(linked.len(), lang, ("processus lié", "processus liés"), ("process linked", "processes linked"))));
    }
    report.push(("client node".into(), client.node_id().to_string()));
    report.push(("client environment".into(), client.environment_id().to_string()));

    // 4. The versions of the envelope, and the envelopes this process could not read
    let environments = client.environments();
    let older: Vec<String> = environments.iter().filter(|environment| environment.version.1 < VERSION_MINOR).map(|environment| environment.name.clone()).collect();
    let ours = format!("{VERSION_MAJOR}.{VERSION_MINOR}");
    if client.rejected() > 0 {
        checks.push(Check::new(
            Msg::CheckVersions,
            Status::Error,
            lang.pick(
                &format!("{} enveloppe(s) illisible(s) reçue(s) : un pair parle un autre codec ou une autre version (cam lit protobuf {ours})", client.rejected()),
                &format!("{} unreadable envelope(s) received: a peer speaks another codec or version (cam reads protobuf {ours})", client.rejected()),
            ),
        ));
    } else if environments.is_empty() {
        checks.push(Check::new(Msg::CheckVersions, Status::Warning, lang.pick("aucun environnement annoncé dans l'espace", "no environment announced in the namespace")));
    } else if older.is_empty() {
        checks.push(Check::new(Msg::CheckVersions, Status::Ok, lang.pick(&format!("toutes en {ours}"), &format!("all in {ours}"))));
    } else {
        checks.push(Check::new(
            Msg::CheckVersions,
            Status::Warning,
            lang.pick(
                &format!("en version plus ancienne que {ours} : {} (le nom de l'expéditeur manque)", older.join(", ")),
                &format!("older than {ours}: {} (the name of the sender is missing)", older.join(", ")),
            ),
        ));
    }

    // 5. The administration of each environment
    let mut silent = Vec::new();
    let mut off = Vec::new();
    for environment in &environments {
        report.push((
            format!("environment {}", environment.name),
            format!("{} node {} agents {} envelope {}.{}", environment.id, environment.node_id, environment.agents, environment.version.0, environment.version.1),
        ));
        match client.ask(&environment.id, &json!({"cam-admin": 1, "op": "environment"}), options.timeout) {
            Ok(answer) if answer.get("error").and_then(Value::as_str) == Some("administration off") => off.push(environment.name.clone()),
            Ok(_) => {}
            Err(_) => silent.push(environment.name.clone()),
        }
    }
    let answered = environments.len() - silent.len() - off.len();
    let answering = plural(answered, lang, ("environnement répond", "environnements répondent"), ("environment answers", "environments answer"));
    if !silent.is_empty() {
        checks.push(Check::new(
            Msg::CheckAdmin,
            Status::Error,
            lang.pick(
                &format!("{answering} ; sans réponse : {} (environnement bloqué dans un tour, ou --timeout trop court)", silent.join(", ")),
                &format!("{answering}; no answer: {} (an environment stuck in a turn, or a --timeout too short)", silent.join(", ")),
            ),
        ));
    } else if !off.is_empty() {
        checks.push(Check::new(
            Msg::CheckAdmin,
            Status::Warning,
            lang.pick(&format!("{answering} ; administration coupée : {}", off.join(", ")), &format!("{answering}; administration off: {}", off.join(", "))),
        ));
    } else {
        checks.push(Check::new(Msg::CheckAdmin, Status::Ok, answering));
    }
    report.push(("rejected envelopes".into(), client.rejected().to_string()));
    client.leave();
    finish(&checks, &report, options)
}

fn finish(checks: &[Check], report: &[(String, String)], options: &Options) -> (String, bool) {
    let lang = options.lang;
    let mut lines: Vec<String> = checks.iter().map(|check| line(check, lang)).collect();
    lines.push(String::new());
    lines.push(summary(checks, lang));
    if options.report {
        let mut pairs = vec![
            ("cam".to_string(), env!("CARGO_PKG_VERSION").to_string()),
            ("platform".to_string(), format!("{} {}", std::env::consts::OS, std::env::consts::ARCH)),
            ("namespace".to_string(), options.namespace.clone()),
            ("envelope".to_string(), format!("protobuf {VERSION_MAJOR}.{VERSION_MINOR}")),
        ];
        pairs.extend(report.iter().cloned());
        lines.push(String::new());
        lines.push(lang.pick("Rapport", "Report").to_string());
        lines.push(fields(&pairs));
    }
    (lines.join("\n"), checks.iter().any(|check| check.status == Status::Error))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn checks(statuses: &[Status]) -> Vec<Check> {
        let names = [Msg::CheckFolder, Msg::CheckSockets, Msg::CheckLinks, Msg::CheckVersions, Msg::CheckAdmin];
        statuses.iter().zip(names).map(|(status, name)| Check::new(name, *status, "")).collect()
    }

    #[test]
    fn warnings_do_not_fail_the_checks_as_in_ros2_doctor() {
        let all = checks(&[Status::Ok, Status::Warning, Status::Ok, Status::Ok, Status::Ok]);
        assert_eq!(summary(&all, Lang::Fr), "5 vérifications sur 5 passent");
        assert_eq!(summary(&all, Lang::En), "All 5 checks passed");
    }

    #[test]
    fn the_failed_checks_are_named() {
        let one = checks(&[Status::Ok, Status::Ok, Status::Error, Status::Ok, Status::Ok]);
        assert_eq!(summary(&one, Lang::Fr), "1 vérification sur 5 échoue : liens");
        assert_eq!(summary(&one, Lang::En), "1/5 checks failed: links");
        let two = checks(&[Status::Ok, Status::Ok, Status::Error, Status::Ok, Status::Error]);
        assert_eq!(summary(&two, Lang::Fr), "2 vérifications sur 5 échouent : liens, administration");
    }

    #[test]
    fn a_line_gives_the_status_the_check_and_what_was_found() {
        let check = Check::new(Msg::CheckSockets, Status::Warning, "1 processus à l'écoute");
        assert_eq!(line(&check, Lang::Fr), "attention  sockets : 1 processus à l'écoute");
    }
}
