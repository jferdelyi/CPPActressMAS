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

//! What `cam doctor` and the console check in a namespace of this machine, on the model of `ros2 doctor`: the facts
//! (`examine`), then the checks said in the language asked (`checks`), each ok, a warning or an error with what to do;
//! warnings do not fail.

use crate::admin::{AdminClient, ClientConfig, EnvironmentInfo};
use crate::envelope::{VERSION_MAJOR, VERSION_MINOR};
use crate::error::{Error, Result};
use crate::lang::Lang;
use crate::machine_bus::{SocketReport, inspect, rendezvous_folder};
use crate::network::Network;
use serde_json::{Value, json};
use std::path::PathBuf;
use std::time::Duration;

/// How an environment answered its administration service.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Administration {
    /// It answered.
    Answers,
    /// Its administration is off (`EnvironmentConfig::m_admin = false`).
    Off,
    /// No answer before the deadline (stuck in a turn, or a deadline too short).
    Silent,
}

/// What was found, in the order of the checks: on the machine, the rendezvous folder and its sockets, on a network,
/// the network joined; then the links, the versions, the administration.
#[derive(Debug, Clone)]
pub struct Findings {
    /// The network examined.
    pub network: Network,
    /// The rendezvous folder of the namespace (the loopback of the machine only).
    pub folder: PathBuf,
    /// True when it exists (a process of the namespace ran on this machine).
    pub folder_exists: bool,
    /// Its socket files, each one tried once before joining.
    pub sockets: Vec<SocketReport>,
    /// Why the namespace could not be joined; the next findings are then empty.
    pub join_error: Option<Error>,
    /// The node ids of the processes that said hello.
    pub linked: Vec<String>,
    /// The node id of the process that checked.
    pub client_node: String,
    /// The environment id it announced.
    pub client_environment: String,
    /// The environments announced.
    pub environments: Vec<EnvironmentInfo>,
    /// The envelopes received that could not be read (another codec, another version).
    pub rejected: usize,
    /// How each environment answered, by name.
    pub administration: Vec<(String, Administration)>,
}

impl Findings {
    /// The sockets a process accepts connections on.
    pub fn alive_sockets(&self) -> usize {
        self.sockets.iter().filter(|socket| socket.alive).count()
    }

    /// The file names of the sockets left by a stopped process.
    pub fn stale_sockets(&self) -> Vec<String> {
        self.sockets
            .iter()
            .filter(|socket| !socket.alive)
            .map(|socket| socket.path.file_name().map_or_else(String::new, |name| name.to_string_lossy().into_owned()))
            .collect()
    }

    /// The environments whose envelope is older than the version of this library.
    pub fn older_environments(&self) -> Vec<String> {
        self.environments.iter().filter(|environment| environment.version.1 < VERSION_MINOR).map(|environment| environment.name.clone()).collect()
    }

    /// The names of the environments that answered as asked.
    pub fn with_administration(&self, wanted: Administration) -> Vec<String> {
        self.administration.iter().filter(|(_, how)| *how == wanted).map(|(name, _)| name.clone()).collect()
    }
}

/// Examine a namespace, on the loopback of the machine or on a network; an error only when the rendezvous folder of the
/// machine cannot even be named. `quiet` and `timeout` bound the discovery and each answer.
pub fn examine(network: &Network, namespace: &str, quiet: Duration, timeout: Duration) -> Result<Findings> {
    let folder = match network {
        Network::Machine { local_dir } => Some(rendezvous_folder(local_dir.as_deref(), namespace)?),
        _ => None,
    };
    let mut findings = Findings {
        network: network.clone(),
        folder_exists: folder.as_ref().is_some_and(|folder| folder.is_dir()),
        sockets: folder.as_deref().map(inspect).unwrap_or_default(),
        folder: folder.unwrap_or_default(),
        join_error: None,
        linked: Vec::new(),
        client_node: String::new(),
        client_environment: String::new(),
        environments: Vec::new(),
        rejected: 0,
        administration: Vec::new(),
    };
    let config = ClientConfig { namespace: namespace.into(), name: "cam-doctor".into(), network: network.clone(), ..ClientConfig::default() };
    let mut client = match AdminClient::join(config) {
        Ok(client) => client,
        Err(error) => {
            findings.join_error = Some(error);
            return Ok(findings);
        }
    };
    client.discover(quiet, timeout);
    findings.linked = client.linked_nodes();
    findings.client_node = client.node_id().to_string();
    findings.client_environment = client.environment_id().to_string();
    findings.environments = client.environments();
    for environment in findings.environments.clone() {
        let how = match client.ask(&environment.id, &json!({"cam-admin": 1, "op": "environment"}), timeout) {
            Ok(answer) if answer.get("error").and_then(Value::as_str) == Some("administration off") => Administration::Off,
            Ok(_) => Administration::Answers,
            Err(_) => Administration::Silent,
        };
        findings.administration.push((environment.name, how));
    }
    findings.rejected = client.rejected();
    client.leave();
    Ok(findings)
}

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

