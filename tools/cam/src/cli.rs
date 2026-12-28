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
use cam_protocol::request::MessageContent;
use serde_json::Value;
use std::time::Duration;

/// The largest number of turns of `cam env step`, the one the channel accepts.
const MAX_TURNS: u32 = 2_147_483_647;

/// What `cam` is asked to do.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Command {
    /// `cam env list`.
    EnvList,
    /// `cam env info <env>`.
    EnvInfo(String),
    /// `cam env pause <env>`.
    EnvPause(String),
    /// `cam env resume <env>`.
    EnvResume(String),
    /// `cam env step <env> [n]`: the environment, the number of turns.
    EnvStep(String, u32),
    /// `cam env create <env> <name>`: the environment that asks its program, the name of the new one.
    EnvCreate(String, String),
    /// `cam env stop <env>`.
    EnvStop(String),
    /// `cam type list <env>`.
    TypeList(String),
    /// `cam agent list <env>`.
    AgentList(String),
    /// `cam agent info <env> <agent>`.
    AgentInfo(String, String),
    /// `cam agent add <env> <type> <name> [--state <json>]`: the environment, the type, the name, the saved state.
    AgentAdd(String, String, String, Option<Value>),
    /// `cam agent remove <env> <agent>`.
    AgentRemove(String, String),
    /// `cam agent move <env> <agent> <destination>`: the environment, the agent, the environment it goes to.
    AgentMove(String, String, String),
    /// `cam msg send <env> <agent> <content> [--as-json]`.
    MsgSend(String, String, MessageContent),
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
        Some("fr") => Lang::Fr,
        _ => Lang::default(),
    }
}

/// Read a command line (without the program name), with the URL of CAM_URL when it is set: `--url` replaces it; the
/// namespace comes from `-n`, otherwise from the URL, otherwise `default`.
pub fn parse(arguments: &[String], environment_url: Option<&str>) -> Result<Options, UsageError> {
    let line = read_line(arguments)?;
    let words: Vec<&str> = line.words.iter().map(String::as_str).collect();
    let command = if line.help || (words.is_empty() && !line.version) {
        Command::Help
    } else if line.version {
        Command::Version
    } else {
        command_of(&words, &line)?
    };
    let mut options = Options { command, ..line.options };
    if options.report && options.command != Command::Doctor {
        return Err(UsageError::new("--report ne vaut que pour doctor", "--report only goes with doctor"));
    }
    if line.state.is_some() && !matches!(options.command, Command::AgentAdd(..)) {
        return Err(UsageError::new("--state ne vaut que pour agent add", "--state only goes with agent add"));
    }
    if line.as_json && !matches!(options.command, Command::MsgSend(..)) {
        return Err(UsageError::new("--as-json ne vaut que pour msg send", "--as-json only goes with msg send"));
    }
    if let Some(url) = line.url.as_deref().or(environment_url.filter(|url| !url.is_empty())) {
        join_url(&mut options, url, line.namespace_given, line.url.is_some())?;
    }
    Ok(options)
}

/// A command line once its options are read: the words left, in their order, and what only some commands take.
struct Line {
    options: Options,
    words: Vec<String>,
    help: bool,
    version: bool,
    namespace_given: bool,
    url: Option<String>,
    state: Option<String>,
    as_json: bool,
}

/// The options of a command line, wherever they are, and its words.
fn read_line(arguments: &[String]) -> Result<Line, UsageError> {
    let options = Options { command: Command::Help, namespace: "default".into(), network: Network::default(), verbose: false, json: false, timeout: Duration::from_millis(2000), lang: Lang::default(), report: false };
    let mut line = Line { options, words: Vec::new(), help: false, version: false, namespace_given: false, url: None, state: None, as_json: false };
    let mut iterator = arguments.iter();
    while let Some(argument) = iterator.next() {
        match argument.as_str() {
            // The end of the options: what follows are words, a content that starts with a dash among them
            "--" => {
                line.words.extend(iterator.by_ref().cloned());
                break;
            }
            "-n" | "--namespace" | "--url" | "--state" | "--timeout" | "--lang" => {
                let given = iterator.next().cloned().ok_or_else(|| UsageError::new(format!("{argument} attend une valeur"), format!("{argument} needs a value")))?;
                read_value(&mut line, argument, given)?;
            }
            "--as-json" => line.as_json = true,
            "-v" | "--verbose" => line.options.verbose = true,
            "--json" => line.options.json = true,
            "--report" => line.options.report = true,
            "-h" | "--help" => line.help = true,
            "--version" => line.version = true,
            unknown if unknown.starts_with('-') => {
                return Err(UsageError::new(format!("option inconnue : {unknown}"), format!("unknown option: {unknown}")));
            }
            word => line.words.push(word.to_string()),
        }
    }
    Ok(line)
}

