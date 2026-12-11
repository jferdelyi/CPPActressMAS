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

#include <cstdlib>
#include <optional>
#include <string>

namespace cam::test {

	/**
	 * The value of an environment variable. MSVC deprecates std::getenv (C4996): _dupenv_s there, std::getenv elsewhere.
	 * @param p_name Name of the variable
	 * @return Its value, or no value when it is not set
	 **/
	inline std::optional<std::string> environment_variable(const char* p_name) {
#if defined(_MSC_VER)
		char* l_value = nullptr;
		std::size_t l_size = 0;
		if (_dupenv_s(&l_value, &l_size, p_name) != 0 || l_value == nullptr) {
			return std::nullopt;
		}
		std::string l_result(l_value);
		std::free(l_value);
		return l_result;
#else
		const char* l_value = std::getenv(p_name);
		return l_value != nullptr ? std::optional<std::string>(l_value) : std::nullopt;
#endif
	}

}
