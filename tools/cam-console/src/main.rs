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

use cam_console::command_line::{Asked, UsageError, parse};
use cam_console::model::Lang;
use std::process::ExitCode;

const HELP_FR: &str = "cam-console : la console de CPPActressMAS, une fenêtre qui montre et pilote un système multi-agent en marche

Utilisation : cam-console [options]

Options :
  -n, --namespace <espace>     l'espace lu (défaut : celui du dernier lancement, sinon default)
      --url <url>              le réseau : zenoh://hôte:port/espace, mqtt://hôte:port/espace ou mqtts:// ;
                               chiffré : ?ca=ca.pem&cert=cert.pem&key=key.pem à la fin ;
                               sans URL, la boucle locale de la machine
      --lang fr|en             la langue de la fenêtre (défaut : celle du dernier lancement, sinon en)
  -h, --help                   cette aide
      --version                la version de cam-console et du protocole

Une action (pause, reprise, un tour, ajout, retrait, déplacement, message) demande le rôle action : depuis la machine, par
défaut ; depuis un réseau, grisée tant que l'environnement ne l'ouvre pas.
Sans URL, sur cette machine (la boucle locale de la machine) ; le dossier de rendez-vous suit CAM_LOCAL_DIR.
Codes de sortie : 0 fenêtre fermée, 1 échec, 2 commande mal écrite.";

const HELP_EN: &str = "cam-console: the console of CPPActressMAS, a window that shows and drives a running multi-agent system

Usage: cam-console [options]

Options:
  -n, --namespace <namespace>  the namespace read (default: the one of the last launch, otherwise default)
      --url <url>              the network: zenoh://host:port/namespace, mqtt://host:port/namespace or mqtts://;
                               encrypted: ?ca=ca.pem&cert=cert.pem&key=key.pem at the end;
                               without a URL, the loopback of the machine
      --lang fr|en             the language of the window (default: the one of the last launch, otherwise en)
  -h, --help                   this help
      --version                the version of cam-console and of the protocol

An action (pause, resume, one turn, add, remove, move, message) needs the role act: from the machine, by default; over a
network, grey until the environment opens it.
Without a URL, on this machine (the loopback of the machine); the rendezvous folder follows CAM_LOCAL_DIR.
Exit codes: 0 window closed, 1 failure, 2 command badly written.";

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    match parse(&arguments, None) {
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
    let options =
        eframe::NativeOptions { viewport: eframe::egui::ViewportBuilder::default().with_title("CAM Console").with_app_id("cam-console").with_inner_size([1440.0, 900.0]).with_min_inner_size([960.0, 540.0]), ..eframe::NativeOptions::default() };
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
