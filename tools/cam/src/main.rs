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

//! `cam`: look at and drive a running CPPActressMAS multi-agent system without writing code (docs/ADMIN.md). The
//! commands follow `ros2`: a noun then a verb (`cam env list`, `cam env pause site`), and `cam doctor`.

#![forbid(unsafe_code)]

mod cli;
mod commands;
mod doctor;
mod output;
mod text;

use cli::Command;
use std::process::ExitCode;
use text::Msg;

fn main() -> ExitCode {
    let arguments: Vec<String> = std::env::args().skip(1).collect();
    let environment_url = std::env::var("CAM_URL").ok();
    let options = match cli::parse(&arguments, environment_url.as_deref()) {
        Ok(options) => options,
        Err(error) => {
            let lang = cli::lang_of(&arguments);
            eprintln!("{} {}", lang.pick("cam :", "cam:"), error.text(lang));
            eprintln!("{}", lang.pick("cam --help donne les commandes.", "cam --help lists the commands."));
            return ExitCode::from(2);
        }
    };
    match options.command {
        Command::Help => {
            println!("{}", Msg::Help.text(options.lang));
            ExitCode::SUCCESS
        }
        Command::Version => {
            println!("cam {} (cam-admin 1, envelope protobuf {}.{})", env!("CARGO_PKG_VERSION"), cam_protocol::envelope::VERSION_MAJOR, cam_protocol::envelope::VERSION_MINOR);
            ExitCode::SUCCESS
        }
        _ => run(&options),
    }
}

fn run(options: &cli::Options) -> ExitCode {
    if options.command == Command::Doctor {
        let (text, failed) = doctor::run(options);
        println!("{text}");
        return if failed { ExitCode::FAILURE } else { ExitCode::SUCCESS };
    }
    match commands::run(options) {
        Ok(text) => {
            println!("{text}");
            ExitCode::SUCCESS
        }
        Err(message) => {
            eprintln!("{} {message}", options.lang.pick("cam :", "cam:"));
            ExitCode::FAILURE
        }
    }
}