impl Status {
    /// The status in a word.
    pub fn word(self, lang: Lang) -> &'static str {
        match self {
            Self::Ok => "ok",
            Self::Warning => lang.pick("attention", "warning"),
            Self::Error => lang.pick("erreur", "error"),
        }
    }
}

/// What a check looks at.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CheckName {
    /// The network joined (Zenoh, MQTT), in place of the folder and the sockets of the machine.
    Network,
    /// The rendezvous folder.
    Folder,
    /// Its sockets.
    Sockets,
    /// The links to the processes.
    Links,
    /// The versions of the envelope.
    Versions,
    /// The administration of each environment.
    Administration,
}

impl CheckName {
    /// The name of the check.
    pub fn name(self, lang: Lang) -> &'static str {
        match self {
            Self::Network => lang.pick("réseau", "network"),
            Self::Folder => lang.pick("dossier de rendez-vous", "rendezvous folder"),
            Self::Sockets => "sockets",
            Self::Links => lang.pick("liens", "links"),
            Self::Versions => lang.pick("versions d'enveloppe", "envelope versions"),
            Self::Administration => "administration",
        }
    }
}

/// One check and what it found.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Check {
    /// What is checked.
    pub name: CheckName,
    /// How it went.
    pub status: Status,
    /// What was found, and what to do when it is not ok.
    pub detail: String,
}

impl Check {
    /// A check.
    pub fn new(name: CheckName, status: Status, detail: impl Into<String>) -> Self {
        Self { name, status, detail: detail.into() }
    }
}

/// A count and its noun, singular or plural, in the language asked.
fn plural(count: usize, lang: Lang, french: (&str, &str), english: (&str, &str)) -> String {
    format!("{count} {}", lang.agree(count, french, english))
}

/// The checks said in the language asked. `timeout` names how the deadline of an answer is changed (`--timeout` for
/// `cam`); `describe` says an error of the library (a namespace that cannot be joined).
pub fn checks(findings: &Findings, lang: Lang, timeout: &str, describe: &dyn Fn(&Error) -> String) -> Vec<Check> {
    let mut checks = Vec::new();

    // On a network: joined or not, then the processes seen, the versions, the administration
    if let Some(network) = findings.network.describe() {
        if let Some(error) = &findings.join_error {
            checks.push(Check::new(CheckName::Network, Status::Error, format!("{network}{} {}", lang.pick(" :", ":"), describe(error))));
            return checks;
        }
        checks.push(Check::new(CheckName::Network, Status::Ok, lang.pick(&format!("{network} : rejoint"), &format!("{network}: joined"))));
        checks.push(Check::new(CheckName::Links, Status::Ok, plural(findings.linked.len(), lang, ("processus vu", "processus vus"), ("process seen", "processes seen"))));
        versions_and_administration(findings, lang, timeout, &mut checks);
        return checks;
    }

    // 1. The rendezvous folder
    let shown = findings.folder.display().to_string();
    if findings.folder_exists {
        checks.push(Check::new(CheckName::Folder, Status::Ok, shown));
    } else {
        checks.push(Check::new(
            CheckName::Folder,
            Status::Warning,
            lang.pick(&format!("{shown} n'existe pas encore : aucun processus de l'espace n'a tourné ici"), &format!("{shown} does not exist yet: no process of the namespace ran here")),
        ));
    }

    // 2. The sockets, each one tried once before this process joins
    let alive = findings.alive_sockets();
    let stale = findings.stale_sockets();
    let listening = plural(alive, lang, ("processus à l'écoute", "processus à l'écoute"), ("process listening", "processes listening"));
    if stale.is_empty() {
        checks.push(Check::new(CheckName::Sockets, Status::Ok, listening));
    } else {
        checks.push(Check::new(
            CheckName::Sockets,
            Status::Warning,
            lang.pick(
                &format!("{listening} ; laissées par un processus arrêté : {} (retirées à la connexion suivante)", stale.join(", ")),
                &format!("{listening}; left by a stopped process: {} (removed at the next connection)", stale.join(", ")),
            ),
        ));
    }

    // 3. The links: every process listening says hello and announces its environments
    if let Some(error) = &findings.join_error {
        checks.push(Check::new(CheckName::Links, Status::Error, describe(error)));
        return checks;
    }
    let linked = findings.linked.len();
    if linked < alive {
        checks.push(Check::new(
            CheckName::Links,
            Status::Error,
            lang.pick(
                &format!("{linked} liés sur {alive} à l'écoute : un processus accepte la connexion sans dire bonjour (une autre version ?)"),
                &format!("{linked} linked out of {alive} listening: a process accepts the connection without a hello (another version?)"),
            ),
        ));
    } else {
        checks.push(Check::new(CheckName::Links, Status::Ok, plural(linked, lang, ("processus lié", "processus liés"), ("process linked", "processes linked"))));
    }
    versions_and_administration(findings, lang, timeout, &mut checks);
    checks
}

