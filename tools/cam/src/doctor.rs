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

//! `cam doctor`, on the model of `ros2 doctor`: a line per check (ok, a warning or an error, with what to do), then
//! « 5 vérifications sur 5 passent » or the checks that failed; warnings do not fail. `--report` adds what a request for
//! help needs. The checks and their words are those of `cam_protocol::doctor`, shared with the console.

use crate::cli::Options;
use crate::commands::{QUIET, describe};
use crate::output::fields;
use crate::text::Lang;
use cam_protocol::doctor::{Check, CheckName, Status, checks, examine, report, summary};
use cam_protocol::envelope::{VERSION_MAJOR, VERSION_MINOR};

/// The line of a check.
pub fn line(check: &Check, lang: Lang) -> String {
    format!("{:<9}  {} : {}", check.status.word(lang), check.name.name(lang), check.detail)
}

/// Run the checks; the text to print and true when one failed.
pub fn run(options: &Options) -> (String, bool) {
    match examine(&options.network, &options.namespace, QUIET, options.timeout) {
        Ok(findings) => {
            let said = checks(&findings, options.lang, "--timeout", &|error| describe(error, options));
            finish(&said, &report(&findings), options)
        }
        Err(error) => finish(&[Check::new(CheckName::Folder, Status::Error, describe(&error, options))], &[], options),
    }
}

fn finish(checks: &[Check], report: &[(String, String)], options: &Options) -> (String, bool) {
    let lang = options.lang;
    let mut lines: Vec<String> = checks.iter().map(|check| line(check, lang)).collect();
    lines.push(String::new());
    lines.push(summary(checks, lang));
    if options.report {
        let mut pairs = vec![
            ("cam".to_string(), env!("CARGO_PKG_VERSION").to_string()),
            ("platform".to_string(), format!("{} {}", std::env::consts::OS, std::env::consts::ARCH)),
            ("namespace".to_string(), options.namespace.clone()),
            ("envelope".to_string(), format!("protobuf {VERSION_MAJOR}.{VERSION_MINOR}")),
        ];
        pairs.extend(report.iter().cloned());
        lines.push(String::new());
        lines.push(lang.pick("Rapport", "Report").to_string());
        lines.push(fields(&pairs));
    }
    (lines.join("\n"), checks.iter().any(|check| check.status == Status::Error))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_line_gives_the_status_the_check_and_what_was_found() {
        let check = Check::new(CheckName::Sockets, Status::Warning, "1 processus à l'écoute");
        assert_eq!(line(&check, Lang::Fr), "attention  sockets : 1 processus à l'écoute");
        assert_eq!(line(&Check::new(CheckName::Links, Status::Ok, "1 process linked"), Lang::En), "ok         links : 1 process linked");
    }
}
