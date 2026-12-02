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

//! The command line of `cam`: a noun then a verb, as `ros2 node list`; the options may come anywhere.

use crate::text::Lang;
use cam_protocol::network::Network;
use std::time::Duration;

/// What `cam` is asked to do.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Command {
    /// `cam env list`.
    EnvList,
    /// `cam env info <env>`.
    EnvInfo(String),
    /// `cam agent list <env>`.
    AgentList(String),
    /// `cam agent info <env> <agent>`.
    AgentInfo(String, String),
    /// `cam doctor`.
    Doctor,
    /// `cam --help`, or no command.
    Help,
    /// `cam --version`.
    Version,
}

/// The command and its options.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Options {
    /// The command.
    pub command: Command,
    /// The namespace joined.
    pub namespace: String,
    /// The network: the loopback of the machine, or the one of `--url` (or CAM_URL).
    pub network: Network,
    /// More columns and details.
    pub verbose: bool,
    /// The raw answer, on one line.
    pub json: bool,
    /// How long each answer is awaited.
    pub timeout: Duration,
    /// The language of the messages.
    pub lang: Lang,
    /// With doctor: the full report.
    pub report: bool,
}

/// A command line that cannot be read: what is wrong, in both languages.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UsageError {
    /// In French.
    pub french: String,
    /// In English.
    pub english: String,
}

impl UsageError {
    fn new(french: impl Into<String>, english: impl Into<String>) -> Self {
        Self { french: french.into(), english: english.into() }
    }

    /// The message in a language.
    pub fn text(&self, lang: Lang) -> &str {
        lang.pick(&self.french, &self.english)
    }
}

/// The language asked on a command line, even one that cannot be read otherwise (to say what is wrong in it).
pub fn lang_of(arguments: &[String]) -> Lang {
    let position = arguments.iter().position(|argument| argument == "--lang");
    match position.and_then(|position| arguments.get(position + 1)).map(String::as_str) {
        Some("en") => Lang::En,
        _ => Lang::Fr,
    }
}

/// Read a command line (without the program name), with the URL of CAM_URL when it is set: `--url` replaces it; the
/// namespace comes from `-n`, otherwise from the URL, otherwise `default`.
pub fn parse(arguments: &[String], environment_url: Option<&str>) -> Result<Options, UsageError> {
    let mut options = Options {
        command: Command::Help,
        namespace: "default".into(),
        network: Network::default(),
        verbose: false,
        json: false,
        timeout: Duration::from_millis(2000),
        lang: Lang::Fr,
        report: false,
    };
    let mut words = Vec::new();
    let mut help = false;
    let mut version = false;
    let mut given_namespace = false;
    let mut given_url = None;
    let mut iterator = arguments.iter();
    while let Some(argument) = iterator.next() {
        match argument.as_str() {
            "-n" | "--namespace" => {
                options.namespace = value(&mut iterator, argument)?;
                given_namespace = true;
            }
            "--url" => given_url = Some(value(&mut iterator, argument)?),
            "-v" | "--verbose" => options.verbose = true,
            "--json" => options.json = true,
            "--report" => options.report = true,
            "-h" | "--help" => help = true,
            "--version" => version = true,
            "--timeout" => {
                let text = value(&mut iterator, argument)?;
                let milliseconds: u64 = text.parse().ok().filter(|milliseconds| *milliseconds > 0).ok_or_else(|| {
                    UsageError::new(format!("--timeout attend un nombre de millisecondes, pas « {text} »"), format!("--timeout needs a number of milliseconds, not \"{text}\""))
                })?;
                options.timeout = Duration::from_millis(milliseconds);
            }
            "--lang" => {
                options.lang = match value(&mut iterator, argument)?.as_str() {
                    "fr" => Lang::Fr,
                    "en" => Lang::En,
                    other => return Err(UsageError::new(format!("--lang attend fr ou en, pas « {other} »"), format!("--lang needs fr or en, not \"{other}\""))),
                };
            }
            unknown if unknown.starts_with('-') => {
                return Err(UsageError::new(format!("option inconnue : {unknown}"), format!("unknown option: {unknown}")));
            }
            word => words.push(word.to_string()),
        }
    }
    let words: Vec<&str> = words.iter().map(String::as_str).collect();
    options.command = match (help, version, words.as_slice()) {
        (true, _, _) | (false, false, []) => Command::Help,
        (false, true, _) => Command::Version,
        (_, _, ["env", "list"]) => Command::EnvList,
        (_, _, ["env", "info", environment]) => Command::EnvInfo((*environment).to_string()),
        (_, _, ["agent", "list", environment]) => Command::AgentList((*environment).to_string()),
        (_, _, ["agent", "info", environment, agent]) => Command::AgentInfo((*environment).to_string(), (*agent).to_string()),
        (_, _, ["doctor"]) => Command::Doctor,
        (_, _, ["env", "info"] | ["agent", "list"]) => {
            return Err(UsageError::new("il manque l'environnement : un nom, un id ou le début d'un id", "the environment is missing: a name, an id or the start of an id"));
        }
        (_, _, ["agent", "info", ..]) => return Err(UsageError::new("agent info attend l'environnement puis l'agent", "agent info needs the environment then the agent")),
        (_, _, other) => {
            let written = other.join(" ");
            return Err(UsageError::new(format!("commande inconnue : {written} (cam --help les donne)"), format!("unknown command: {written} (cam --help lists them)")));
        }
    };
    if options.report && options.command != Command::Doctor {
        return Err(UsageError::new("--report ne vaut que pour doctor", "--report only goes with doctor"));
    }
    if let Some(url) = given_url.as_deref().or(environment_url.filter(|url| !url.is_empty())) {
        let parsed = Network::parse(url).map_err(|error| UsageError::new(format!("URL refusée « {url} » : {}", error.message), format!("URL refused \"{url}\": {}", error.message)))?;
        options.network = parsed.network;
        match parsed.namespace {
            // On the command line, the namespace is given once: by -n or by the URL
            Some(named) if given_namespace && given_url.is_some() && named != options.namespace => {
                return Err(UsageError::new(
                    format!("l'espace est donné deux fois : -n {} et l'URL {named}", options.namespace),
                    format!("the namespace is given twice: -n {} and the URL {named}", options.namespace),
                ));
            }
            Some(named) if !given_namespace => options.namespace = named,
            _ => {}
        }
    }
    Ok(options)
}

