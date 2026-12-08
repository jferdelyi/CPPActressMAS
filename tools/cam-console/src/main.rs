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

//! `cam-console`: the window that shows and drives a running multi-agent system. `cam-console [-n <namespace>]
//! [--lang fr|en]`; without them, the namespace and the language of the last launch. Its command line reads as the one of
//! `cam`: a line badly written says what is wrong, in both languages, and ends with the code 2.

#![forbid(unsafe_code)]

use cam_console::model::Lang;
use cam_protocol::network::Network;
use std::process::ExitCode;

/// What the command line asks.
#[derive(Debug, PartialEq, Eq)]
enum Asked {
    /// The window, with what it reads (a namespace, or a URL) and the language given, if any.
    Window { namespace: Option<String>, lang: Option<Lang> },
    /// The help, in a language.
    Help(Lang),
    /// The version.
    Version,
}

/// A command line that cannot be read: what is wrong, in French and in English.
#[derive(Debug, PartialEq, Eq)]
struct UsageError(String, String);

/// Read a command line (without the program name).
fn parse(arguments: &[String]) -> Result<Asked, UsageError> {
    let (mut namespace, mut lang, mut help, mut version, mut url) = (None, None, false, false, None);
    let mut iterator = arguments.iter();
    while let Some(argument) = iterator.next() {
        let mut value = || iterator.next().cloned().ok_or_else(|| UsageError(format!("{argument} attend une valeur"), format!("{argument} needs a value")));
        match argument.as_str() {
            "-n" | "--namespace" => namespace = Some(value()?),
            "--url" => url = Some(value()?),
            "--lang" => {
                lang = Some(match value()?.as_str() {
                    "fr" => Lang::Fr,
                    "en" => Lang::En,
                    other => return Err(UsageError(format!("--lang attend fr ou en, pas « {other} »"), format!("--lang needs fr or en, not \"{other}\""))),
                });
            }
            "-h" | "--help" => help = true,
            "--version" => version = true,
            unknown if unknown.starts_with('-') => return Err(UsageError(format!("option inconnue : {unknown}"), format!("unknown option: {unknown}"))),
            word => return Err(UsageError(format!("argument inattendu : {word}"), format!("unexpected argument: {word}"))),
        }
    }
    if let Some(url) = url {
        // The URL names the network; the namespace comes from -n, otherwise from the URL (as cam reads them)
        let parsed = Network::parse(&url).map_err(|error| UsageError(format!("URL refusée « {url} » : {}", error.message), format!("URL refused \"{url}\": {}", error.message)))?;
        namespace = Some(match (parsed.namespace, namespace) {
            (Some(named), Some(given)) if named != given => {
                return Err(UsageError(format!("l'espace est donné deux fois : -n {given} et l'URL {named}"), format!("the namespace is given twice: -n {given} and the URL {named}")));
            }
            (None, Some(given)) => format!("{url}{}ns={given}", if url.contains('?') { '&' } else { '?' }),
            _ => url,
        });
    }
    Ok(if help {
        Asked::Help(lang.unwrap_or_default())
    } else if version {
        Asked::Version
    } else {
        Asked::Window { namespace, lang }
    })
}

const HELP_FR: &str = "cam-console : la console de CPPActressMAS, une fenêtre qui montre et pilote un système multi-agent en marche

Utilisation : cam-console [options]

Options :
  -n, --namespace <espace>     l'espace lu (défaut : celui du dernier lancement, sinon default)
      --url <url>              le réseau : zenoh://hôte:port/espace, mqtt://hôte:port/espace ou mqtts:// ;
                               sans URL, la boucle locale de la machine
      --lang fr|en             la langue de la fenêtre (défaut : celle du dernier lancement, sinon en)
  -h, --help                   cette aide
      --version                la version de cam-console et du protocole

Une action (pause, reprise, un tour, ajout, retrait, déplacement) demande le rôle action : depuis la machine, par
défaut ; depuis un réseau, grisée tant que l'environnement ne l'ouvre pas. Un message n'est pas une action.
Sans URL, sur cette machine (la boucle locale de la machine) ; le dossier de rendez-vous suit CAM_LOCAL_DIR.
Codes de sortie : 0 fenêtre fermée, 1 échec, 2 commande mal écrite.";

const HELP_EN: &str = "cam-console: the console of CPPActressMAS, a window that shows and drives a running multi-agent system

Usage: cam-console [options]

Options:
  -n, --namespace <namespace>  the namespace read (default: the one of the last launch, otherwise default)
      --url <url>              the network: zenoh://host:port/namespace, mqtt://host:port/namespace or mqtts://;
                               without a URL, the loopback of the machine
      --lang fr|en             the language of the window (default: the one of the last launch, otherwise en)
  -h, --help                   this help
      --version                the version of cam-console and of the protocol

