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

#include <CPPActressMAS/Run.h>

#include <exception>
#include <iostream>
#include <thread>
#include <utility>

struct cam::Run::State {
	/**
	 * Asks the simulation to end.
	 **/
	std::function<void()> m_stop;

	/**
	 * Called once it has ended after m_stop.
	 **/
	std::function<void()> m_stopped;

	/**
	 * What ended the simulation, read once the thread is joined.
	 **/
	std::exception_ptr m_error;

	/**
	 * The thread of the simulation.
	 **/
	std::thread m_thread;
};

cam::Run::Run(std::function<void()> p_simulation, std::function<void()> p_stop, std::function<void()> p_stopped) :
		m_state(std::make_unique<State>()) {
	m_state->m_stop = std::move(p_stop);
	m_state->m_stopped = std::move(p_stopped);
	m_state->m_thread = std::thread([l_error = &m_state->m_error, l_simulation = std::move(p_simulation)] {
		try {
			l_simulation();
		} catch (...) { *l_error = std::current_exception(); }
	});
}

cam::Run::Run(Run&& p_other) noexcept = default;

cam::Run& cam::Run::operator=(Run&& p_other) noexcept {
	if (this != &p_other) {
		end();
		m_state = std::move(p_other.m_state);
	}
	return *this;
}

cam::Run::~Run() {
	end();
}

void cam::Run::end() {
	if (!m_state) {
		return;
	}
	if (m_state->m_thread.joinable()) {
		m_state->m_stop();
		m_state->m_thread.join();
		m_state->m_stopped();
	}
	if (!m_state->m_error) {
		return;
	}
	try {
		std::rethrow_exception(std::exchange(m_state->m_error, nullptr));
	} catch (const std::exception& l_error) {
		std::cerr << "a simulation in the background ended by an exception: " << l_error.what() << std::endl;
	} catch (...) { std::cerr << "a simulation in the background ended by an exception" << std::endl; }
}

void cam::Run::wait() {
	if (!m_state) {
		return;
	}
	if (m_state->m_thread.joinable()) {
		m_state->m_thread.join();
	}
	if (m_state->m_error) {
		std::rethrow_exception(std::exchange(m_state->m_error, nullptr));
	}
}
