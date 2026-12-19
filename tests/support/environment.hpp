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
#include <utility>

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

	/**
	 * Sets an environment variable for the time of a scope, then gives it back its value (or unsets it).
	 **/
	class ScopedVariable {
	public:
		/**
		 * Sets the variable.
		 * @param p_name Name of the variable
		 * @param p_value Its value for the time of the scope
		 **/
		ScopedVariable(std::string p_name, const std::string& p_value) : m_name(std::move(p_name)) {
			if (auto l_old = environment_variable(m_name.c_str())) {
				m_old = std::move(*l_old);
			}
			set(p_value);
		}

		/**
		 * Gives the variable back its value, or unsets it.
		 **/
		~ScopedVariable() { set(m_old.value_or("")); }

		ScopedVariable(const ScopedVariable&) = delete;
		ScopedVariable& operator=(const ScopedVariable&) = delete;

	private:
		void set(const std::string& p_value) const {
#if defined(_WIN32)
			_putenv_s(m_name.c_str(), p_value.c_str());
#else
			if (p_value.empty()) {
				unsetenv(m_name.c_str());
			} else {
				setenv(m_name.c_str(), p_value.c_str(), 1);
			}
#endif
		}

		std::string m_name;
		std::optional<std::string> m_old;
	};

}
