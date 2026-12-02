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

//! `cam-console`: the window that shows a running multi-agent system, read only. `cam-console [-n <namespace>]
//! [--lang fr|en]`; without them, the namespace and the language of the last launch. Its command line reads as the one of
//! `cam`: a line badly written says what is wrong, in both languages, and ends with the code 2.

#![forbid(unsafe_code)]

use cam_console::model::Lang;
use std::process::ExitCode;

/// What the command line asks.
#[derive(Debug, PartialEq, Eq)]
enum Asked {
    /// The window, with the namespace and the language given, if any.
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
    let (mut namespace, mut lang, mut help, mut version) = (None, None, false, false);
    let mut iterator = arguments.iter();
    while let Some(argument) = iterator.next() {
        let mut value = || iterator.next().cloned().ok_or_else(|| UsageError(format!("{argument} attend une valeur"), format!("{argument} needs a value")));
        match argument.as_str() {
            "-n" | "--namespace" => namespace = Some(value()?),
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
    Ok(if help {
        Asked::Help(lang.unwrap_or_default())
    } else if version {
        Asked::Version
    } else {
        Asked::Window { namespace, lang }
    })
}

const HELP_FR: &str = "cam-console : la console de CPPActressMAS, une fenêtre qui montre un système multi-agent en marche, en lecture seule

Utilisation : cam-console [options]

Options :
  -n, --namespace <espace>     l'espace lu (défaut : celui du dernier lancement, sinon default)
      --lang fr|en             la langue de la fenêtre (défaut : celle du dernier lancement, sinon fr)
  -h, --help                   cette aide
      --version                la version de cam-console et du protocole

Sur cette machine seulement (la boucle locale de la machine) ; le dossier de rendez-vous suit CAM_LOCAL_DIR.
Codes de sortie : 0 fenêtre fermée, 1 échec, 2 commande mal écrite.";

const HELP_EN: &str = "cam-console: the console of CPPActressMAS, a window that shows a running multi-agent system, read only

Usage: cam-console [options]

Options:
  -n, --namespace <namespace>  the namespace read (default: the one of the last launch, otherwise default)
      --lang fr|en             the language of the window (default: the one of the last launch, otherwise fr)
  -h, --help                   this help
      --version                the version of cam-console and of the protocol

On this machine only (the loopback of the machine); the rendezvous folder follows CAM_LOCAL_DIR.
Exit codes: 0 window closed, 1 failure, 2 command badly written.";

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    match parse(&arguments) {
        Err(UsageError(french, english)) => {
            // The language asked, even on a line that cannot be read otherwise
            let lang = if arguments.windows(2).any(|pair| pair[0] == "--lang" && pair[1] == "en") { Lang::En } else { Lang::Fr };
            eprintln!("cam-console : {}", lang.pick(&french, &english));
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

#[cfg(unix)]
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
            Ok(Box::new(ConsoleApp::on_machine(cc, settings)))
        }),
    );
    match shown {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("cam-console : {error}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(not(unix))]
fn window(_namespace: Option<String>, _lang: Option<Lang>) -> ExitCode {
    eprintln!("cam-console : la boucle locale de la machine n'est pas encore prise en charge sous Windows (the loopback of the machine is not supported under Windows yet)");
    ExitCode::FAILURE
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
    fn a_line_badly_written_says_what_is_wrong_in_both_languages() {
        assert_eq!(read("--aide"), Err(UsageError("option inconnue : --aide".into(), "unknown option: --aide".into())));
        assert_eq!(read("site-lyon"), Err(UsageError("argument inattendu : site-lyon".into(), "unexpected argument: site-lyon".into())));
        assert_eq!(read("-n"), Err(UsageError("-n attend une valeur".into(), "-n needs a value".into())));
        assert_eq!(read("--lang de"), Err(UsageError("--lang attend fr ou en, pas « de »".into(), "--lang needs fr or en, not \"de\"".into())));
    }
}
