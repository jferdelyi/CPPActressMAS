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

//! What `cam` prints, in French (the default) and in English (`--lang en`): every text has both, a test checks it.

/// The language of the messages, the tables and the help.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Lang {
    /// French, the default.
    #[default]
    Fr,
    /// English.
    En,
}

impl Lang {
    /// The text in this language.
    pub fn pick<'a>(self, french: &'a str, english: &'a str) -> &'a str {
        match self {
            Self::Fr => french,
            Self::En => english,
        }
    }
}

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
    Ok,
    Warning,
    Error,
    AdminOff,
    UnknownAgent,
    CheckFolder,
    CheckSockets,
    CheckLinks,
    CheckVersions,
    CheckAdmin,
    Help,
}

impl Msg {
    /// Every text, for the test of the two languages.
    #[cfg(test)]
    pub const ALL: [Self; 32] = [
        Self::Name,
        Self::Id,
        Self::Node,
        Self::Agents,
        Self::Type,
        Self::State,
        Self::Version,
        Self::Namespace,
        Self::Mode,
        Self::Boundaries,
        Self::Observables,
        Self::SavedState,
        Self::Statistics,
        Self::Alive,
        Self::Dead,
        Self::Transit,
        Self::Parallel,
        Self::Sequential,
        Self::SequentialRandom,
        Self::NoEnvironment,
        Self::NoAgent,
        Self::Ok,
        Self::Warning,
        Self::Error,
        Self::AdminOff,
        Self::UnknownAgent,
        Self::CheckFolder,
        Self::CheckSockets,
        Self::CheckLinks,
        Self::CheckVersions,
        Self::CheckAdmin,
        Self::Help,
    ];

