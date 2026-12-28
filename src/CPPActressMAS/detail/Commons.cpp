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

#include <CPPActressMAS/detail/Commons.h>

#include <mutex>
#include <utility>

cam::detail::Commons::~Commons() {
	for (const auto& [l_address, l_asker]: m_questions) {
		l_asker->detach();
	}
	for (const Node* l_node = m_spaces.load(); l_node;) {
		delete std::exchange(l_node, l_node->m_next);
	}
}

void cam::detail::Commons::set_running(const bool p_is_running) {
	m_is_running.store(p_is_running, std::memory_order_release);
	if (!p_is_running) {
		leave_turn();  // an exception may have left the turn
		set_between(false);
		for (const Node* l_node = m_spaces.load(); l_node; l_node = l_node->m_next) {
			l_node->m_space->end_turn();
			l_node->m_space->begin_turn(false);
		}
		return;
	}
	for (const Node* l_node = m_spaces.load(); l_node; l_node = l_node->m_next) {
		l_node->m_space->begin_run();
	}
}

void cam::detail::Commons::begin_turn(const bool p_is_parallel) {
	m_now.m_begun++;
	for (const Node* l_node = m_spaces.load(); l_node; l_node = l_node->m_next) {
		l_node->m_space->begin_turn(p_is_parallel);
	}
	if (p_is_parallel) {
		m_now.m_turns = Turns::AtOnce;
	} else {
		m_acting.store(std::this_thread::get_id(), std::memory_order_relaxed);
	}
}

void cam::detail::Commons::end_turn() {
	leave_turn();
	for (const Node* l_node = m_spaces.load(); l_node; l_node = l_node->m_next) {
		l_node->m_space->end_turn();
	}
}

void cam::detail::Commons::rest() {
	for (const Node* l_node = m_spaces.load(); l_node; l_node = l_node->m_next) {
		l_node->m_space->rest();
	}
}

void cam::detail::Commons::open(const AgentId& p_address, Asker& p_asker) {
	const std::unique_lock l_lock(m_questions_mutex);
	m_questions.emplace(p_address, &p_asker);
	m_open.store(m_questions.size(), std::memory_order_release);
}

void cam::detail::Commons::close(const AgentId& p_address) {
	const std::unique_lock l_lock(m_questions_mutex);
	m_questions.erase(p_address);
	m_open.store(m_questions.size(), std::memory_order_release);
}

bool cam::detail::Commons::is_question(const AgentId& p_address) const {
	if (!is_asked()) {
		return false;
	}
	const std::shared_lock l_lock(m_questions_mutex);
	return m_questions.contains(p_address);
}

bool cam::detail::Commons::answer(const AgentId& p_address, const std::function<MessagePointer()>& p_reply) {
	// The agent cannot be destroyed meanwhile: it closes its questions first
	const std::shared_lock l_lock(m_questions_mutex);
	const auto l_question = m_questions.find(p_address);
	if (l_question == m_questions.end()) {
		return false;
	}
	l_question->second->hear(p_reply());
	return true;
}
