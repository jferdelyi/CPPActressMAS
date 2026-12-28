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

#include <CPPActressMAS/Message.h>

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <CPPActressMAS/detail/RecyclingAllocator.hpp>

namespace {

	// White space of Char.IsWhiteSpace: the separators of String.Split() without argument
	bool is_white_space(const char32_t p_code) {
		return (p_code >= 0x09 && p_code <= 0x0D) || p_code == 0x20 || p_code == 0x85 || p_code == 0xA0 ||
			   p_code == 0x1680 || (p_code >= 0x2000 && p_code <= 0x200A) || p_code == 0x2028 || p_code == 0x2029 ||
			   p_code == 0x202F || p_code == 0x205F || p_code == 0x3000;
	}

	// Gives each word of a UTF-8 text split at every white space, empty words kept, as String.Split() (an invalid byte
	// is one character, never a space), until p_take answers false
	template<typename Take> void split_words(const std::string_view p_text, const Take& p_take) {
		std::size_t l_begin = 0;  // of the word
		for (std::size_t i = 0; i < p_text.size();) {
			const auto l_lead = static_cast<unsigned char>(p_text[i]);
			std::size_t l_length = l_lead < 0x80           ? 1
								   : (l_lead >> 5) == 0x6  ? 2
								   : (l_lead >> 4) == 0xE  ? 3
								   : (l_lead >> 3) == 0x1E ? 4
														   : 1;
			if (i + l_length > p_text.size()) {
				l_length = 1;
			}
			char32_t l_code = l_length == 1 ? l_lead : l_lead & (0xFFu >> (l_length + 1));
			for (std::size_t k = 1; k < l_length; k++) {
				l_code = (l_code << 6) | (static_cast<unsigned char>(p_text[i + k]) & 0x3Fu);
			}
			if (is_white_space(l_code)) {
				if (!p_take(p_text.substr(l_begin, i - l_begin))) {
					return;
				}
				l_begin = i + l_length;
			}
			i += l_length;
		}
		(void) p_take(p_text.substr(l_begin));
	}

} // namespace

namespace {

	const std::string s_no_text;
	const cam::json s_no_json;
	const std::vector<std::uint8_t> s_no_bytes;

} // namespace

cam::MessageContent cam::Content::of_json(json p_value) {
	// The block of the value and its counter is recycled per thread
	return std::shared_ptr<const json>(std::allocate_shared<json>(RecyclingAllocator<json>(), std::move(p_value)));
}

cam::Message::Message(AgentId p_sender, AgentId p_receiver, const json& p_message) :
		m_sender(p_sender),
		m_receiver(p_receiver),
		m_content(std::shared_ptr<const json>(std::allocate_shared<json>(RecyclingAllocator<json>(), p_message))) {}

cam::Message::Message(AgentId p_sender, AgentId p_receiver, std::shared_ptr<const json> p_message) :
		m_sender(p_sender),
		m_receiver(p_receiver),
		m_content(p_message ? MessageContent(std::move(p_message)) : MessageContent()) {}

cam::Message::Message(AgentId p_sender, AgentId p_receiver, std::string p_text) :
		m_sender(p_sender),
		m_receiver(p_receiver),
		m_content(std::move(p_text)) {}

cam::Message::Message(AgentId p_sender, AgentId p_receiver, const uint8_t* p_message, const size_t& p_length) :
		m_sender(p_sender),
		m_receiver(p_receiver),
		m_content(p_message ? std::vector(p_message, p_message + p_length) : std::vector<std::uint8_t>()) {}

cam::Message::Message(AgentId p_sender, AgentId p_receiver, MessageContent p_content) :
		m_sender(p_sender),
		m_receiver(p_receiver),
		m_content(std::move(p_content)) {}

cam::Message::Message(Key, const AgentId& p_sender, const std::string& p_sender_name, const AgentId& p_receiver,
					  MessageContent&& p_content, const Origin p_origin) :
		m_sender(p_sender),
		m_sender_name(p_sender_name),
		m_provenance(!p_origin.m_environment && !p_origin.m_conversation_id
						 ? nullptr
						 : std::make_unique<const Provenance>(
							   Provenance{p_origin.m_environment ? *p_origin.m_environment : std::string(),
										  p_origin.m_conversation_id ? *p_origin.m_conversation_id : std::string()})),
		m_receiver(p_receiver),
		m_content(std::move(p_content)) {}

cam::Text::Text(std::string p_text) :
		m_text(std::allocate_shared<std::string>(RecyclingAllocator<std::string>(), std::move(p_text))) {}

cam::Text::Text(const char* p_text) : Text(std::string(p_text ? p_text : "")) {}

