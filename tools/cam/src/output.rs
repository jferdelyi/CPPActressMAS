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

//! How `cam` lays out what it prints: aligned tables, labelled lines, the words of the protocol in the language asked.

use crate::text::{Lang, Msg};
use serde_json::Value;

/// A table: a header and rows, each column as wide as its widest cell, two spaces between columns, no trailing space.
pub fn table(header: &[&str], rows: &[Vec<String>]) -> String {
    let mut widths: Vec<usize> = header.iter().map(|cell| cell.chars().count()).collect();
    for row in rows {
        for (column, cell) in row.iter().enumerate() {
            if let Some(width) = widths.get_mut(column) {
                *width = (*width).max(cell.chars().count());
            }
        }
    }
    let mut lines = Vec::with_capacity(rows.len() + 1);
    let header_row: Vec<String> = header.iter().map(|cell| (*cell).to_string()).collect();
    for row in std::iter::once(&header_row).chain(rows) {
        let mut line = String::new();
        for (column, cell) in row.iter().enumerate() {
            if column > 0 {
                line.push_str("  ");
            }
            line.push_str(cell);
            if column + 1 < row.len() {
                line.push_str(&" ".repeat(widths[column].saturating_sub(cell.chars().count())));
            }
        }
        lines.push(line);
    }
    lines.join("\n")
}

/// Labelled lines, the values aligned after the longest label.
pub fn fields(pairs: &[(String, String)]) -> String {
    let width = pairs.iter().map(|(label, _)| label.chars().count()).max().unwrap_or(0);
    pairs
        .iter()
        .map(|(label, value)| format!("{label}{} : {value}", " ".repeat(width - label.chars().count())))
        .collect::<Vec<_>>()
        .join("\n")
}

/// A header of a table as a label: « NŒUD » gives « Nœud ».
pub fn label(message: Msg, lang: Lang) -> String {
    let text = message.text(lang);
    let mut characters = text.chars();
    characters.next().map_or_else(String::new, |first| first.to_string() + &characters.as_str().to_lowercase())
}

/// The state of an agent, in the language asked.
pub fn agent_state(state: &str, lang: Lang) -> String {
    match state {
        "alive" => Msg::Alive.text(lang).to_string(),
        "dead" => Msg::Dead.text(lang).to_string(),
        "transit" => Msg::Transit.text(lang).to_string(),
        other => other.to_string(),
    }
}

/// The mode of an environment, in the language asked.
pub fn mode(mode: &str, lang: Lang) -> String {
    match mode {
        "parallel" => Msg::Parallel.text(lang).to_string(),
        "sequential" => Msg::Sequential.text(lang).to_string(),
        "sequential_random" => Msg::SequentialRandom.text(lang).to_string(),
        other => other.to_string(),
    }
}

/// The role of a client in an environment (`read`, `act`), in the language asked.
pub fn role(role: &str, lang: Lang) -> String {
    match role {
        "read" => Msg::RoleRead.text(lang).to_string(),
        "act" => Msg::RoleAct.text(lang).to_string(),
        other => other.to_string(),
    }
}

/// A yes or no of an answer, in the language asked; nothing (an environment that does not say it) as « · ».
pub fn yes_no(value: &Value, lang: Lang) -> String {
    match value.as_bool() {
        Some(true) => Msg::Yes.text(lang).to_string(),
        Some(false) => Msg::No.text(lang).to_string(),
        None => "·".into(),
    }
}

/// A value of an answer as a cell: a text as it is, nothing as « · », anything else as compact JSON.
pub fn cell(value: &Value) -> String {
    match value {
        Value::String(text) => text.clone(),
        Value::Null => "·".into(),
        other => other.to_string(),
    }
}

/// A JSON value on one line when short, otherwise on several lines indented under its label.
pub fn pretty(value: &Value) -> String {
    let compact = value.to_string();
    if compact.chars().count() <= 60 {
        return compact;
    }
    let text = serde_json::to_string_pretty(value).unwrap_or(compact);
    text.replace('\n', "\n  ")
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn a_table_aligns_its_columns_on_the_widest_cell_and_ends_its_lines_without_space() {
        let rows = vec![vec!["sensor-1".to_string(), "Sensor".into(), "vivant".into()], vec!["s2".into(), "·".into(), "mort".into()]];
        assert_eq!(table(&["NOM", "TYPE", "ÉTAT"], &rows), "NOM       TYPE    ÉTAT\nsensor-1  Sensor  vivant\ns2        ·       mort");
    }

    #[test]
    fn labelled_lines_align_their_values() {
        let pairs = vec![("Nom".to_string(), "site".to_string()), ("Frontières de tour".to_string(), "12".to_string())];
        assert_eq!(fields(&pairs), "Nom                : site\nFrontières de tour : 12");
    }

    #[test]
    fn the_words_of_the_protocol_are_translated() {
        assert_eq!(agent_state("alive", Lang::Fr), "vivant");
        assert_eq!(agent_state("transit", Lang::En), "in transit");
        assert_eq!(mode("sequential_random", Lang::Fr), "séquentiel aléatoire");
        assert_eq!(label(Msg::Node, Lang::Fr), "Nœud");
        assert_eq!(label(Msg::State, Lang::Fr), "État");
        assert_eq!(cell(&json!(null)), "·");
        assert_eq!(cell(&json!("Sensor")), "Sensor");
    }

    #[test]
    fn the_role_and_the_pause_are_translated() {
        assert_eq!((role("read", Lang::Fr), role("act", Lang::Fr), role("act", Lang::En)), ("lecture".into(), "action".into(), "act".into()));
        assert_eq!(role("none", Lang::Fr), "none");
        assert_eq!((yes_no(&json!(true), Lang::Fr), yes_no(&json!(false), Lang::En), yes_no(&json!(null), Lang::Fr)), ("oui".into(), "no".into(), "·".into()));
    }

    #[test]
    fn a_short_value_stays_on_one_line_and_a_long_one_is_indented() {
        assert_eq!(pretty(&json!({"celsius": 20.5})), r#"{"celsius":20.5}"#);
        let long = json!({"a": "x".repeat(40), "b": "y".repeat(40)});
        assert!(pretty(&long).contains("\n    \"a\""), "{}", pretty(&long));
    }
}
