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

#include <CPPActressMAS/detail/Admin.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>

namespace {

	using cam::transport::ErrorCategory;
	using cam::transport::ErrorCode;
	using cam::transport::make_error;

	// The name of the sender of a request made from outside the agents: unknown
	const std::string s_no_name;

	// Without a protocol, the loopback of the machine in that namespace, joined at once like a network
	cam::NetworkConfig joined(cam::NetworkConfig p_network) {
		if (p_network.m_protocol == cam::Protocol::None) {
			p_network.m_protocol = cam::Protocol::Loopback;
		}
		return p_network;
	}

} // namespace

cam::Client::Client(NetworkConfig p_network, transport::EndpointConfig p_endpoint) :
		m_host(*this),
		m_member(m_host, m_guard, joined(std::move(p_network)), std::move(p_endpoint),
				 transport::PresenceKind::Client) {
	// Connected before the thread starts: no call of the client ever meets the connection being made
	if (const auto l_result = m_member.connect(); !l_result) {
		throw transport::TransportError(l_result.error());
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

const std::string& cam::Client::get_id() const {
	return m_member.m_id;
}

std::vector<cam::transport::EnvironmentInfo> cam::Client::environments() const {
	return m_member.environments();
}

std::optional<std::string> cam::Client::wait_for_environment(const std::string& p_name,
															 const std::chrono::milliseconds p_timeout) const {
	return m_member.wait_for_environment(p_name, p_timeout);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Client::ask(const AgentId& p_receiver_id, MessageContent p_content, const std::chrono::milliseconds p_timeout,
				 const transport::SendOptions& p_options) const {
	// Registered before the send: an adapter of the client may answer before this call returns
	auto [l_address, l_reply] = m_member.open_ask(p_timeout);
	if (auto l_sent = send(l_address, s_no_name, p_receiver_id, std::move(p_content), p_options); !l_sent) {
		m_member.fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Client::ask_by_name(const std::string& p_receiver_name, MessageContent p_content,
						 const std::chrono::milliseconds p_timeout, const transport::SendOptions& p_options) const {
	auto [l_address, l_reply] = m_member.open_ask(p_timeout);
	// The administration service is the one of an environment, asked by its id (ask_environment): a client has none
	if (p_receiver_name == Admin::NAME) {
		m_member.fail_ask(l_address,
						  make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
									 "a client has no administration service: ask an environment by its id"));
		return std::move(l_reply);
	}
	// With the local scope, no adapter of that name means no reply: said at once rather than at the deadline
	if (p_options.m_scope == transport::Scope::Local && !m_member.has_named_adapter(p_receiver_name)) {
		m_member.fail_ask(l_address, make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
												"no adapter named " + p_receiver_name));
		return std::move(l_reply);
	}
	if (auto l_sent = send_by_name(l_address, s_no_name, p_receiver_name, std::move(p_content), p_options); !l_sent) {
		m_member.fail_ask(l_address, l_sent.error());
	}
	return std::move(l_reply);
}

std::future<cam::transport::Result<cam::MessagePointer>>
cam::Client::ask_environment(const std::string& p_environment_id, json p_request,
							 const std::chrono::milliseconds p_timeout, const transport::SendOptions& p_options) const {
	return m_member.ask_environment(p_environment_id, std::move(p_request), p_timeout, p_options);
}

cam::transport::Result<cam::AgentId> cam::Client::attach(std::shared_ptr<Adapter> p_adapter) {
	// The role is the one an environment gives its adapters by default; a client has no service to use it
	return m_member.attach(std::move(p_adapter), AdminRole::Read);
}

cam::transport::Result<void> cam::Client::detach(const std::string& p_name) {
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
	const std::string& l_origin = p_envelope.effective_sender_environment();
	// A sender the directory does not know (the reply address of a request from outside): an adapter answers it there
	m_member.learn_reply_route(*l_sender, l_origin);
	auto l_content = transport::decode_content(p_envelope.m_content, p_envelope.m_content_encoding);
	if (!l_content) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	switch (p_envelope.m_target_kind) {
		case TargetKind::Id: {
			const auto l_target = AgentId::parse(p_envelope.m_target_id);
			if (!l_target) {
				m_member.m_endpoint->count_rejected();
				break;
			}
			// The reply to a request made here, or a message to an adapter
			if (m_member.reply_to_ask(*l_sender, p_envelope.m_sender_name, *l_target, l_content.value(), l_origin) ||
				m_member.deliver_to_adapter(*l_sender, p_envelope.m_sender_name, *l_target, l_content.value(),
											l_origin)) {
				break;
			}
			m_member.m_endpoint->count_unknown_destination();
			break;
		}
		case TargetKind::Name:
		case TargetKind::Fragment:
			(void) m_member.deliver_to_adapters_by_name(
				*l_sender, p_envelope.m_sender_name, p_envelope.m_target_name, l_content.value(),
				p_envelope.m_target_kind == TargetKind::Fragment, p_envelope.m_first_only, l_origin);
			break;
		case TargetKind::Broadcast:
		default:
			// A broadcast reaches the agents only: a client has none
			break;
	}
}

cam::transport::Result<void> cam::Client::send(const AgentId& p_sender_id, const std::string& p_sender_name,
											   const AgentId& p_receiver_id, MessageContent p_content,
											   const transport::SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	return m_member.send(p_sender_id, p_sender_name, p_receiver_id, p_content, p_options);
}

cam::transport::Result<void> cam::Client::send_by_name(const AgentId& p_sender_id, const std::string& p_sender_name,
													   const std::string& p_receiver_name, MessageContent&& p_content,
													   const transport::SendOptions& p_options) const {
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	// The first adapter of that name here; with the network scope, the first agent of that name in each environment too
	(void) m_member.deliver_to_adapters_by_name(p_sender_id, p_sender_name, p_receiver_name, p_content, false, true,
												{});
	if (p_options.m_scope != transport::Scope::Network) {
		return {};
	}
	return m_member.send_to_network(transport::TargetKind::Name, p_receiver_name, true, p_sender_id, p_sender_name,
									p_content, p_options);
}

cam::transport::SendOptions cam::Client::adapter_options() const {
	transport::SendOptions l_options;
	const std::shared_lock<std::shared_mutex> l_lock(m_guard);
	l_options.m_scope = m_member.is_offline() ? transport::Scope::Local : transport::Scope::Network;
	return l_options;
}
