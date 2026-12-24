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

//! The actions of the administration channel (docs/ADMIN.md) said in French or English: what an action did, and why
//! one was refused, with what to do. Written once, for `cam` and the console.

use crate::lang::{Lang, fill};
use serde_json::Value;

/// What an action aims at, by the names a person sees: the environment, the agent, the type of the agent and the
/// destination of a move.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct Aim<'a> {
    /// The environment asked.
    pub environment: &'a str,
    /// The agent the action is about.
    pub agent: &'a str,
    /// The type of the agent added.
    pub agent_type: &'a str,
    /// The environment an agent moves to, or the environment created.
    pub destination: &'a str,
}

/// No agent of that name in the environment.
pub const UNKNOWN_AGENT: (&str, &str) = ("Aucun agent « {} » dans « {} ».", "No agent \"{}\" in \"{}\".");

const PAUSED: (&str, &str) = ("En pause : {}.", "Paused: {}.");
const RESUMED: (&str, &str) = ("Repris : {}.", "Resumed: {}.");
const STEPPED: (&str, &str) = ("{} : {} {}, puis en pause.", "{}: {} {}, then paused.");
const ADDED: (&str, &str) = ("Ajouté : {} ({}) dans « {} », id {}.", "Added: {} ({}) to \"{}\", id {}.");
const REMOVED: (&str, &str) = ("Retiré : {} de « {} ».", "Removed: {} from \"{}\".");
const MOVING: (&str, &str) = ("En route : {} de « {} » vers « {} ».", "On its way: {} from \"{}\" to \"{}\".");
const SENT: (&str, &str) = ("Envoyé à {} dans « {} ».", "Sent to {} in \"{}\".");
const CREATED: (&str, &str) = ("Créé : « {} ».", "Created: \"{}\".");
const STOPPED: (&str, &str) = ("Arrêté : {}.", "Stopped: {}.");
const ADMIN_OFF: (&str, &str) = ("L'administration est coupée dans « {} ».", "Administration is off in \"{}\".");
const NOT_ALLOWED: (&str, &str) = (
    "« {} » refuse {} : ce client n'a que le rôle {}. Une action se fait depuis la machine, ou sur un réseau que l'environnement ouvre en action (docs/ADMIN.md).",
    "\"{}\" refuses {}: this client only has the role {}. An action is made from the machine, or over a network that the environment opens to act (docs/ADMIN.md).",
);
const UNKNOWN_OPERATION: (&str, &str) = ("« {} » ne connaît pas {} : un environnement d'avant les actions, qui ne fait que lire.", "\"{}\" does not know {}: an environment older than the actions, which can only be read.");
const UNKNOWN_TYPE: (&str, &str) = ("« {} » n'accepte pas le type « {} ».", "\"{}\" does not accept the type \"{}\".");
const CANNOT_TRAVEL: (&str, &str) = ("{} ne peut pas voyager : son type n'est pas enregistré (register_agent_type).", "{} cannot travel: its type is not registered (register_agent_type).");
const UNKNOWN_DESTINATION: (&str, &str) = ("« {} » ne voit pas « {} » en ligne.", "\"{}\" does not see \"{}\" online.");
const ALREADY_THERE: (&str, &str) = ("{} est déjà dans « {} ».", "{} is already in \"{}\".");
const IN_TRANSIT: (&str, &str) = ("{} est déjà en route.", "{} is already on its way.");
const NOT_CONNECTED: (&str, &str) = ("« {} » n'a pas de transport : il ne peut pas envoyer d'agent.", "\"{}\" has no transport: it cannot send an agent away.");
const RESERVED_NAME: (&str, &str) = ("Le nom cam-admin est réservé au service d'administration.", "The name cam-admin is reserved for the administration service.");
const NO_FACTORY: (&str, &str) = ("Le programme de « {} » ne crée pas d'environnement : il ne lui a pas donné de fabrique (set_environment_factory).", "The program of \"{}\" creates no environment: it gave it no factory (set_environment_factory).");
const NAME_ONLINE: (&str, &str) = ("Un environnement « {} » est déjà en ligne.", "An environment \"{}\" is already online.");
const NOT_CREATED: (&str, &str) = ("Le programme de « {} » n'a pas créé « {} » : {}", "The program of \"{}\" did not create \"{}\": {}");
const OLDER_THAN_IT: (&str, &str) = ("« {} » ne connaît pas {} : un environnement d'avant cette action.", "\"{}\" does not know {}: an environment older than this action.");
const OTHER_ERROR: (&str, &str) = ("Erreur de « {} » : {}", "Error from \"{}\": {}");

