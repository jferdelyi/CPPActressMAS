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

//! The console of CPPActressMAS, read only: what it shows, computed from the readings of the administration channel
//! without a window (the theme, the view model, the reader thread), and the window that draws it (egui).

#![forbid(unsafe_code)]

#[cfg(unix)]
pub mod app;
pub mod icons;
pub mod model;
#[cfg(unix)]
pub mod reader;
pub mod style;
pub mod theme;