/// An option that takes a value, and the value given.
fn read_value(line: &mut Line, option: &str, value: String) -> Result<(), UsageError> {
    match option {
        "--url" => line.url = Some(value),
        "--state" => line.state = Some(value),
        "--timeout" => line.options.timeout = timeout_of(&value)?,
        "--lang" => {
            line.options.lang = match value.as_str() {
                "fr" => Lang::Fr,
                "en" => Lang::En,
                other => return Err(UsageError::new(format!("--lang attend fr ou en, pas « {other} »"), format!("--lang needs fr or en, not \"{other}\""))),
            };
        }
        _ => {
            line.options.namespace = value;
            line.namespace_given = true;
        }
    }
    Ok(())
}

/// How long `--timeout` waits: a number of milliseconds, not 0.
fn timeout_of(text: &str) -> Result<Duration, UsageError> {
    let milliseconds: u64 =
        text.parse().ok().filter(|milliseconds| *milliseconds > 0).ok_or_else(|| UsageError::new(format!("--timeout attend un nombre de millisecondes, pas « {text} »"), format!("--timeout needs a number of milliseconds, not \"{text}\"")))?;
    Ok(Duration::from_millis(milliseconds))
}

/// The command that the words name: a noun, then a verb.
fn command_of(words: &[&str], line: &Line) -> Result<Command, UsageError> {
    match words {
        ["env", ..] => env_command(words),
        ["agent", ..] => agent_command(words, line.state.as_deref()),
        ["type", "list", environment] => Ok(Command::TypeList((*environment).to_string())),
        ["type", "list"] => Err(environment_missing()),
        ["type", "list", ..] => Err(one_environment_only("type", "list")),
        ["msg", "send", environment, agent, content] => Ok(Command::MsgSend((*environment).to_string(), (*agent).to_string(), content_of(content, line.as_json)?)),
        ["msg", "send", ..] => Err(UsageError::new("msg send attend l'environnement, l'agent puis le contenu, entre guillemets s'il a des espaces", "msg send needs the environment, the agent then the content, in quotes when it has spaces")),
        ["doctor"] => Ok(Command::Doctor),
        _ => Err(unknown_command(words)),
    }
}

/// `env`, then its verb.
fn env_command(words: &[&str]) -> Result<Command, UsageError> {
    match words {
        ["env", "list"] => Ok(Command::EnvList),
        ["env", "info", environment] => Ok(Command::EnvInfo((*environment).to_string())),
        ["env", "pause", environment] => Ok(Command::EnvPause((*environment).to_string())),
        ["env", "resume", environment] => Ok(Command::EnvResume((*environment).to_string())),
        ["env", "stop", environment] => Ok(Command::EnvStop((*environment).to_string())),
        ["env", "step", environment] => Ok(Command::EnvStep((*environment).to_string(), 1)),
        ["env", "step", environment, turns] => Ok(Command::EnvStep((*environment).to_string(), turns_of(turns)?)),
        ["env", "create", environment, name] => Ok(Command::EnvCreate((*environment).to_string(), (*name).to_string())),
        ["env", "info" | "pause" | "resume" | "step" | "stop"] => Err(environment_missing()),
        ["env", verb @ ("info" | "pause" | "resume" | "stop"), ..] => Err(one_environment_only("env", verb)),
        ["env", "step", ..] => Err(UsageError::new("env step attend l'environnement, puis le nombre de tours s'il en faut plus d'un", "env step needs the environment, then the number of turns when more than one")),
        ["env", "create", ..] => Err(UsageError::new("env create attend l'environnement qui le demande à son programme, puis le nom du nouveau", "env create needs the environment that asks its program, then the name of the new one")),
        _ => Err(unknown_command(words)),
    }
}

/// `agent`, then its verb; `state` is the one of `--state`, for `agent add`.
fn agent_command(words: &[&str], state: Option<&str>) -> Result<Command, UsageError> {
    match words {
        ["agent", "list", environment] => Ok(Command::AgentList((*environment).to_string())),
        ["agent", "info", environment, agent] => Ok(Command::AgentInfo((*environment).to_string(), (*agent).to_string())),
        ["agent", "add", environment, agent_type, name] => Ok(Command::AgentAdd((*environment).to_string(), (*agent_type).to_string(), (*name).to_string(), saved_state_of(state)?)),
        ["agent", "remove", environment, agent] => Ok(Command::AgentRemove((*environment).to_string(), (*agent).to_string())),
        ["agent", "move", environment, agent, destination] => Ok(Command::AgentMove((*environment).to_string(), (*agent).to_string(), (*destination).to_string())),
        ["agent", "list"] => Err(environment_missing()),
        ["agent", "info", ..] => Err(UsageError::new("agent info attend l'environnement puis l'agent", "agent info needs the environment then the agent")),
        ["agent", "add", ..] => Err(UsageError::new("agent add attend l'environnement, le type puis le nom", "agent add needs the environment, the type then the name")),
        ["agent", "remove", ..] => Err(UsageError::new("agent remove attend l'environnement puis l'agent", "agent remove needs the environment then the agent")),
        ["agent", "move", ..] => Err(UsageError::new("agent move attend l'environnement, l'agent puis l'environnement de destination", "agent move needs the environment, the agent then the environment it goes to")),
        _ => Err(unknown_command(words)),
    }
}