void* cam::Message::operator new([[maybe_unused]] const std::size_t p_size) {
	// A final class: the size asked is always that of a message
	return FreeBlocks<sizeof(Message)>::acquire();
}

void cam::Message::operator delete(void* p_pointer) noexcept {
	FreeBlocks<sizeof(Message)>::release(p_pointer);
}

void cam::MessagePointer::destroy(const Message* p_message) noexcept {
	delete p_message;
}

cam::Message::Message() : m_sender(), m_receiver(), m_content() {}

const std::string& cam::Message::sender_environment() const {
	return m_provenance ? m_provenance->m_environment : s_no_text;
}

const std::string& cam::Message::conversation_id() const {
	return m_provenance ? m_provenance->m_conversation_id : s_no_text;
}

cam::ContentKind cam::Message::kind() const {
	switch (m_content.index()) {
		case 1: return ContentKind::Text;
		case 2: return ContentKind::Json;
		case 3: return ContentKind::Bytes;
		case 4: return ContentKind::Text;
		default: return ContentKind::None;
	}
}

const std::string& cam::Message::as_text() const {
	if (const auto* l_text = std::get_if<std::string>(&m_content)) {
		return *l_text;
	}
	const auto* l_shared = std::get_if<Text>(&m_content);
	return l_shared ? l_shared->str() : s_no_text;
}

const cam::json& cam::Message::as_json() const {
	const auto* l_json = std::get_if<std::shared_ptr<const json>>(&m_content);
	return l_json && *l_json ? **l_json : s_no_json;
}

const std::vector<std::uint8_t>& cam::Message::as_bytes() const {
	const auto* l_bytes = std::get_if<std::vector<std::uint8_t>>(&m_content);
	return l_bytes ? *l_bytes : s_no_bytes;
}

cam::json cam::Message::to_json() const {
	switch (kind()) {
		case ContentKind::Text: return as_text();
		case ContentKind::Json: return as_json();
		case ContentKind::Bytes: return std::string(as_bytes().begin(), as_bytes().end());
		case ContentKind::None:
		default: return nullptr;
	}
}

std::string cam::Message::to_string() const {
	switch (kind()) {
		case ContentKind::Text: return as_text();
		case ContentKind::Json: return as_json().dump();
		case ContentKind::Bytes: return std::string(as_bytes().begin(), as_bytes().end());
		case ContentKind::None:
		default: return {};
	}
}

std::pair<std::string, std::vector<std::string>> cam::Message::parse() const {
	const std::string l_other = (kind() == ContentKind::Text) ? std::string() : to_string();
	const std::string_view l_text = (kind() == ContentKind::Text) ? std::string_view(as_text()) : l_other;
	std::pair<std::string, std::vector<std::string>> l_parsed;
	auto& [l_action, l_parameters] = l_parsed;
	l_parameters.reserve(static_cast<std::size_t>(std::count(l_text.begin(), l_text.end(), ' ')));
	bool l_is_first = true;
	split_words(l_text, [&](const std::string_view p_word) {
		if (std::exchange(l_is_first, false)) {
			l_action = p_word;
		} else {
			l_parameters.emplace_back(p_word);
		}
		return true;
	});
	return l_parsed;
}

std::pair<std::string, std::string> cam::Message::parse_rest() const {
	const std::string l_other = (kind() == ContentKind::Text) ? std::string() : to_string();
	const std::string_view l_text = (kind() == ContentKind::Text) ? std::string_view(as_text()) : l_other;
	std::pair<std::string, std::string> l_parsed;
	auto& [l_action, l_rest] = l_parsed;
	std::size_t l_count = 0;
	split_words(l_text, [&](const std::string_view p_word) {
		if (l_count == 0) {
			l_action = p_word;
			l_rest.reserve(l_text.size() - p_word.size());
		} else {
			l_rest.append(l_count == 1 ? "" : " ").append(p_word);
		}
		l_count++;
		return true;
	});
	return l_parsed;
}

std::pair<std::string, std::string> cam::Message::parse_one() const {
	const std::string l_other = (kind() == ContentKind::Text) ? std::string() : to_string();
	const std::string_view l_text = (kind() == ContentKind::Text) ? std::string_view(as_text()) : l_other;
	std::pair<std::string, std::string> l_parsed;
	std::size_t l_count = 0;
	split_words(l_text, [&](const std::string_view p_word) {
		(l_count == 0 ? l_parsed.first : l_parsed.second) = p_word;
		return ++l_count < 2;
	});
	if (l_count < 2) {
		throw std::out_of_range("Message::parse_one: a single word in \"" + to_string() + "\"");
	}
	return l_parsed;
}

std::string cam::Message::format() const {
	return "[" + m_sender.str() + " -> " + m_receiver.str() + "]: " + to_string();
}
