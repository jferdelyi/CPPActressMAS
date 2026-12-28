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

//! What `cam` prints, in English (the default) and in French (`--lang fr`): every text has both, a test checks it.

pub use cam_protocol::lang::Lang;
use cam_protocol::lang::fill;

/// The fixed texts of `cam`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Msg {
    Name,
    Id,
    Node,
    Agents,
    Type,
    State,
    Version,
    Namespace,
    Mode,
    Boundaries,
    Observables,
    SavedState,
    Statistics,
    Alive,
    Dead,
    Transit,
    Parallel,
    Sequential,
    SequentialRandom,
    NoEnvironment,
    NoAgent,
    UnknownAgent,
    Paused,
    Role,
    Yes,
    No,
    NoType,
    TypeListHint,
    Help,
}

/// Every fixed text, in French then in English, in the order of `Msg`.
const TEXTS: [(Msg, (&str, &str)); 29] = [
    (Msg::Name, ("NOM", "NAME")),
    (Msg::Id, ("ID", "ID")),
    (Msg::Node, ("NŒUD", "NODE")),
    (Msg::Agents, ("AGENTS", "AGENTS")),
    (Msg::Type, ("TYPE", "TYPE")),
    (Msg::State, ("ÉTAT", "STATE")),
    (Msg::Version, ("VERSION", "VERSION")),
    (Msg::Namespace, ("Espace", "Namespace")),
    (Msg::Mode, ("Mode", "Mode")),
    (Msg::Boundaries, ("Frontières de tour", "Turn boundaries")),
    (Msg::Observables, ("Observables", "Observables")),
    (Msg::SavedState, ("État sauvegardé", "Saved state")),
    (Msg::Statistics, ("Statistiques du transport", "Transport statistics")),
    (Msg::Alive, ("vivant", "alive")),
    (Msg::Dead, ("mort", "dead")),
    (Msg::Transit, ("en transit", "in transit")),
    (Msg::Parallel, ("parallèle", "parallel")),
    (Msg::Sequential, ("séquentiel", "sequential")),
    (Msg::SequentialRandom, ("séquentiel aléatoire", "sequential random")),
    (Msg::NoEnvironment, ("Aucun environnement dans l'espace « {} » sur cette machine.", "No environment in namespace \"{}\" on this machine.")),
    (Msg::NoAgent, ("Aucun agent dans « {} ».", "No agent in \"{}\".")),
    (Msg::UnknownAgent, cam_protocol::action::UNKNOWN_AGENT),
    (Msg::Paused, ("En pause", "Paused")),
    (Msg::Role, ("Rôle", "Role")),
    (Msg::Yes, ("oui", "yes")),
    (Msg::No, ("non", "no")),
    (Msg::NoType, ("Aucun type d'agent accepté par « {} ».", "No agent type accepted by \"{}\".")),
    (Msg::TypeListHint, ("`cam type list {}` les donne.", "`cam type list {}` lists them.")),
    (Msg::Help, (HELP_FR, HELP_EN)),
];

// The place of each text is that of its name: checked when cam is built
const _: () = {
    let mut place = 0;
    while place < TEXTS.len() {
        assert!(TEXTS[place].0 as usize == place, "TEXTS is not in the order of Msg");
        place += 1;
    }
};

impl Msg {
    /// The French and the English text.
    pub fn texts(self) -> (&'static str, &'static str) {
        TEXTS[self as usize].1
    }

    /// The text in a language.
    pub fn text(self, lang: Lang) -> &'static str {
        let (french, english) = self.texts();
        lang.pick(french, english)
    }

    /// The text with its `{}` replaced, in order.
    pub fn format(self, lang: Lang, values: &[&str]) -> String {
        fill(self.text(lang), values)
    }
}

const HELP_FR: &str = "cam : voir et piloter un système multi-agent CPPActressMAS en marche, sans écrire de code

Utilisation : cam [options] <commande>

