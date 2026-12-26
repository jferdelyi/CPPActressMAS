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

#include <CPPActressMAS/Agent.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

#include <CPPActressMAS/detail/RecyclingAllocator.hpp>
#include <CPPActressMAS/util/Identifier.h>

// The questions and the delays of an agent; its own turns read and write them, nobody else
struct cam::Agent::Waits final : detail::Asker {
	explicit Waits(Agent& p_agent) : m_agent(p_agent) {}
	void hear(MessagePointer&& p_reply) override {
		if (!m_agent.is_dead()) {
			m_agent.receive(std::move(p_reply));
		}
	}
	void detach() override { m_agent.m_commons = nullptr; }

	struct Question {
		AgentId m_address;       // where the replies go
		std::size_t m_expected;  // how many agents received it
		std::uint64_t m_deadline;
		Replies m_replies;
		std::function<void(const Replies&)> m_then;
	};
	struct Delay {
		std::uint64_t m_turn;
		std::function<void()> m_then;
	};
	Agent& m_agent;
	std::vector<Question> m_questions;
	std::vector<Delay> m_delays;
};

cam::Agent::Agent(std::string p_name) :
		m_environment(nullptr),
		m_host(nullptr),
		m_is_setup(false),
		m_state(0),
		m_in_transit(false) {
	m_messages.m_between.m_name = std::move(p_name);
	m_messages.m_between.m_id = AgentId::generate();
}

cam::Agent::~Agent() {
	forget_waits();
	withdraw();
	for (const detail::ShownView* l_shown = m_shown.load(); l_shown;) {
		delete std::exchange(l_shown, l_shown->m_next);
	}
}

std::uint8_t cam::Agent::mark_dead() {
	// The state first, then the views; an agent that begins to show does the opposite (show): one of the two sees the other
	const std::uint8_t l_old = m_state.fetch_or(DEAD);
	const bool l_is_alone = m_commons && m_commons->is_acting_alone();
	bool l_has_left = l_is_alone;
	for (auto* l_shown = m_shown.load(); l_shown; l_shown = l_shown->m_next) {
		l_shown->set_stopped(true);
		l_has_left = l_is_alone && l_shown->leave_at_once() && l_has_left;
	}
	if (m_commons && !l_has_left) {
		m_commons->set_stopped(true);
	}
	return l_old;
}

void cam::Agent::forget_shown(const detail::ShownView& p_first) {
	auto* l_shown = m_shown.load(std::memory_order_relaxed);
	if (l_shown == &p_first) {
		m_shown.store(nullptr, std::memory_order_relaxed);
		return;
	}
	while (l_shown->m_next != &p_first) {
		l_shown = l_shown->m_next;
	}
	l_shown->m_next = nullptr;
}

void cam::Agent::enrol() {
	m_is_enrolled = true;
	for (auto* l_shown = m_shown.load(std::memory_order_relaxed); l_shown; l_shown = l_shown->m_next) {
		l_shown->enrol(*m_commons);
	}
}

void cam::Agent::withdraw() {
	m_is_enrolled = false;
	for (auto* l_shown = m_shown.load(std::memory_order_relaxed); l_shown; l_shown = l_shown->m_next) {
		l_shown->withdraw();
	}
}

json cam::Agent::shown() const {
	json l_fields = json::object();
	// The last type first: a field that several views give is that of the first one
	for (const auto* l_shown = m_shown.load(std::memory_order_acquire); l_shown; l_shown = l_shown->m_next) {
		l_shown->describe(l_fields);
	}
	return l_fields;
}

void cam::Agent::run_turn(const bool p_run_setup_separately) {
	if (is_dead() || is_in_transit()) {
		return;
	}
	run_phases(p_run_setup_separately);
}

void cam::Agent::run_parallel_turn(const bool p_run_setup_separately) {
	if (is_in_transit()) {
		return;
	}
	run_phases(p_run_setup_separately);
}

void cam::Agent::run_phases(const bool p_run_setup_separately) {
	// Once its turn has begun the agent runs every phase, even if it stops on the way, as the C#
	if (p_run_setup_separately) {
		if (!is_setup()) {
			internal_setup();
		} else {
			internal_action();
		}

	} else {
		// The setup shares the first turn of the agent: once, then the action, at every turn
		if (!is_setup()) {
			internal_setup();
		}
		internal_action();
	}
}

void cam::Agent::internal_setup() {
	setup();
	m_is_setup = true;
}

