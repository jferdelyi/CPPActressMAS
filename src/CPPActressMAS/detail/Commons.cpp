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

cam::detail::Commons::~Commons() {
	for (const auto& [l_address, l_asker]: m_questions) {
		l_asker->detach();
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
