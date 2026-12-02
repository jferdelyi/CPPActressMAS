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

//! The identifiers a client makes for itself: a node id and an environment id (UUID version 4), the reply address of a
//! request (15 characters, as an agent id), an epoch. Not cryptographic: they only need to differ between clients.

use std::collections::hash_map::RandomState;
use std::hash::{BuildHasher, Hasher};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

/// The length of an agent id (AGENT_ID_LENGTH of the C++).
pub const AGENT_ID_LENGTH: usize = 15;

const BASE62: &[u8; 62] = b"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
const HEX_DIGITS: &[u8; 16] = b"0123456789abcdef";

/// 64 random bits: the keys of a new RandomState come from the system, mixed with the time and a counter.
pub fn random_u64() -> u64 {
    static COUNTER: AtomicU64 = AtomicU64::new(0);
    let mut hasher = RandomState::new().build_hasher();
    hasher.write_u128(SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |elapsed| elapsed.as_nanos()));
    hasher.write_u64(COUNTER.fetch_add(1, Ordering::Relaxed));
    hasher.finish()
}

/// A UUID of version 4, in its canonical form (generate_uuid of the C++).
pub fn generate_uuid() -> String {
    // Version 4 in the high nibble of the third group, variant 10xx at the top of the fourth (RFC 9562)
    let high = (random_u64() & !0xF000) | 0x4000;
    let low = (random_u64() & !(3 << 62)) | (2 << 62);
    let mut uuid = String::with_capacity(36);
    for index in 0..32 {
        if matches!(index, 8 | 12 | 16 | 20) {
            uuid.push('-');
        }
        let word = if index < 16 { high } else { low };
        uuid.push(char::from(HEX_DIGITS[((word >> (60 - 4 * (index % 16))) & 0xF) as usize]));
    }
    uuid
}

/// An agent id: 15 characters of base 62 (generate_agent_id of the C++).
pub fn generate_agent_id() -> String {
    let mut id = String::with_capacity(AGENT_ID_LENGTH);
    while id.len() < AGENT_ID_LENGTH {
        let mut bits = random_u64();
        for _ in 0..10 {
            // Six bits give 0 to 63: 62 and 63 are dropped so that every character is equally likely
            let value = (bits & 63) as usize;
            bits >>= 6;
            if value < BASE62.len() && id.len() < AGENT_ID_LENGTH {
                id.push(char::from(BASE62[value]));
            }
        }
    }
    id
}

/// An epoch: random, never 0 (random_epoch of the C++ endpoint).
pub fn generate_epoch() -> u32 {
    (random_u64() as u32).max(1)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::envelope::is_valid_identifier;

    #[test]
    fn a_uuid_is_canonical_and_of_version_4() {
        let uuid = generate_uuid();
        assert_eq!(uuid.len(), 36);
        assert_eq!(uuid.as_bytes()[14], b'4');
        assert!(matches!(uuid.as_bytes()[19], b'8' | b'9' | b'a' | b'b'), "{uuid}");
        assert!(is_valid_identifier(&uuid));
    }

    #[test]
    fn two_generated_ids_differ() {
        assert_ne!(generate_uuid(), generate_uuid());
        assert_ne!(generate_agent_id(), generate_agent_id());
    }

    #[test]
    fn an_agent_id_has_fifteen_characters_of_base_62() {
        let id = generate_agent_id();
        assert_eq!(id.len(), AGENT_ID_LENGTH);
        assert!(id.bytes().all(|byte| byte.is_ascii_alphanumeric()), "{id}");
    }
}