void cam::Agent::internal_action() {
	if (m_waits) [[unlikely]] {
		internal_action_waiting();
		return;
	}
	if (m_messages.is_empty()) {
		default_action();
	} else {
		internal_action_messages();
	}
}

void cam::Agent::internal_action_messages() {
	for (MessagePointer l_message; m_messages.dequeue(l_message);) {
		action(l_message);
	}
}

void cam::Agent::internal_action_waiting() {
	bool l_is_idle = true;
	for (MessagePointer l_message; m_messages.dequeue(l_message);) {
		if (l_message->get_receiver() == get_id()) {
			l_is_idle = false;
			action(l_message);
			continue;
		}
		// A reply; one that comes after the end of its question is dropped
		const auto l_question =
			std::find_if(m_waits->m_questions.begin(), m_waits->m_questions.end(),
						 [&](const auto& p_question) { return p_question.m_address == l_message->get_receiver(); });
		if (l_question != m_waits->m_questions.end()) {
			l_question->m_replies.push_back(l_message);
		}
	}
	// Taken out first: what follows may ask and wait again
	const std::uint64_t l_turn = m_commons->turn();
	std::vector<Waits::Question> l_answered;
	std::erase_if(m_waits->m_questions, [&](auto& p_question) {
		if (p_question.m_replies.size() < p_question.m_expected && l_turn < p_question.m_deadline) {
			return false;
		}
		m_commons->close(p_question.m_address);
		l_answered.push_back(std::move(p_question));
		return true;
	});
	std::vector<Waits::Delay> l_due;
	std::erase_if(m_waits->m_delays, [&](auto& p_delay) {
		if (l_turn < p_delay.m_turn) {
			return false;
		}
		l_due.push_back(std::move(p_delay));
		return true;
	});
	for (const auto& l_question: l_answered) {
		if (is_dead()) {
			return;
		}
		l_question.m_then(l_question.m_replies);
	}
	for (const auto& l_delay: l_due) {
		if (is_dead()) {
			return;
		}
		l_delay.m_then();
	}
	if (l_is_idle && l_answered.empty() && l_due.empty()) {
		default_action();
	}
}

void cam::Agent::forget_waits() {
	if (m_waits && m_commons) {
		for (const auto& l_question: m_waits->m_questions) {
			m_commons->close(l_question.m_address);
		}
	}
	m_waits.reset();
}

cam::Agent::Waits& cam::Agent::waits(const int p_turns) {
	(void) commons();
	if (p_turns < 1) {
		throw std::invalid_argument("an agent waits one turn at least, not " + std::to_string(p_turns));
	}
	if (!m_waits) {
		m_waits = std::make_unique<Waits>(*this);
	}
	return *m_waits;
}

int cam::Agent::turn() const {
	return static_cast<int>(commons().turn());
}

void cam::Agent::after(const int p_turns, std::function<void()> p_then) {
	waits(p_turns).m_delays.push_back({m_commons->turn() + static_cast<std::uint64_t>(p_turns), std::move(p_then)});
}

void cam::Agent::ask_content(const std::vector<AgentId>& p_receiver_ids, const MessageContent& p_content,
							 const int p_turns, std::function<void(const Replies&)> p_then) {
	Waits& l_waits = waits(p_turns);
	const AgentId l_address = AgentId::generate();
	// Opened before the send: a reply may come before this returns
	m_commons->open(l_address, l_waits);
	std::size_t l_expected = 0;
	for (const AgentId& l_receiver_id: p_receiver_ids) {
		if (host()->send_content(l_address, get_name(), l_receiver_id, MessageContent(p_content), {})) {
			l_expected++;
		}
	}
	l_waits.m_questions.push_back(
		{l_address, l_expected, m_commons->turn() + static_cast<std::uint64_t>(p_turns), {}, std::move(p_then)});
}

void cam::Agent::set_environment(Environment* const p_environment, AgentHost* const p_host) {
	detail::Commons* const l_commons = &p_host->commons();
	if (m_commons != l_commons) {
		forget_waits();  // those of another environment
	}
	m_environment = p_environment;
	m_host = p_host;
	m_commons = l_commons;
}

void cam::Agent::stop() {
	if (m_host) {
		m_host->retire(*this);
	} else {
		mark_dead();  // stopped before being added
	}
}

void cam::Agent::post(const MessagePointer& p_message) {
	m_messages.enqueue(p_message);
}

void cam::Agent::receive(MessagePointer&& p_message) {
	m_messages.enqueue(std::move(p_message));
}

namespace {

