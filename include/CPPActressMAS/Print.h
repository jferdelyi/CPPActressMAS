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

#pragma once

#include <sstream>
#include <string>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * Write a text on the standard output, one caller at a time (print).
	 * @param p_text The text
	 * @machinery
	 **/
	void write_out(const std::string& p_text);

	/**
	 * Print one line, whole: the agents of a Parallel turn print from several threads, their lines never mix.
	 * @param p_parts What the line says, one part after the other, as std::cout writes them
	 * @snippet 03-broadcast/main.cpp broadcast
	 **/
	template<typename... Parts> void print(const Parts&... p_parts) {
		std::ostringstream l_line;
		(l_line << ... << p_parts) << '\n';
		write_out(l_line.str());
	}

} // namespace cam
