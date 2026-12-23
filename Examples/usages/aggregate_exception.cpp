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

// How to read the exceptions of a parallel turn (AggregateException.h): the passage is quoted by the reference.

#include <doctest/doctest.h>

#include <exception>
#include <stdexcept>
#include <string>
#include <vector>

#include <CPPActressMAS/Environment.h>

namespace {

	class Clumsy final : public cam::Agent {
		public:
			explicit Clumsy(const std::string& p_name) : Agent(p_name) {}

			void default_action() override { throw std::runtime_error(get_name() + " fell"); }
	};

} // namespace

TEST_CASE("every agent that failed in the turn is told") {
	std::vector<std::string> l_reasons;
	//! [exceptions]
	cam::Environment l_environment({.m_turns = 3, .m_mode = cam::EnvironmentMasMode::Parallel});
	l_environment.add<Clumsy>("ada");
	l_environment.add<Clumsy>("bob");
	try {
		l_environment.start();
	} catch (const cam::AggregateException& l_errors) {
		for (const std::exception_ptr& l_error: l_errors.exceptions()) {
			try {
				std::rethrow_exception(l_error);
			} catch (const std::exception& l_reason) { l_reasons.push_back(l_reason.what()); }
		}
	}
	//! [exceptions]
	CHECK(l_reasons.size() == 2);
}