	// The bytes of a message as its content; none without bytes
	cam::MessageContent bytes_content(const uint8_t* p_message, const size_t& p_length) {
		return p_message ? std::vector<std::uint8_t>(p_message, p_message + p_length) : std::vector<std::uint8_t>();
	}

	// A text as the content of a message; empty without text
	cam::MessageContent text_content(const char* p_text) {
		return std::string(p_text ? p_text : "");
	}

} // namespace

cam::MessageContent cam::Agent::content_of(json p_message) {
	// Shared read-only by its receivers; the block of the value and its counter is recycled per thread
	return std::shared_ptr<const json>(std::allocate_shared<json>(RecyclingAllocator<json>(), std::move(p_message)));
}

cam::transport::Result<void> cam::Agent::send(const AgentId& p_receiver_id, json p_message,
											  const transport::SendOptions& p_options) const {
	return host()->send_content(get_id(), get_name(), p_receiver_id, content_of(std::move(p_message)), p_options);
}

cam::transport::Result<void> cam::Agent::send(const AgentId& p_receiver_id, std::string p_text,
											  const transport::SendOptions& p_options) const {
	return host()->send_content(get_id(), get_name(), p_receiver_id, MessageContent(std::move(p_text)), p_options);
}

cam::transport::Result<void> cam::Agent::send(const AgentId& p_receiver_id, const char* p_text,
											  const transport::SendOptions& p_options) const {
	return host()->send_content(get_id(), get_name(), p_receiver_id, text_content(p_text), p_options);
}

cam::transport::Result<void> cam::Agent::send_text(const AgentId& p_receiver_id, const Text& p_text,
												   const transport::SendOptions& p_options) const {
	return host()->send_content(get_id(), get_name(), p_receiver_id, MessageContent(p_text), p_options);
}

cam::transport::Result<void> cam::Agent::send(const AgentId& p_receiver_id, const uint8_t* p_message,
											  const size_t& p_length, const transport::SendOptions& p_options) const {
	return host()->send_content(get_id(), get_name(), p_receiver_id, bytes_content(p_message, p_length), p_options);
}

cam::transport::Result<void> cam::Agent::send_content_to_many(const std::vector<AgentId>& p_receiver_ids,
															  const MessageContent& p_content,
															  const transport::SendOptions& p_options) const {
	transport::Result<void> l_result;
	for (const AgentId& l_receiver_id: p_receiver_ids) {
		auto l_sent = host()->send_content(get_id(), get_name(), l_receiver_id, MessageContent(p_content), p_options);
		if (!l_sent && l_result) {
			l_result = std::move(l_sent);
		}
	}
	return l_result;
}