fn environment_missing() -> UsageError {
    UsageError::new("il manque l'environnement : un nom, un id ou le début d'un id", "the environment is missing: a name, an id or the start of an id")
}

fn one_environment_only(noun: &str, verb: &str) -> UsageError {
    UsageError::new(format!("{noun} {verb} attend un seul environnement"), format!("{noun} {verb} needs one environment only"))
}

fn unknown_command(words: &[&str]) -> UsageError {
    let written = words.join(" ");
    UsageError::new(format!("commande inconnue : {written} (cam --help les donne)"), format!("unknown command: {written} (cam --help lists them)"))
}

/// The network of a URL, and its namespace unless `-n` gave one.
fn join_url(options: &mut Options, url: &str, namespace_given: bool, on_the_line: bool) -> Result<(), UsageError> {
    let parsed = Network::parse(url).map_err(|error| UsageError::new(format!("URL refusée « {url} » : {}", error.message), format!("URL refused \"{url}\": {}", error.message)))?;
    options.network = parsed.network;
    match parsed.namespace {
        // On the command line, the namespace is given once: by -n or by the URL
        Some(named) if namespace_given && on_the_line && named != options.namespace => {
            return Err(UsageError::new(format!("l'espace est donné deux fois : -n {} et l'URL {named}", options.namespace), format!("the namespace is given twice: -n {} and the URL {named}", options.namespace)));
        }
        Some(named) if !namespace_given => options.namespace = named,
        _ => {}
    }
    Ok(())
}

/// The number of turns of `env step`: a whole number from 1 to the bound of the channel.
fn turns_of(text: &str) -> Result<u32, UsageError> {
    text.parse::<u32>()
        .ok()
        .filter(|turns| (1..=MAX_TURNS).contains(turns))
        .ok_or_else(|| UsageError::new(format!("env step attend un nombre de tours de 1 à {MAX_TURNS}, pas « {text} »"), format!("env step needs a number of turns from 1 to {MAX_TURNS}, not \"{text}\"")))
}

/// The saved state of `--state`, read as JSON before anything is sent.
fn saved_state_of(state: Option<&str>) -> Result<Option<Value>, UsageError> {
    state.map(|text| serde_json::from_str(text).map_err(|error| UsageError::new(format!("--state attend du JSON : {error}"), format!("--state needs JSON: {error}")))).transpose()
}