fn value(iterator: &mut std::slice::Iter<'_, String>, option: &str) -> Result<String, UsageError> {
    iterator.next().cloned().ok_or_else(|| UsageError::new(format!("{option} attend une valeur"), format!("{option} needs a value")))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn read(line: &str) -> Result<Options, UsageError> {
        parse(&line.split_whitespace().map(String::from).collect::<Vec<_>>(), None)
    }

    #[test]
    fn a_url_names_the_network_and_the_namespace_and_cam_url_does_by_default() {
        let options = read("--url zenoh://10.0.0.2:7447/site env list").unwrap();
        assert_eq!((options.network.describe().as_deref(), options.namespace.as_str()), (Some("Zenoh · tcp/10.0.0.2:7447"), "site"));
        // -n names the namespace when the URL names none
        assert_eq!(read("--url mqtt://broker -n tournesol env list").unwrap().namespace, "tournesol");
        // CAM_URL is the network by default; -n wins over the namespace it names, --url replaces it
        let line: Vec<String> = ["-n", "lyon", "env", "list"].iter().map(|word| word.to_string()).collect();
        let options = parse(&line, Some("zenoh://10.0.0.2/site")).unwrap();
        assert_eq!((options.network.describe().as_deref(), options.namespace.as_str()), (Some("Zenoh · tcp/10.0.0.2:7447"), "lyon"));
        let line: Vec<String> = ["--url", "mqtt://broker/site", "env", "list"].iter().map(|word| word.to_string()).collect();
        assert_eq!(parse(&line, Some("zenoh://10.0.0.2/lyon")).unwrap().network.describe().as_deref(), Some("MQTT · broker:1883"));
        assert_eq!(read("env list").unwrap().network, Network::default());
    }

    #[test]
    fn a_url_badly_written_or_a_namespace_given_twice_is_refused_in_both_languages() {
        let refused = read("--url zenoh://?mode=router env list").unwrap_err();
        assert_eq!(refused.text(Lang::En), "URL refused \"zenoh://?mode=router\": unknown zenoh mode: router");
        assert_eq!(refused.text(Lang::Fr), "URL refusée « zenoh://?mode=router » : unknown zenoh mode: router");
        assert_eq!(read("--url zenoh://h/site -n lyon env list").unwrap_err().text(Lang::En), "the namespace is given twice: -n lyon and the URL site");
        assert_eq!(read("--url").unwrap_err().text(Lang::En), "--url needs a value");
    }

    #[test]
    fn each_command_is_a_noun_then_a_verb() {
        assert_eq!(read("env list").unwrap().command, Command::EnvList);
        assert_eq!(read("env info site").unwrap().command, Command::EnvInfo("site".into()));
        assert_eq!(read("agent list site").unwrap().command, Command::AgentList("site".into()));
        assert_eq!(read("agent info site sensor-1").unwrap().command, Command::AgentInfo("site".into(), "sensor-1".into()));
        assert_eq!(read("doctor --report").unwrap().command, Command::Doctor);
    }

    #[test]
    fn the_options_may_come_anywhere() {
        let options = read("-n demo agent --json list -v site --timeout 500 --lang en").unwrap();
        assert_eq!(options.command, Command::AgentList("site".into()));
        assert_eq!(options.namespace, "demo");
        assert!(options.json && options.verbose);
        assert_eq!(options.timeout, Duration::from_millis(500));
        assert_eq!(options.lang, Lang::En);
    }

    #[test]
    fn no_command_or_help_gives_the_help_and_version_the_version() {
        assert_eq!(read("").unwrap().command, Command::Help);
        assert_eq!(read("env list --help").unwrap().command, Command::Help);
        assert_eq!(read("--version").unwrap().command, Command::Version);
        assert_eq!(read("").unwrap().namespace, "default");
    }

    #[test]
    fn a_badly_written_command_says_what_is_wrong_in_both_languages() {
        for line in ["env", "env info", "agent info site", "node list", "--bogus", "-n", "--timeout zero", "--lang de", "env list --report"] {
            let error = read(line).unwrap_err();
            assert!(!error.french.is_empty() && !error.english.is_empty(), "{line}");
        }
        assert_eq!(read("--lang de").unwrap_err().text(Lang::Fr), "--lang attend fr ou en, pas « de »");
    }

    #[test]
    fn the_language_is_read_even_from_a_bad_command_line() {
        let arguments: Vec<String> = ["--bogus", "--lang", "en"].map(String::from).to_vec();
        assert_eq!(lang_of(&arguments), Lang::En);
        assert_eq!(lang_of(&[]), Lang::Fr);
    }
}