/// A phrase in a language, its `{}` replaced in order.
fn said(phrase: (&str, &str), lang: Lang, values: &[&str]) -> String {
    fill(lang.pick(phrase.0, phrase.1), values)
}

/// The role of a client in an environment (`read`, `act`), in the language asked; another as it is.
pub fn role(role: &str, lang: Lang) -> String {
    match role {
        "read" => lang.pick("lecture", "read").to_string(),
        "act" => lang.pick("action", "act").to_string(),
        other => other.to_string(),
    }
}

/// What an action did, from its request and the answer of the environment: « En pause : site. »,
/// « site : 3 tours, puis en pause. »; the turns are those the environment says it runs, else those asked.
pub fn done(request: &Value, answer: &Value, aim: &Aim, lang: Lang) -> String {
    let environment = aim.environment;
    match request["op"].as_str().unwrap_or("·") {
        "pause" => said(PAUSED, lang, &[environment]),
        "resume" => said(RESUMED, lang, &[environment]),
        "step" => {
            let turns = answer["turns"].as_u64().or_else(|| request["turns"].as_u64()).unwrap_or(1);
            let noun = lang.agree(usize::try_from(turns).unwrap_or(usize::MAX), ("tour", "tours"), ("turn", "turns"));
            said(STEPPED, lang, &[environment, &turns.to_string(), noun])
        }
        "add" => {
            let id = answer["id"].as_str().map_or_else(|| "·".to_string(), str::to_string);
            said(ADDED, lang, &[aim.agent, aim.agent_type, environment, &id])
        }
        "remove" => said(REMOVED, lang, &[aim.agent, environment]),
        "move" => said(MOVING, lang, &[aim.agent, environment, aim.destination]),
        "create" => said(CREATED, lang, &[aim.destination]),
        "stop" => said(STOPPED, lang, &[environment]),
        other => format!("{other} : {environment}"),
    }
}

/// A message sent to an agent: nothing is awaited, so nothing more is known.
pub fn sent(aim: &Aim, lang: Lang) -> String {
    said(SENT, lang, &[aim.agent, aim.environment])
}

/// What a phrase names of an action.
#[derive(Clone, Copy)]
enum Named {
    Environment,
    Agent,
    Destination,
}

impl Named {
    fn of<'a>(self, aim: &Aim<'a>) -> &'a str {
        match self {
            Self::Environment => aim.environment,
            Self::Agent => aim.agent,
            Self::Destination => aim.destination,
        }
    }
}

/// The errors of docs/ADMIN.md said by one phrase whatever the operation: the error, the phrase, what it names.
const REFUSALS: [(&str, (&str, &str), &[Named]); 9] = [
    ("administration off", ADMIN_OFF, &[Named::Environment]),
    ("unknown agent", UNKNOWN_AGENT, &[Named::Agent, Named::Environment]),
    ("unknown destination", UNKNOWN_DESTINATION, &[Named::Environment, Named::Destination]),
    ("already in this environment", ALREADY_THERE, &[Named::Agent, Named::Environment]),
    ("in transit", IN_TRANSIT, &[Named::Agent]),
    ("not connected", NOT_CONNECTED, &[Named::Environment]),
    ("the name cam-admin is reserved for the administration service", RESERVED_NAME, &[]),
    ("this program creates no environment", NO_FACTORY, &[Named::Environment]),
    ("an environment of this name is online", NAME_ONLINE, &[Named::Destination]),
];