/// The checks of the versions and of the administration, the same on the machine and on a network.
fn versions_and_administration(findings: &Findings, lang: Lang, timeout: &str, checks: &mut Vec<Check>) {
    // 4. The versions of the envelope, and the envelopes this process could not read
    let older = findings.older_environments();
    let ours = format!("{VERSION_MAJOR}.{VERSION_MINOR}");
    if findings.rejected > 0 {
        checks.push(Check::new(
            CheckName::Versions,
            Status::Error,
            lang.pick(
                &format!("{} enveloppe(s) illisible(s) reçue(s) : un pair parle un autre codec ou une autre version (cam lit protobuf {ours})", findings.rejected),
                &format!("{} unreadable envelope(s) received: a peer speaks another codec or version (cam reads protobuf {ours})", findings.rejected),
            ),
        ));
    } else if findings.environments.is_empty() {
        checks.push(Check::new(CheckName::Versions, Status::Warning, lang.pick("aucun environnement annoncé dans l'espace", "no environment announced in the namespace")));
    } else if older.is_empty() {
        checks.push(Check::new(CheckName::Versions, Status::Ok, lang.pick(&format!("toutes en {ours}"), &format!("all in {ours}"))));
    } else {
        checks.push(Check::new(
            CheckName::Versions,
            Status::Warning,
            lang.pick(
                &format!("en version plus ancienne que {ours} : {} (le nom de l'expéditeur manque)", older.join(", ")),
                &format!("older than {ours}: {} (the name of the sender is missing)", older.join(", ")),
            ),
        ));
    }

    // 5. The administration of each environment
    let silent = findings.with_administration(Administration::Silent);
    let off = findings.with_administration(Administration::Off);
    let answering = plural(findings.with_administration(Administration::Answers).len(), lang, ("environnement répond", "environnements répondent"), ("environment answers", "environments answer"));
    if !silent.is_empty() {
        checks.push(Check::new(
            CheckName::Administration,
            Status::Error,
            lang.pick(
                &format!("{answering} ; sans réponse : {} (environnement bloqué dans un tour, ou {timeout} trop court)", silent.join(", ")),
                &format!("{answering}; no answer: {} (an environment stuck in a turn, or a {timeout} too short)", silent.join(", ")),
            ),
        ));
    } else if !off.is_empty() {
        checks.push(Check::new(
            CheckName::Administration,
            Status::Warning,
            lang.pick(&format!("{answering} ; administration coupée : {}", off.join(", ")), &format!("{answering}; administration off: {}", off.join(", "))),
        ));
    } else {
        checks.push(Check::new(CheckName::Administration, Status::Ok, answering));
    }
}

