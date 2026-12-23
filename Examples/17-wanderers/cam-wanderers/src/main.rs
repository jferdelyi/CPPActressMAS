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

//! `cam-wanderers`: the window of the wanderers, which draws the agents of a running system in their environments and
//! moves them by drag and drop. `cam-wanderers [-n <namespace>] [--url <url>] [--lang fr|en]`; the namespace wanderers
//! of the example Wanderers by default. Its command line reads as the one of the console: a line badly written says
//! what is wrong, in both languages, and ends with the code 2.

#![forbid(unsafe_code)]

use cam_console::app::{Settings, ThemeChoice};
use cam_console::model::Lang;
use cam_protocol::network::Network;
use std::process::ExitCode;

/// What the command line asks.
#[derive(Debug, PartialEq, Eq)]
enum Asked {
    /// The window, with what it reads (a namespace, or a URL) and its language.
    Window { namespace: String, lang: Lang },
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
    let (mut namespace, mut lang, mut help, mut version, mut url) = (None, Lang::default(), false, false, None);
    let mut iterator = arguments.iter();
    while let Some(argument) = iterator.next() {
        let mut value = || iterator.next().cloned().ok_or_else(|| UsageError(format!("{argument} attend une valeur"), format!("{argument} needs a value")));
        match argument.as_str() {
            "-n" | "--namespace" => namespace = Some(value()?),
            "--url" => url = Some(value()?),
            "--lang" => {
                lang = match value()?.as_str() {
                    "fr" => Lang::Fr,
                    "en" => Lang::En,
                    other => return Err(UsageError(format!("--lang attend fr ou en, pas « {other} »"), format!("--lang needs fr or en, not \"{other}\""))),
                };
            }
            "-h" | "--help" => help = true,
            "--version" => version = true,
            unknown if unknown.starts_with('-') => return Err(UsageError(format!("option inconnue : {unknown}"), format!("unknown option: {unknown}"))),
            word => return Err(UsageError(format!("argument inattendu : {word}"), format!("unexpected argument: {word}"))),
        }
    }
    if let Some(url) = url {
        // The URL names the network; the namespace comes from -n, otherwise from the URL, otherwise wanderers
        let parsed = Network::parse(&url).map_err(|error| UsageError(format!("URL refusée « {url} » : {}", error.message), format!("URL refused \"{url}\": {}", error.message)))?;
        namespace = Some(match (parsed.namespace, namespace) {
            (Some(named), Some(given)) if named != given => {
                return Err(UsageError(format!("l'espace est donné deux fois : -n {given} et l'URL {named}"), format!("the namespace is given twice: -n {given} and the URL {named}")));
            }
            (None, given) => format!("{url}{}ns={}", if url.contains('?') { '&' } else { '?' }, given.unwrap_or_else(|| "wanderers".into())),
            _ => url,
        });
    }
    Ok(if help {
        Asked::Help(lang)
    } else if version {
        Asked::Version
    } else {
        Asked::Window { namespace: namespace.unwrap_or_else(|| "wanderers".into()), lang }
    })
}

const HELP_FR: &str = "cam-wanderers : la fenêtre des errants de CPPActressMAS, qui dessine les agents d'un système en marche dans leurs
environnements et les déplace par glisser-déposer

Utilisation : cam-wanderers [options]

Options :
  -n, --namespace <espace>     l'espace lu (défaut : wanderers, celui de l'exemple Wanderers)
      --url <url>              le réseau : zenoh://hôte:port/espace, mqtt://hôte:port/espace ou mqtts:// ;
                               sans URL, la boucle locale de la machine
      --lang fr|en             la langue de la fenêtre (défaut : en)
  -h, --help                   cette aide
      --version                la version de cam-wanderers et du protocole

Un agent glissé vers une autre zone s'y déplace ; au clavier, le panneau de droite fait de même. Une action demande le
rôle action : depuis la machine, par défaut ; depuis un réseau, refusée tant que l'environnement ne l'ouvre pas.
Sans URL, sur cette machine (la boucle locale de la machine) ; le dossier de rendez-vous suit CAM_LOCAL_DIR.
Codes de sortie : 0 fenêtre fermée, 1 échec, 2 commande mal écrite.";

const HELP_EN: &str = "cam-wanderers: the window of the wanderers of CPPActressMAS, which draws the agents of a running system in their environments
and moves them by drag and drop

Usage: cam-wanderers [options]

Options:
  -n, --namespace <namespace>  the namespace read (default: wanderers, the one of the example Wanderers)
      --url <url>              the network: zenoh://host:port/namespace, mqtt://host:port/namespace or mqtts://;
                               without a URL, the loopback of the machine
      --lang fr|en             the language of the window (default: en)
  -h, --help                   this help
      --version                the version of cam-wanderers and of the protocol

