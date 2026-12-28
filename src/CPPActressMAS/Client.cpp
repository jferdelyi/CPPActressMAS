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

#include <CPPActressMAS/Client.h>

#include <utility>

#include <CPPActressMAS/transport/codec/ContentCodec.h>

namespace {

	using cam::ErrorCategory;
	using cam::ErrorCode;
	using cam::make_error;

	// What an adapter of a client gets when it names no environment
	cam::Error no_request() {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "a client answers no request: name the environment asked");
	}

	// Without a protocol, the loopback of the machine in that namespace, joined at once like a network
	cam::NetworkConfig joined(cam::NetworkConfig p_network) {
		if (p_network.m_protocol == cam::Protocol::None) {
			p_network.m_protocol = cam::Protocol::Loopback;
		}
		return p_network;
	}

} // namespace

cam::Client::Client(NetworkConfig p_network, EndpointConfig p_endpoint) :
		m_host(*this),
		m_member(m_host, m_guard, joined(std::move(p_network)), std::move(p_endpoint), PresenceKind::Client) {
	// Connected before the thread starts: no call of the client ever meets the connection being made
	if (const auto l_result = m_member.connect(); !l_result) {
		throw TransportError(l_result.error());
	}
	m_thread = std::thread(&Client::run, this);
}

cam::Client::~Client() {
	m_stop_requested = true;
	m_member.wake();
	m_thread.join();
	// Its adapters close and its requests end while it is still in the namespace; then it leaves, seen offline
	m_member.close_adapters();
	m_member.cancel_asks();
	if (m_member.m_endpoint) {
		(void) m_member.disconnect();
	}
}

const std::string& cam::Client::id() const {
	return m_member.m_id;
}

std::vector<cam::EnvironmentInfo> cam::Client::environments() const {
	return m_member.environments();
}

std::optional<std::string> cam::Client::wait_for_environment(const std::string& p_name,
															 const std::chrono::milliseconds p_timeout) const {
	return m_member.wait_for_environment(p_name, p_timeout);
}

cam::FutureReply cam::Client::ask(const std::string& p_environment, const std::string& p_request, Content p_content,
								  const std::chrono::milliseconds p_timeout) const {
	return m_member.ask_request(p_environment, p_request, std::move(p_content).take(), p_timeout);
}

cam::FutureReply cam::Client::ask_environment(const std::string& p_environment_id, json p_request,
											  const std::chrono::milliseconds p_timeout,
											  const SendOptions& p_options) const {
	return m_member.ask_environment(p_environment_id, std::move(p_request), p_timeout, p_options);
}

cam::Result<cam::AgentId> cam::Client::attach(std::shared_ptr<Adapter> p_adapter) {
	// The role is the one an environment gives its adapters by default; a client has no service to use it
	return m_member.attach(std::move(p_adapter), AdminRole::Read);
}

cam::Result<void> cam::Client::detach(const std::string& p_name) {
	return m_member.detach(p_name);
}

void cam::Client::run() {
	// Idle from start to end: a wake from any thread (a reply, an adapter, a send) is never lost
	m_member.m_idle = true;
	while (!m_stop_requested.load()) {
		m_member.expire_asks();
		m_member.apply_incoming();
		m_member.serve_adapters();
		m_member.flush_outbox();
		m_member.wait(m_member.next_deadline(), m_stop_requested);
	}
	m_member.m_idle = false;
}

void cam::Client::apply_envelope(transport::Envelope&& p_envelope, transport::Endpoint& p_from) {
	using transport::EnvelopeKind;
	using transport::TargetKind;

	(void) p_from;
	if (p_envelope.m_kind != EnvelopeKind::Message) {
		// An agent on the move, or a step of its migration: a client hosts none
		m_member.m_endpoint->count_rejected();
		return;
	}
	const auto l_sender = AgentId::parse(p_envelope.m_sender_agent);
	if (!l_sender || p_envelope.m_target_kind == TargetKind::Environment) {
		// A request of the administration channel (a tool of before 1.2, a forged send): a client has none
		m_member.m_endpoint->count_rejected();
		return;
	}
	if (m_member.take_refusal(p_envelope)) {
		return;
	}
	// Another client reaches neither its adapters nor the requests made here
	if (m_member.is_client(p_envelope.m_sender_environment)) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	const std::string& l_origin = p_envelope.effective_sender_environment();
	// A sender the directory does not know (the reply address of a request from outside): an adapter answers it there
	m_member.learn_reply_route(*l_sender, l_origin);
	auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding);
	if (!l_content) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	const Message::Origin l_from(l_origin, p_envelope.m_conversation_id);
	switch (p_envelope.m_target_kind) {
		case TargetKind::Id: {
			const auto l_target = AgentId::parse(p_envelope.m_target_id);
			if (!l_target) {
				m_member.m_endpoint->count_rejected();
				break;
			}
			// The reply to a request made here, or a message to an adapter
			if (m_member.reply_to_ask(*l_sender, p_envelope.m_sender_name, *l_target, l_content.value(), l_from) ||
				m_member.deliver_to_adapter(*l_sender, p_envelope.m_sender_name, *l_target, l_content.value(),
											l_from)) {
				break;
			}
			m_member.m_endpoint->count_unknown_destination();
			break;
		}
		case TargetKind::Name:
		case TargetKind::Fragment:
			(void) m_member.deliver_to_adapters_by_name(
				*l_sender, p_envelope.m_sender_name, p_envelope.m_target_name, l_content.value(),
				p_envelope.m_target_kind == TargetKind::Fragment, p_envelope.m_first_only, l_from);
			break;
		case TargetKind::Broadcast:
		default:
			// A broadcast reaches the agents only: a client has none
			break;
	}
}

cam::Result<void> cam::Client::send(const AgentId& p_sender_id, const std::string& p_sender_name,
									const AgentId& p_receiver_id, MessageContent p_content,
									const SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	return m_member.send(p_sender_id, p_sender_name, p_receiver_id, p_content, p_options);
}

cam::Result<void> cam::Client::Host::adapter_tell(const AgentId&, const std::string&, AdminRole, const std::string&,
												  MessageContent) {
	return no_request();
}

cam::FutureReply cam::Client::Host::adapter_ask(AdminRole, const std::string&, MessageContent,
												const std::chrono::milliseconds p_timeout) {
	auto [l_address, l_reply] = m_client.m_member.open_ask(p_timeout);
	m_client.m_member.fail_ask(l_address, no_request());
	return std::move(l_reply);
}
