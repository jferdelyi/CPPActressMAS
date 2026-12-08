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

//! The language of the tools: English by default, French when asked. Every text a tool shows exists in both.

/// The language of the messages, the tables, the windows.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum Lang {
    /// French.
    Fr,
    /// English, the default.
    #[default]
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

    /// The noun agreed with a count, singular or plural: in French the singular for 0 and 1, in English for 1 only.
    pub fn agree<'a>(self, count: usize, french: (&'a str, &'a str), english: (&'a str, &'a str)) -> &'a str {
        match self {
            Self::Fr if count <= 1 => french.0,
            Self::Fr => french.1,
            Self::En if count == 1 => english.0,
            Self::En => english.1,
        }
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_tools_speak_english_unless_french_is_asked() {
        assert_eq!(Lang::default(), Lang::En);
    }

    #[test]
    fn a_noun_agrees_with_its_count_in_each_language() {
        let agent = |count, lang: Lang| format!("{count} {}", lang.agree(count, ("agent", "agents"), ("agent", "agents")));
        assert_eq!([agent(0, Lang::Fr), agent(1, Lang::Fr), agent(2, Lang::Fr)], ["0 agent", "1 agent", "2 agents"]);
        assert_eq!([agent(0, Lang::En), agent(1, Lang::En), agent(2, Lang::En)], ["0 agents", "1 agent", "2 agents"]);
    }
}