An agent dragged to another zone moves there; from the keyboard, the panel on the right does the same. An action needs
the role act: from the machine, by default; over a network, refused until the environment opens it.
Without a URL, on this machine (the loopback of the machine); the rendezvous folder follows CAM_LOCAL_DIR.
Exit codes: 0 window closed, 1 failure, 2 command badly written.";

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    match parse(&arguments) {
        Err(UsageError(french, english)) => {
            // The language asked, even on a line that cannot be read otherwise
            let lang = if arguments.windows(2).any(|pair| pair[0] == "--lang" && pair[1] == "fr") { Lang::Fr } else { Lang::default() };
            eprintln!("{} {}", lang.pick("cam-wanderers :", "cam-wanderers:"), lang.pick(&french, &english));
            eprintln!("{}", lang.pick("cam-wanderers --help donne les options.", "cam-wanderers --help lists the options."));
            ExitCode::from(2)
        }
        Ok(Asked::Help(lang)) => {
            println!("{}", lang.pick(HELP_FR, HELP_EN));
            ExitCode::SUCCESS
        }
        Ok(Asked::Version) => {
            println!("cam-wanderers {} (cam-admin 1, envelope protobuf {}.{})", env!("CARGO_PKG_VERSION"), cam_protocol::envelope::VERSION_MAJOR, cam_protocol::envelope::VERSION_MINOR);
            ExitCode::SUCCESS
        }
        Ok(Asked::Window { namespace, lang }) => window(namespace, lang),
    }
}

fn window(namespace: String, lang: Lang) -> ExitCode {
    use cam_wanderers::app::WanderersApp;
    let options = eframe::NativeOptions {
        viewport: eframe::egui::ViewportBuilder::default().with_title(lang.pick("CAM Errants", "CAM Wanderers")).with_app_id("cam-wanderers").with_inner_size([1440.0, 900.0]).with_min_inner_size([960.0, 540.0]),
        ..eframe::NativeOptions::default()
    };
    let settings = Settings { lang, theme: ThemeChoice::System, namespace };
    let shown = eframe::run_native("cam-wanderers", options, Box::new(move |cc| Ok(Box::new(WanderersApp::from_settings(cc, settings)))));
    match shown {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("{} {error}", lang.pick("cam-wanderers :", "cam-wanderers:"));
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
    fn the_namespace_wanderers_and_english_unless_given() {
        assert_eq!(read(""), Ok(Asked::Window { namespace: "wanderers".into(), lang: Lang::En }));
        assert_eq!(read("-n demo --lang en"), Ok(Asked::Window { namespace: "demo".into(), lang: Lang::En }));
        assert_eq!(read("--lang fr"), Ok(Asked::Window { namespace: "wanderers".into(), lang: Lang::Fr }));
        assert_eq!(read("--lang en -h"), Ok(Asked::Help(Lang::En)));
        assert_eq!(read("--version"), Ok(Asked::Version));
    }

    #[test]
    fn a_url_names_the_network_read_with_the_namespace_of_n_its_own_or_wanderers() {
        assert_eq!(read("--url zenoh://10.0.0.2:7447/demo"), Ok(Asked::Window { namespace: "zenoh://10.0.0.2:7447/demo".into(), lang: Lang::En }));
        assert_eq!(read("--url zenoh://10.0.0.2:7447 -n demo"), Ok(Asked::Window { namespace: "zenoh://10.0.0.2:7447?ns=demo".into(), lang: Lang::En }));
        assert_eq!(read("--url zenoh://10.0.0.2:7447"), Ok(Asked::Window { namespace: "zenoh://10.0.0.2:7447?ns=wanderers".into(), lang: Lang::En }));
        assert_eq!(read("--url zenoh://h/demo -n lyon"), Err(UsageError("l'espace est donné deux fois : -n lyon et l'URL demo".into(), "the namespace is given twice: -n lyon and the URL demo".into())));
    }

    #[test]
    fn a_line_badly_written_says_what_is_wrong_in_both_languages() {
        assert_eq!(read("--aide"), Err(UsageError("option inconnue : --aide".into(), "unknown option: --aide".into())));
        assert_eq!(read("toy"), Err(UsageError("argument inattendu : toy".into(), "unexpected argument: toy".into())));
        assert_eq!(read("-n"), Err(UsageError("-n attend une valeur".into(), "-n needs a value".into())));
        assert_eq!(read("--lang de"), Err(UsageError("--lang attend fr ou en, pas « de »".into(), "--lang needs fr or en, not \"de\"".into())));
    }
}