An action (pause, resume, one turn, add, remove, move) needs the role act: from the machine, by default; over a
network, grey until the environment opens it. A message is not an action.
Without a URL, on this machine (the loopback of the machine); the rendezvous folder follows CAM_LOCAL_DIR.
Exit codes: 0 window closed, 1 failure, 2 command badly written.";

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    match parse(&arguments) {
        Err(UsageError(french, english)) => {
            // The language asked, even on a line that cannot be read otherwise
            let lang = if arguments.windows(2).any(|pair| pair[0] == "--lang" && pair[1] == "fr") { Lang::Fr } else { Lang::default() };
            eprintln!("{} {}", lang.pick("cam-console :", "cam-console:"), lang.pick(&french, &english));
            eprintln!("{}", lang.pick("cam-console --help donne les options.", "cam-console --help lists the options."));
            ExitCode::from(2)
        }
        Ok(Asked::Help(lang)) => {
            println!("{}", lang.pick(HELP_FR, HELP_EN));
            ExitCode::SUCCESS
        }
        Ok(Asked::Version) => {
            println!("cam-console {} (cam-admin 1, envelope protobuf {}.{})", env!("CARGO_PKG_VERSION"), cam_protocol::envelope::VERSION_MAJOR, cam_protocol::envelope::VERSION_MINOR);
            ExitCode::SUCCESS
        }
        Ok(Asked::Window { namespace, lang }) => window(namespace, lang),
    }
}

fn window(namespace: Option<String>, lang: Option<Lang>) -> ExitCode {
    use cam_console::app::{ConsoleApp, Settings};
    let options = eframe::NativeOptions {
        viewport: eframe::egui::ViewportBuilder::default().with_title("CAM Console").with_app_id("cam-console").with_inner_size([1440.0, 900.0]).with_min_inner_size([960.0, 540.0]),
        ..eframe::NativeOptions::default()
    };
    let shown = eframe::run_native(
        "cam-console",
        options,
        Box::new(move |cc| {
            let mut settings = Settings::load(cc.storage);
            settings.namespace = namespace.unwrap_or(settings.namespace);
            settings.lang = lang.unwrap_or(settings.lang);
            Ok(Box::new(ConsoleApp::from_settings(cc, settings)))
        }),
    );
    match shown {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("{} {error}", lang.unwrap_or_default().pick("cam-console :", "cam-console:"));
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn read(line: &str) -> Result<Asked, UsageError> {
        parse(&line.split_whitespace().map(String::from).collect::<Vec<_>>())
    }

    #[test]
    fn the_namespace_and_the_language_given_open_the_window() {
        assert_eq!(read(""), Ok(Asked::Window { namespace: None, lang: None }));
        assert_eq!(read("-n site-lyon --lang en"), Ok(Asked::Window { namespace: Some("site-lyon".into()), lang: Some(Lang::En) }));
        assert_eq!(read("--namespace site-lyon"), Ok(Asked::Window { namespace: Some("site-lyon".into()), lang: None }));
        assert_eq!(read("--lang en -h"), Ok(Asked::Help(Lang::En)));
        assert_eq!(read("--version"), Ok(Asked::Version));
    }

    #[test]
    fn a_url_names_the_network_read_with_the_namespace_of_n_or_its_own() {
        assert_eq!(read("--url zenoh://10.0.0.2/site"), Ok(Asked::Window { namespace: Some("zenoh://10.0.0.2/site".into()), lang: None }));
        assert_eq!(read("--url zenoh://10.0.0.2 -n site"), Ok(Asked::Window { namespace: Some("zenoh://10.0.0.2?ns=site".into()), lang: None }));
        assert_eq!(read("--url mqtt://broker?mqtt=5 -n site"), Ok(Asked::Window { namespace: Some("mqtt://broker?mqtt=5&ns=site".into()), lang: None }));
        assert_eq!(read("--url zenoh://h/site -n lyon"), Err(UsageError("l'espace est donné deux fois : -n lyon et l'URL site".into(), "the namespace is given twice: -n lyon and the URL site".into())));
        assert!(read("--url zenoh://?mode=router").is_err());
    }

    #[test]
    fn a_line_badly_written_says_what_is_wrong_in_both_languages() {
        assert_eq!(read("--aide"), Err(UsageError("option inconnue : --aide".into(), "unknown option: --aide".into())));
        assert_eq!(read("site-lyon"), Err(UsageError("argument inattendu : site-lyon".into(), "unexpected argument: site-lyon".into())));
        assert_eq!(read("-n"), Err(UsageError("-n attend une valeur".into(), "-n needs a value".into())));
        assert_eq!(read("--lang de"), Err(UsageError("--lang attend fr ou en, pas « de »".into(), "--lang needs fr or en, not \"de\"".into())));
    }
}
