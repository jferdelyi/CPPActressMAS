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

//! The command line of a window that reads a running system, the console and the wanderers:
//! `[-n <namespace>] [--url <url>] [--lang fr|en]`, `--help` or `--version`. A line badly written says what is wrong, in
//! both languages.

use crate::model::Lang;
use cam_protocol::network::Network;

/// What the command line asks.
#[derive(Debug, PartialEq, Eq)]
pub enum Asked {
    /// The window, with what it reads (a namespace, or a URL) and the language given, if any.
    Window { namespace: Option<String>, lang: Option<Lang> },
    /// The help, in a language.
    Help(Lang),
    /// The version.
    Version,
}

/// A command line that cannot be read: what is wrong, in French and in English.
#[derive(Debug, PartialEq, Eq)]
pub struct UsageError(pub String, pub String);

/// The options given, as they are written.
#[derive(Default)]
struct Options {
    namespace: Option<String>,
    url: Option<String>,
    lang: Option<Lang>,
    help: bool,
    version: bool,
}

/// Read a command line (without the program name). The namespace by default, if any, completes a URL that names none.
pub fn parse(arguments: &[String], default_namespace: Option<&str>) -> Result<Asked, UsageError> {
    let options = options_of(arguments)?;
    let namespace = match options.url {
        Some(url) => Some(network_read(url, options.namespace, default_namespace)?),
        None => options.namespace,
    };
    Ok(if options.help {
        Asked::Help(options.lang.unwrap_or_default())
    } else if options.version {
        Asked::Version
    } else {
        Asked::Window { namespace, lang: options.lang }
    })
}

fn options_of(arguments: &[String]) -> Result<Options, UsageError> {
    let mut options = Options::default();
    let mut iterator = arguments.iter();
    while let Some(argument) = iterator.next() {
        let mut value = || iterator.next().cloned().ok_or_else(|| UsageError(format!("{argument} attend une valeur"), format!("{argument} needs a value")));
        match argument.as_str() {
            "-n" | "--namespace" => options.namespace = Some(value()?),
            "--url" => options.url = Some(value()?),
            "--lang" => options.lang = Some(lang_of(&value()?)?),
            "-h" | "--help" => options.help = true,
            "--version" => options.version = true,
            unknown if unknown.starts_with('-') => return Err(UsageError(format!("option inconnue : {unknown}"), format!("unknown option: {unknown}"))),
            word => return Err(UsageError(format!("argument inattendu : {word}"), format!("unexpected argument: {word}"))),
        }
    }
    Ok(options)
}

fn lang_of(word: &str) -> Result<Lang, UsageError> {
    match word {
        "fr" => Ok(Lang::Fr),
        "en" => Ok(Lang::En),
        other => Err(UsageError(format!("--lang attend fr ou en, pas « {other} »"), format!("--lang needs fr or en, not \"{other}\""))),
    }
}

/// The URL names the network; the namespace comes from -n, otherwise from the URL (as cam reads them), otherwise from
/// the default.
fn network_read(url: String, given: Option<String>, default_namespace: Option<&str>) -> Result<String, UsageError> {
    let parsed = Network::parse(&url).map_err(|error| UsageError(format!("URL refusée « {url} » : {}", error.message), format!("URL refused \"{url}\": {}", error.message)))?;
    match (parsed.namespace, given) {
        (Some(named), Some(given)) if named != given => Err(UsageError(format!("l'espace est donné deux fois : -n {given} et l'URL {named}"), format!("the namespace is given twice: -n {given} and the URL {named}"))),
        (Some(_), _) => Ok(url),
        (None, given) => Ok(match given.as_deref().or(default_namespace) {
            Some(namespace) => format!("{url}{}ns={namespace}", if url.contains('?') { '&' } else { '?' }),
            None => url,
        }),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn read(line: &str) -> Result<Asked, UsageError> {
        parse(&line.split_whitespace().map(String::from).collect::<Vec<_>>(), None)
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