/// The content of `msg send`: a text, or JSON read before anything is sent with `--as-json`.
fn content_of(content: &str, as_json: bool) -> Result<MessageContent, UsageError> {
    if !as_json {
        return Ok(MessageContent::Text(content.to_string()));
    }
    serde_json::from_str(content).map(MessageContent::Json).map_err(|error| UsageError::new(format!("--as-json : le contenu n'est pas du JSON : {error}"), format!("--as-json: the content is not JSON: {error}")))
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
    fn each_action_is_a_noun_then_a_verb() {
        assert_eq!(read("env pause site").unwrap().command, Command::EnvPause("site".into()));
        assert_eq!(read("env resume site").unwrap().command, Command::EnvResume("site".into()));
        assert_eq!(read("env step site").unwrap().command, Command::EnvStep("site".into(), 1));
        assert_eq!(read("env step site 3").unwrap().command, Command::EnvStep("site".into(), 3));
        assert_eq!(read("env step site 2147483647").unwrap().command, Command::EnvStep("site".into(), 2_147_483_647));
        assert_eq!(read("env create site essai").unwrap().command, Command::EnvCreate("site".into(), "essai".into()));
        assert_eq!(read("env stop essai").unwrap().command, Command::EnvStop("essai".into()));
        assert_eq!(read("type list site").unwrap().command, Command::TypeList("site".into()));
        assert_eq!(read("agent add site Sensor sensor-4").unwrap().command, Command::AgentAdd("site".into(), "Sensor".into(), "sensor-4".into(), None));
        assert_eq!(read(r#"agent add site Sensor sensor-4 --state {"celsius":19.0}"#).unwrap().command, Command::AgentAdd("site".into(), "Sensor".into(), "sensor-4".into(), Some(serde_json::json!({"celsius": 19.0}))));
        assert_eq!(read("agent remove site sensor-2").unwrap().command, Command::AgentRemove("site".into(), "sensor-2".into()));
        assert_eq!(read("agent move site sensor-2 labo").unwrap().command, Command::AgentMove("site".into(), "sensor-2".into(), "labo".into()));
    }

    #[test]
    fn a_message_is_a_text_or_with_as_json_a_json_value() {
        assert_eq!(read("msg send site sensor-1 bonjour").unwrap().command, Command::MsgSend("site".into(), "sensor-1".into(), MessageContent::Text("bonjour".into())));
        assert_eq!(read(r#"msg send site sensor-1 {"n":1}"#).unwrap().command, Command::MsgSend("site".into(), "sensor-1".into(), MessageContent::Text(r#"{"n":1}"#.into())));
        assert_eq!(read(r#"--as-json msg send site sensor-1 {"n":1}"#).unwrap().command, Command::MsgSend("site".into(), "sensor-1".into(), MessageContent::Json(serde_json::json!({"n": 1}))));
        // After --, a word that starts with a dash is a word, and the options read before it still count
        let line: Vec<String> = ["--lang", "en", "msg", "send", "site", "sensor-1", "--", "-5 degrees"].map(String::from).to_vec();
        let options = parse(&line, None).unwrap();
        assert_eq!((options.command, options.lang), (Command::MsgSend("site".into(), "sensor-1".into(), MessageContent::Text("-5 degrees".into())), Lang::En));
        assert_eq!(read("msg send site sensor-1 -5").unwrap_err().text(Lang::En), "unknown option: -5");
    }

    #[test]
    fn an_action_badly_written_is_refused_before_anything_is_sent() {
        for line in [
            "env pause",
            "env pause site labo",
            "env step",
            "env step site 0",
            "env step site 2147483648",
            "env step site trois",
            "env step site 3 4",
            "env create",
            "env create site",
            "env create site essai autre",
            "env stop",
            "env stop site labo",
            "type list",
            "type list site labo",
            "agent list",
            "agent dance site",
            "agent add site Sensor",
            "agent add site Sensor s --state {bad",
            "agent add site Sensor s --state",
            "agent remove site",
            "agent move site sensor-2",
            "msg send site sensor-1",
            "msg send site sensor-1 bonjour à tous",
            "--as-json msg send site sensor-1 {bad",
            "env list --state {}",
            "agent list site --as-json",
        ] {
            let error = read(line).unwrap_err();
            assert!(!error.french.is_empty() && !error.english.is_empty(), "{line}");
        }
        assert_eq!(read("env step site 0").unwrap_err().text(Lang::Fr), "env step attend un nombre de tours de 1 à 2147483647, pas « 0 »");
        assert_eq!(read("env pause site labo").unwrap_err().text(Lang::En), "env pause needs one environment only");
        assert_eq!(read("type list site labo").unwrap_err().text(Lang::En), "type list needs one environment only");
        assert_eq!(read("agent list").unwrap_err(), read("env info").unwrap_err());
        assert_eq!(read("agent dance site").unwrap_err().text(Lang::En), "unknown command: agent dance site (cam --help lists them)");
        assert_eq!(read("env stop site labo").unwrap_err().text(Lang::Fr), "env stop attend un seul environnement");
        assert_eq!(read("env create site").unwrap_err().text(Lang::Fr), "env create attend l'environnement qui le demande à son programme, puis le nom du nouveau");
        assert_eq!(read("env create site essai autre").unwrap_err().text(Lang::En), "env create needs the environment that asks its program, then the name of the new one");
        assert!(read("agent add site Sensor s --state {bad").unwrap_err().text(Lang::Fr).starts_with("--state attend du JSON : "));
        assert!(read("--as-json msg send site s {bad").unwrap_err().text(Lang::En).starts_with("--as-json: the content is not JSON: "));
        assert_eq!(read("env list --state {}").unwrap_err().text(Lang::Fr), "--state ne vaut que pour agent add");
        assert_eq!(read("agent list site --as-json").unwrap_err().text(Lang::En), "--as-json only goes with msg send");
        assert_eq!(read("msg send site sensor-1 bonjour à tous").unwrap_err().text(Lang::Fr), "msg send attend l'environnement, l'agent puis le contenu, entre guillemets s'il a des espaces");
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
        assert_eq!(lang_of(&[]), Lang::En);
        let arguments: Vec<String> = ["--bogus", "--lang", "fr"].map(String::from).to_vec();
        assert_eq!(lang_of(&arguments), Lang::Fr);
    }

    #[test]
    fn the_commands_are_said_in_english_unless_french_is_asked() {
        assert_eq!(read("env list").unwrap().lang, Lang::En);
        assert_eq!(read("--lang fr env list").unwrap().lang, Lang::Fr);
    }
}