/// The last line: every check passed, or which ones failed.
pub fn summary(checks: &[Check], lang: Lang) -> String {
    let failed: Vec<&str> = checks.iter().filter(|check| check.status == Status::Error).map(|check| check.name.name(lang)).collect();
    let total = checks.len();
    match (failed.len(), lang) {
        (0, Lang::Fr) => format!("{total} vérifications sur {total} passent"),
        (0, Lang::En) => format!("All {total} checks passed"),
        (1, Lang::Fr) => format!("1 vérification sur {total} échoue : {}", failed[0]),
        (count, Lang::Fr) => format!("{count} vérifications sur {total} échouent : {}", failed.join(", ")),
        (count, Lang::En) => format!("{count}/{total} checks failed: {}", failed.join(", ")),
    }
}

/// What a request for help needs, by key: the folder, each socket, the process that checked, each environment, the
/// envelopes not read.
pub fn report(findings: &Findings) -> Vec<(String, String)> {
    let mut report = match findings.network.describe() {
        Some(network) => vec![("network".to_string(), network)],
        None => vec![("folder".to_string(), findings.folder.display().to_string())],
    };
    for socket in &findings.sockets {
        let name = socket.path.file_name().map_or_else(String::new, |name| name.to_string_lossy().into_owned());
        report.push((format!("socket {name}"), format!("{} ({} s)", if socket.alive { "alive" } else { "stale" }, socket.age.as_secs())));
    }
    if findings.join_error.is_some() {
        return report;
    }
    report.push(("client node".into(), findings.client_node.clone()));
    report.push(("client environment".into(), findings.client_environment.clone()));
    for environment in &findings.environments {
        report.push((
            format!("environment {}", environment.name),
            format!("{} node {} agents {} envelope {}.{}", environment.id, environment.node_id, environment.agents, environment.version.0, environment.version.1),
        ));
    }
    report.push(("rejected envelopes".into(), findings.rejected.to_string()));
    report
}

#[cfg(test)]
mod tests {
    use super::*;

    fn statuses(statuses: &[Status]) -> Vec<Check> {
        let names = [CheckName::Folder, CheckName::Sockets, CheckName::Links, CheckName::Versions, CheckName::Administration];
        statuses.iter().zip(names).map(|(status, name)| Check::new(name, *status, "")).collect()
    }

    #[test]
    fn warnings_do_not_fail_the_checks_as_in_ros2_doctor() {
        let all = statuses(&[Status::Ok, Status::Warning, Status::Ok, Status::Ok, Status::Ok]);
        assert_eq!(summary(&all, Lang::Fr), "5 vérifications sur 5 passent");
        assert_eq!(summary(&all, Lang::En), "All 5 checks passed");
    }

    #[test]
    fn the_failed_checks_are_named() {
        let one = statuses(&[Status::Ok, Status::Ok, Status::Error, Status::Ok, Status::Ok]);
        assert_eq!(summary(&one, Lang::Fr), "1 vérification sur 5 échoue : liens");
        assert_eq!(summary(&one, Lang::En), "1/5 checks failed: links");
        let two = statuses(&[Status::Ok, Status::Ok, Status::Error, Status::Ok, Status::Error]);
        assert_eq!(summary(&two, Lang::Fr), "2 vérifications sur 5 échouent : liens, administration");
    }

    #[test]
    fn an_empty_namespace_has_no_folder_no_socket_and_no_environment() {
        let base = crate::machine_bus::short_temp_dir().join(format!("cam-doctor-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&base);
        // The folder of the namespace does not exist before this process joins
        let findings = examine(&Network::Machine { local_dir: Some(base.clone()) }, "nobody", Duration::from_millis(50), Duration::from_millis(200)).unwrap();
        assert!(!findings.folder_exists);
        assert!(findings.sockets.is_empty() && findings.environments.is_empty() && findings.linked.is_empty());
        assert!(findings.join_error.is_none());
        assert!(!findings.client_node.is_empty());
        // No process listening, said with the plural in English and the singular in French
        let sockets = |lang| checks(&findings, lang, "--timeout", &|error| error.message.clone()).into_iter().find(|check| check.name == CheckName::Sockets).unwrap().detail;
        assert_eq!(sockets(Lang::En), "0 processes listening");
        assert_eq!(sockets(Lang::Fr), "0 processus à l'écoute");
        let _ = std::fs::remove_dir_all(&base);
    }
}