Commandes :
  env list                     les environnements de l'espace
  env info <env>               un environnement : mode, frontières de tour, pause, rôle, statistiques
  env pause <env>              plus aucun tour ; l'environnement répond toujours
  env resume <env>             les tours reprennent
  env step <env> [n]           n tours (défaut : 1), puis la pause
  env create <env> <nom>       créer l'environnement <nom> par le programme de <env>, s'il en crée (sa fabrique)
  env stop <env>               arrêter un environnement avec ses agents ; cela ne se défait pas
  type list <env>              les types d'agent qu'un environnement accepte
  agent list <env>             les agents d'un environnement
  agent info <env> <agent>     un agent : ses observables, son état sauvegardé
  agent add <env> <type> <nom>
                               ajouter un agent de ce type ; --state <json> : l'état donné à son load_state()
  agent remove <env> <agent>   retirer un agent
  agent move <env> <agent> <destination>
                               envoyer un agent dans un autre environnement
  msg send <env> <agent> <contenu>
                               envoyer un message à un agent, en texte ; --as-json : en JSON
  doctor                       vérifier le dossier, les sockets, les liens, les versions, l'administration

<env> et <destination> : un nom, un id ou le début d'un id ; <agent> : un nom ou un id.
Une action (pause, reprise, tours, création, arrêt, ajout, retrait, déplacement, message) demande le rôle action :
depuis la machine, par défaut ; depuis un réseau, refusée tant que l'environnement ne l'ouvre pas.

Options :
  -n, --namespace <espace>     l'espace (défaut : default, ou celui de l'URL)
      --url <url>              le réseau : zenoh://hôte:port/espace, mqtt://hôte:port/espace ou mqtts:// ;
                               chiffré : ?ca=ca.pem&cert=cert.pem&key=key.pem à la fin
                               (défaut : CAM_URL, sinon la boucle locale de la machine)
  -v, --verbose                plus de colonnes et de détails
      --json                   la réponse brute, en une ligne, pour un script
      --timeout <ms>           le délai de chaque réponse (défaut : 2000)
      --lang fr|en             la langue des messages (défaut : en)
      --report                 avec doctor : un rapport complet à joindre à une demande d'aide
      --state <json>           avec agent add : l'état sauvegardé de l'agent
      --as-json                avec msg send : le contenu est du JSON
      --                       la fin des options : un contenu qui commence par « - » vient après
  -h, --help                   cette aide
      --version                la version de cam et du protocole

Sans URL, sur cette machine (la boucle locale de la machine) ; le dossier de rendez-vous suit CAM_LOCAL_DIR.
Codes de sortie : 0 réussi, 1 échec (environnement ou agent inconnu, action refusée, délai, doctor en erreur),
2 commande mal écrite.";

const HELP_EN: &str = "cam: look at and drive a running CPPActressMAS multi-agent system, without writing code

Usage: cam [options] <command>

Commands:
  env list                     the environments of the namespace
  env info <env>               one environment: mode, turn boundaries, pause, role, statistics
  env pause <env>              no more turns; the environment still answers
  env resume <env>             the turns go on again
  env step <env> [n]           n turns (default: 1), then paused
  env create <env> <name>      create the environment <name> by the program of <env>, if it creates any (its factory)
  env stop <env>               stop an environment with its agents; this cannot be undone
  type list <env>              the agent types an environment accepts
  agent list <env>             the agents of an environment
  agent info <env> <agent>     one agent: its observables, its saved state
  agent add <env> <type> <name>
                               add an agent of that type; --state <json>: the state given to its load_state()
  agent remove <env> <agent>   remove an agent
  agent move <env> <agent> <destination>
                               send an agent to another environment
  msg send <env> <agent> <content>
                               send a message to an agent, as a text; --as-json: as JSON
  doctor                       check the folder, the sockets, the links, the versions, the administration

<env> and <destination>: a name, an id or the start of an id; <agent>: a name or an id.
An action (pause, resume, turns, create, stop, add, remove, move, message) needs the role act: from the machine, by
default; over a network, refused until the environment opens it.