    /// The French and the English text.
    pub fn texts(self) -> (&'static str, &'static str) {
        match self {
            Self::Name => ("NOM", "NAME"),
            Self::Id => ("ID", "ID"),
            Self::Node => ("NŒUD", "NODE"),
            Self::Agents => ("AGENTS", "AGENTS"),
            Self::Type => ("TYPE", "TYPE"),
            Self::State => ("ÉTAT", "STATE"),
            Self::Version => ("VERSION", "VERSION"),
            Self::Namespace => ("Espace", "Namespace"),
            Self::Mode => ("Mode", "Mode"),
            Self::Boundaries => ("Frontières de tour", "Turn boundaries"),
            Self::Observables => ("Observables", "Observables"),
            Self::SavedState => ("État sauvegardé", "Saved state"),
            Self::Statistics => ("Statistiques du transport", "Transport statistics"),
            Self::Alive => ("vivant", "alive"),
            Self::Dead => ("mort", "dead"),
            Self::Transit => ("en transit", "in transit"),
            Self::Parallel => ("parallèle", "parallel"),
            Self::Sequential => ("séquentiel", "sequential"),
            Self::SequentialRandom => ("séquentiel aléatoire", "sequential random"),
            Self::NoEnvironment => ("Aucun environnement dans l'espace « {} » sur cette machine.", "No environment in namespace \"{}\" on this machine."),
            Self::NoAgent => ("Aucun agent dans « {} ».", "No agent in \"{}\"."),
            Self::Ok => ("ok", "ok"),
            Self::Warning => ("attention", "warning"),
            Self::Error => ("erreur", "error"),
            Self::AdminOff => ("L'administration est coupée dans « {} ».", "Administration is off in \"{}\"."),
            Self::UnknownAgent => ("Aucun agent « {} » dans « {} ».", "No agent \"{}\" in \"{}\"."),
            Self::CheckFolder => ("dossier de rendez-vous", "rendezvous folder"),
            Self::CheckSockets => ("sockets", "sockets"),
            Self::CheckLinks => ("liens", "links"),
            Self::CheckVersions => ("versions d'enveloppe", "envelope versions"),
            Self::CheckAdmin => ("administration", "administration"),
            Self::Help => (HELP_FR, HELP_EN),
        }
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

/// A text with its `{}` replaced by the values, in order.
pub fn fill(text: &str, values: &[&str]) -> String {
    let mut result = String::with_capacity(text.len());
    let mut values = values.iter();
    let mut rest = text;
    while let Some(position) = rest.find("{}") {
        result.push_str(&rest[..position]);
        result.push_str(values.next().copied().unwrap_or("{}"));
        rest = &rest[position + 2..];
    }
    result.push_str(rest);
    result
}

const HELP_FR: &str = "cam : voir un système multi-agent CPPActressMAS en marche, sans écrire de code

Utilisation : cam [options] <commande>

Commandes :
  env list                     les environnements de l'espace
  env info <env>               un environnement : mode, frontières de tour, statistiques
  agent list <env>             les agents d'un environnement
  agent info <env> <agent>     un agent : ses observables, son état sauvegardé
  doctor                       vérifier le dossier, les sockets, les liens, les versions, l'administration

<env> : un nom, un id ou le début d'un id ; <agent> : un nom ou un id.

Options :
  -n, --namespace <espace>     l'espace (défaut : default)
  -v, --verbose                plus de colonnes et de détails
      --json                   la réponse brute, en une ligne, pour un script
      --timeout <ms>           le délai de chaque réponse (défaut : 2000)
      --lang fr|en             la langue des messages (défaut : fr)
      --report                 avec doctor : un rapport complet à joindre à une demande d'aide
  -h, --help                   cette aide
      --version                la version de cam et du protocole

Sur cette machine seulement (la boucle locale de la machine) ; le dossier de rendez-vous suit CAM_LOCAL_DIR.
Codes de sortie : 0 réussi, 1 échec (environnement ou agent inconnu, délai, doctor en erreur), 2 commande mal écrite.";

const HELP_EN: &str = "cam: look at a running CPPActressMAS multi-agent system, without writing code

Usage: cam [options] <command>

Commands:
  env list                     the environments of the namespace
  env info <env>               one environment: mode, turn boundaries, statistics
  agent list <env>             the agents of an environment
  agent info <env> <agent>     one agent: its observables, its saved state
  doctor                       check the folder, the sockets, the links, the versions, the administration

<env>: a name, an id or the start of an id; <agent>: a name or an id.

Options:
  -n, --namespace <namespace>  the namespace (default: default)
  -v, --verbose                more columns and details
      --json                   the raw answer, on one line, for a script
      --timeout <ms>           how long each answer is awaited (default: 2000)
      --lang fr|en             the language of the messages (default: fr)
      --report                 with doctor: a full report to join to a request for help
  -h, --help                   this help
      --version                the version of cam and of the protocol

On this machine only (the loopback of the machine); the rendezvous folder follows CAM_LOCAL_DIR.
Exit codes: 0 success, 1 failure (unknown environment or agent, timeout, doctor in error), 2 command badly written.";

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_text_exists_in_french_and_in_english() {
        for message in Msg::ALL {
            let (french, english) = message.texts();
            assert!(!french.is_empty() && !english.is_empty(), "{message:?}");
            assert_eq!(french.matches("{}").count(), english.matches("{}").count(), "{message:?}");
        }
    }

    #[test]
    fn a_text_is_filled_in_order() {
        assert_eq!(Msg::UnknownAgent.format(Lang::Fr, &["sensor-9", "site"]), "Aucun agent « sensor-9 » dans « site ».");
        assert_eq!(Msg::UnknownAgent.format(Lang::En, &["sensor-9", "site"]), "No agent \"sensor-9\" in \"site\".");
    }

    #[test]
    fn no_text_has_a_dash_that_is_not_a_hyphen() {
        for message in Msg::ALL {
            let (french, english) = message.texts();
            assert!(!french.contains(['\u{2013}', '\u{2014}']) && !english.contains(['\u{2013}', '\u{2014}']), "{message:?}");
        }
    }
}