/// Why the environment refused an action, from its answer, with what to do when it is known: the errors of
/// docs/ADMIN.md that an action meets; any other as the channel wrote it.
pub fn refusal(answer: &Value, aim: &Aim, lang: Lang) -> String {
    let error = answer["error"].as_str().unwrap_or("·");
    let operation = answer["op"].as_str().unwrap_or("·");
    let environment = aim.environment;
    if let Some((_, phrase, names)) = REFUSALS.iter().find(|(known, _, _)| *known == error) {
        return said(*phrase, lang, &names.iter().map(|name| name.of(aim)).collect::<Vec<_>>());
    }
    match error {
        "not allowed" => said(NOT_ALLOWED, lang, &[environment, operation, &role(answer["role"].as_str().unwrap_or("·"), lang)]),
        // Moved, the type is that of the agent: it cannot travel; added, it is the type asked
        "unknown agent type" if operation == "move" => said(CANNOT_TRAVEL, lang, &[aim.agent]),
        "unknown agent type" => said(UNKNOWN_TYPE, lang, &[environment, aim.agent_type]),
        // The two actions that came after the others: an environment that acts may still not know them
        other if other.starts_with("unknown operation") => {
            let phrase = if matches!(operation, "create" | "stop") { OLDER_THAN_IT } else { UNKNOWN_OPERATION };
            said(phrase, lang, &[environment, operation])
        }
        other => match other.strip_prefix("the environment could not be created: ") {
            Some(reason) => said(NOT_CREATED, lang, &[environment, aim.destination, reason]),
            None => said(OTHER_ERROR, lang, &[environment, other]),
        },
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::request;
    use serde_json::json;

    const PHRASES: [(&str, &str); 25] = [
        UNKNOWN_AGENT,
        PAUSED,
        RESUMED,
        STEPPED,
        ADDED,
        REMOVED,
        MOVING,
        SENT,
        ADMIN_OFF,
        NOT_ALLOWED,
        UNKNOWN_OPERATION,
        UNKNOWN_TYPE,
        CANNOT_TRAVEL,
        UNKNOWN_DESTINATION,
        ALREADY_THERE,
        IN_TRANSIT,
        NOT_CONNECTED,
        RESERVED_NAME,
        OTHER_ERROR,
        CREATED,
        STOPPED,
        NO_FACTORY,
        NAME_ONLINE,
        NOT_CREATED,
        OLDER_THAN_IT,
    ];

    const AIM: Aim<'static> = Aim { environment: "site", agent: "display-1", agent_type: "Display", destination: "labo" };

    #[test]
    fn every_phrase_has_both_languages_the_same_blanks_and_no_dash() {
        for (french, english) in PHRASES {
            assert!(!french.is_empty() && !english.is_empty(), "{french}");
            assert_eq!(french.matches("{}").count(), english.matches("{}").count(), "{french}");
            assert!(!french.contains(['\u{2013}', '\u{2014}']) && !english.contains(['\u{2013}', '\u{2014}']), "{french}");
        }
    }

    #[test]
    fn what_each_action_did_is_said_in_both_languages() {
        let both = |request: Value, answer: Value| (done(&request, &answer, &AIM, Lang::Fr), done(&request, &answer, &AIM, Lang::En));
        assert_eq!(both(request::pause(), json!({"op": "pause", "paused": true})), ("En pause : site.".into(), "Paused: site.".into()));
        assert_eq!(both(request::resume(), json!({"op": "resume", "paused": false})), ("Repris : site.".into(), "Resumed: site.".into()));
        assert_eq!(both(request::step(3), json!({"op": "step", "turns": 3})), ("site : 3 tours, puis en pause.".into(), "site: 3 turns, then paused.".into()));
        // One turn, singular; the turns asked when the answer does not say them
        assert_eq!(both(request::step(1), json!({"op": "step"})), ("site : 1 tour, puis en pause.".into(), "site: 1 turn, then paused.".into()));
        assert_eq!(
            both(request::add("Display", "display-1", None), json!({"op": "add", "id": "Qx3vKd8LmN2pRtY"})),
            ("Ajouté : display-1 (Display) dans « site », id Qx3vKd8LmN2pRtY.".into(), "Added: display-1 (Display) to \"site\", id Qx3vKd8LmN2pRtY.".into())
        );
        assert_eq!(both(request::remove("x"), json!({"op": "remove"})), ("Retiré : display-1 de « site ».".into(), "Removed: display-1 from \"site\".".into()));
        assert_eq!(both(request::move_agent("x", "y"), json!({"op": "move"})), ("En route : display-1 de « site » vers « labo ».".into(), "On its way: display-1 from \"site\" to \"labo\".".into()));
        assert_eq!((sent(&AIM, Lang::Fr), sent(&AIM, Lang::En)), ("Envoyé à display-1 dans « site ».".into(), "Sent to display-1 in \"site\".".into()));
        // Created, the environment named is the destination of the aim
        assert_eq!(both(request::create("labo"), json!({"op": "create", "name": "labo"})), ("Créé : « labo ».".into(), "Created: \"labo\".".into()));
        assert_eq!(both(request::stop(), json!({"op": "stop"})), ("Arrêté : site.".into(), "Stopped: site.".into()));
    }

    #[test]
    fn each_refusal_says_why_and_what_to_do_in_both_languages() {
        assert_eq!(
            refusal(&json!({"op": "pause", "error": "not allowed", "role": "read"}), &AIM, Lang::Fr),
            "« site » refuse pause : ce client n'a que le rôle lecture. Une action se fait depuis la machine, ou sur un réseau que l'environnement ouvre en action (docs/ADMIN.md)."
        );
        for (error, operation, french, english) in [
            ("unknown operation pause", "pause", "« site » ne connaît pas pause : un environnement d'avant les actions, qui ne fait que lire.", "\"site\" does not know pause: an environment older than the actions, which can only be read."),
            ("unknown agent type", "add", "« site » n'accepte pas le type « Display ».", "\"site\" does not accept the type \"Display\"."),
            ("unknown agent type", "move", "display-1 ne peut pas voyager : son type n'est pas enregistré (register_agent_type).", "display-1 cannot travel: its type is not registered (register_agent_type)."),
            ("unknown agent", "remove", "Aucun agent « display-1 » dans « site ».", "No agent \"display-1\" in \"site\"."),
            ("unknown destination", "move", "« site » ne voit pas « labo » en ligne.", "\"site\" does not see \"labo\" online."),
            ("already in this environment", "move", "display-1 est déjà dans « site ».", "display-1 is already in \"site\"."),
            ("in transit", "move", "display-1 est déjà en route.", "display-1 is already on its way."),
            ("not connected", "move", "« site » n'a pas de transport : il ne peut pas envoyer d'agent.", "\"site\" has no transport: it cannot send an agent away."),
            ("the name cam-admin is reserved for the administration service", "add", "Le nom cam-admin est réservé au service d'administration.", "The name cam-admin is reserved for the administration service."),
            ("administration off", "pause", "L'administration est coupée dans « site ».", "Administration is off in \"site\"."),
            ("load_state failed: bad", "add", "Erreur de « site » : load_state failed: bad", "Error from \"site\": load_state failed: bad"),
            (
                "this program creates no environment",
                "create",
                "Le programme de « site » ne crée pas d'environnement : il ne lui a pas donné de fabrique (set_environment_factory).",
                "The program of \"site\" creates no environment: it gave it no factory (set_environment_factory).",
            ),
            ("an environment of this name is online", "create", "Un environnement « labo » est déjà en ligne.", "An environment \"labo\" is already online."),
            ("the environment could not be created: no room", "create", "Le programme de « site » n'a pas créé « labo » : no room", "The program of \"site\" did not create \"labo\": no room"),
            ("unknown operation stop", "stop", "« site » ne connaît pas stop : un environnement d'avant cette action.", "\"site\" does not know stop: an environment older than this action."),
        ] {
            let answer = json!({"cam-admin": 1, "op": operation, "error": error});
            assert_eq!((refusal(&answer, &AIM, Lang::Fr), refusal(&answer, &AIM, Lang::En)), (french.to_string(), english.to_string()), "{error}");
        }
    }

    #[test]
    fn a_role_is_said_in_the_language_asked() {
        assert_eq!((role("read", Lang::Fr), role("act", Lang::Fr), role("read", Lang::En), role("act", Lang::En)), ("lecture".into(), "action".into(), "read".into(), "act".into()));
        assert_eq!(role("none", Lang::Fr), "none");
    }
}