cam::transport::Result<void> cam::Agent::send_by_name(const std::string& p_receiver_name, json p_message,
													  const bool p_first_only,
													  const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_receiver_name, content_of(std::move(p_message)), false,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_by_name(const std::string& p_receiver_name, std::string p_text,
													  const bool p_first_only,
													  const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_receiver_name, MessageContent(std::move(p_text)), false,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_by_name(const std::string& p_receiver_name, const char* p_text,
													  const bool p_first_only,
													  const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_receiver_name, text_content(p_text), false,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_text_by_name(const std::string& p_name, const Text& p_text,
														   const bool p_is_fragment, const bool p_first_only,
														   const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_name, MessageContent(p_text), p_is_fragment,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_by_name(const std::string& p_receiver_name, const uint8_t* p_message,
													  const size_t& p_length, const bool p_first_only,
													  const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_receiver_name, bytes_content(p_message, p_length),
										false, p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_by_fragment_name(const std::string& p_fragment_name, json p_message,
															   const bool p_first_only,
															   const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_fragment_name, content_of(std::move(p_message)), true,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_by_fragment_name(const std::string& p_fragment_name, std::string p_text,
															   const bool p_first_only,
															   const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_fragment_name, MessageContent(std::move(p_text)), true,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::send_by_fragment_name(const std::string& p_fragment_name, const char* p_text,
															   const bool p_first_only,
															   const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_fragment_name, text_content(p_text), true, p_first_only,
										p_options);
}

cam::transport::Result<void> cam::Agent::send_by_fragment_name(const std::string& p_fragment_name,
															   const uint8_t* p_message, const size_t& p_length,
															   const bool p_first_only,
															   const transport::SendOptions& p_options) const {
	return host()->send_content_by_name(get_id(), get_name(), p_fragment_name, bytes_content(p_message, p_length), true,
										p_first_only, p_options);
}

cam::transport::Result<void> cam::Agent::broadcast(json p_message, const transport::SendOptions& p_options) const {
	return host()->broadcast_content(get_id(), get_name(), content_of(std::move(p_message)), p_options);
}

cam::transport::Result<void> cam::Agent::broadcast(std::string p_text, const transport::SendOptions& p_options) const {
	return host()->broadcast_content(get_id(), get_name(), MessageContent(std::move(p_text)), p_options);
}

cam::transport::Result<void> cam::Agent::broadcast(const char* p_text, const transport::SendOptions& p_options) const {
	return host()->broadcast_content(get_id(), get_name(), text_content(p_text), p_options);
}

cam::transport::Result<void> cam::Agent::broadcast_text(const Text& p_text,
														const transport::SendOptions& p_options) const {
	return host()->broadcast_content(get_id(), get_name(), MessageContent(p_text), p_options);
}

cam::transport::Result<void> cam::Agent::broadcast(const uint8_t* p_message, const size_t& p_length,
												   const transport::SendOptions& p_options) const {
	return host()->broadcast_content(get_id(), get_name(), bytes_content(p_message, p_length), p_options);
}

void cam::Agent::reset() {
	m_is_setup = false;
	m_state.fetch_and(static_cast<std::uint8_t>(~DEAD), std::memory_order_relaxed);
	for (auto* l_shown = m_shown.load(std::memory_order_relaxed); l_shown; l_shown = l_shown->m_next) {
		l_shown->set_stopped(false);
	}
}

cam::transport::Result<void> cam::Agent::move(const std::string& p_environment_id,
											  const transport::SendOptions& p_options) {
	const auto l_result = host()->request_move(*this, p_environment_id, p_options);
	if (l_result) {
		m_in_transit = true;
	}
	return l_result;
}

bool cam::Agent::can_move(const std::string& p_environment_id) const {
	const AgentHost* const l_environment = host();
	if (!l_environment->has_endpoint() || p_environment_id == l_environment->get_id()) {
		return false;
	}
	const auto l_environments = l_environment->environments();
	return std::any_of(l_environments.begin(), l_environments.end(),
					   [&p_environment_id](const transport::EnvironmentInfo& p_info) {
						   return p_info.m_online && p_info.m_id == p_environment_id;
					   });
}

cam::AgentHost* cam::Agent::checked_host() const {
	if (!m_host) {
		refuse_outside();
	}
	return m_host;
}

void cam::Agent::refuse_outside() const {
	throw std::logic_error("the agent " + get_name() + " is in no environment yet: do this from setup() on");
}

cam::Random& cam::Agent::random() const {
	return checked_host()->random();
}

std::optional<std::string> cam::Agent::find_environment(const std::string& p_name) const {
	return checked_host()->find_environment(p_name);
}

std::string cam::Agent::format(const MessagePointer& p_message) const {
	const auto l_name = [this](const AgentId& p_id) { return get_agent_name(p_id).value_or(p_id.str()); };
	// The sender as the message names it (the C# Message.Sender), even once it is removed or when it is remote
	const std::string& l_sender_name = p_message->get_sender_name();
	const std::string l_sender = l_sender_name.empty() ? l_name(p_message->get_sender()) : l_sender_name;
	return "[" + l_sender + " -> " + l_name(p_message->get_receiver()) + "]: " + p_message->to_string();
}

// The queries of an agent run during its turn, when no boundary changes the collection: without the lock of the
// environment, which the calls from other threads take
size_t cam::Agent::agents_count() const {
	return host()->count_agents();
}

std::vector<cam::AgentId> cam::Agent::get_agents_by_name(const std::string& p_name, bool p_first_only) const {
	return host()->find_agents(p_name, false, p_first_only);
}

std::optional<cam::AgentId> cam::Agent::get_first_agent_by_name(const std::string& p_name) const {
	const auto l_agents = host()->find_agents(p_name, false, true);
	return l_agents.empty() ? std::nullopt : std::optional<AgentId>(l_agents[0]);
}

std::optional<std::string> cam::Agent::get_agent_name(const AgentId& p_id) const {
	return host()->find_agent_name(p_id);
}

std::vector<cam::AgentId> cam::Agent::get_filtered_agents(const std::string& p_fragment_name, bool p_first_only) const {
	return host()->find_agents(p_fragment_name, true, p_first_only);
}

std::vector<cam::AgentId> cam::Agent::all_agents() const {
	return host()->list_agents();
}

void cam::Agent::setup() {}


void cam::Agent::action(const MessagePointer&) {}

void cam::Agent::default_action() {}