Options:
  -n, --namespace <namespace>  the namespace (default: default, or the one of the URL)
      --url <url>              the network: zenoh://host:port/namespace, mqtt://host:port/namespace or mqtts://;
                               encrypted: ?ca=ca.pem&cert=cert.pem&key=key.pem at the end
                               (default: CAM_URL, otherwise the loopback of the machine)
  -v, --verbose                more columns and details
      --json                   the raw answer, on one line, for a script
      --timeout <ms>           how long each answer is awaited (default: 2000)
      --lang fr|en             the language of the messages (default: en)
      --report                 with doctor: a full report to join to a request for help
      --state <json>           with agent add: the saved state of the agent
      --as-json                with msg send: the content is JSON
      --                       the end of the options: a content that starts with \"-\" comes after
  -h, --help                   this help
      --version                the version of cam and of the protocol

Without a URL, on this machine (the loopback of the machine); the rendezvous folder follows CAM_LOCAL_DIR.
Exit codes: 0 success, 1 failure (unknown environment or agent, action refused, timeout, doctor in error),
2 command badly written.";

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_text_exists_in_french_and_in_english() {
        for (message, _) in TEXTS {
            let (french, english) = message.texts();
            assert!(!french.is_empty() && !english.is_empty(), "{message:?}");
            assert_eq!(french.matches("{}").count(), english.matches("{}").count(), "{message:?}");
        }
    }

    #[test]
    fn each_text_is_the_one_of_its_name() {
        for (message, both) in [
            (Msg::Name, "NOM | NAME"),
            (Msg::Id, "ID | ID"),
            (Msg::Node, "NŒUD | NODE"),
            (Msg::Agents, "AGENTS | AGENTS"),
            (Msg::Type, "TYPE | TYPE"),
            (Msg::State, "ÉTAT | STATE"),
            (Msg::Version, "VERSION | VERSION"),
            (Msg::Namespace, "Espace | Namespace"),
            (Msg::Mode, "Mode | Mode"),
            (Msg::Boundaries, "Frontières de tour | Turn boundaries"),
            (Msg::Observables, "Observables | Observables"),
            (Msg::SavedState, "État sauvegardé | Saved state"),
            (Msg::Statistics, "Statistiques du transport | Transport statistics"),
            (Msg::Alive, "vivant | alive"),
            (Msg::Dead, "mort | dead"),
            (Msg::Transit, "en transit | in transit"),
            (Msg::Parallel, "parallèle | parallel"),
            (Msg::Sequential, "séquentiel | sequential"),
            (Msg::SequentialRandom, "séquentiel aléatoire | sequential random"),
            (Msg::NoEnvironment, "Aucun environnement dans l'espace « {} » sur cette machine. | No environment in namespace \"{}\" on this machine."),
            (Msg::NoAgent, "Aucun agent dans « {} ». | No agent in \"{}\"."),
            (Msg::Paused, "En pause | Paused"),
            (Msg::Role, "Rôle | Role"),
            (Msg::Yes, "oui | yes"),
            (Msg::No, "non | no"),
            (Msg::NoType, "Aucun type d'agent accepté par « {} ». | No agent type accepted by \"{}\"."),
            (Msg::TypeListHint, "`cam type list {}` les donne. | `cam type list {}` lists them."),
            (Msg::UnknownAgent, "Aucun agent « {} » dans « {} ». | No agent \"{}\" in \"{}\"."),
        ] {
            let (french, english) = message.texts();
            assert_eq!(format!("{french} | {english}"), both, "{message:?}");
        }
        assert!(Msg::Help.text(Lang::Fr).starts_with("cam : voir et piloter") && Msg::Help.text(Lang::En).starts_with("cam: look at and drive"));
    }

    #[test]
    fn a_text_is_filled_in_order() {
        assert_eq!(Msg::UnknownAgent.format(Lang::Fr, &["sensor-9", "site"]), "Aucun agent « sensor-9 » dans « site ».");
        assert_eq!(Msg::UnknownAgent.format(Lang::En, &["sensor-9", "site"]), "No agent \"sensor-9\" in \"site\".");
    }

    #[test]
    fn no_text_has_a_dash_that_is_not_a_hyphen() {
        for (message, _) in TEXTS {
            let (french, english) = message.texts();
            assert!(!french.contains(['\u{2013}', '\u{2014}']) && !english.contains(['\u{2013}', '\u{2014}']), "{message:?}");
        }
    }
}
