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

#include <CPPActressMAS/Environment.h>

#include <algorithm>
#include <stdexcept>

#include <CPPActressMAS/Agent.h>
#include <CPPActressMAS/detail/Admin.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>
#include <CPPActressMAS/transport/Facade.h>
#include <CPPActressMAS/util/Identifier.h>

// The migration of the agents of an environment (Environment.h), apart from the rest of it: the moves asked here, the
// offers that arrive, and what each side keeps until the move is settled
namespace {

	using cam::transport::ErrorCategory;
	using cam::transport::ErrorCode;
	using cam::transport::make_error;

} // namespace

//###############################################################
//	Migration
//###############################################################

cam::transport::Result<void> cam::Environment::request_move(const Agent& p_agent, const std::string& p_environment_id,
															const transport::SendOptions& p_options) {
	if (m_member.is_offline()) {
		return make_error(ErrorCategory::State, ErrorCode::NotConnected, "move needs a transport");
	}
	if (p_agent.is_in_transit()) {
		return make_error(ErrorCategory::State, ErrorCode::InTransit, "agent already moving");
	}
	if (p_environment_id == m_member.m_id) {
		return make_error(ErrorCategory::Routing, ErrorCode::InvalidTarget, "the agent is already in this environment");
	}
	// A client hosts no agent: moved to as to an unknown environment
	if (!m_member.knows_environment(p_environment_id) || m_member.is_client(p_environment_id)) {
		return make_error(ErrorCategory::Routing, ErrorCode::UnknownDestination,
						  "unknown environment " + p_environment_id);
	}
	if (!AgentTypes::name_of(std::type_index(typeid(p_agent)))) {
		return make_error(
			ErrorCategory::Validation, ErrorCode::UnknownAgentType,
			"agent type without a wire name: name it with CAM_AGENT_TYPE(T) or Environment::register_agent_type");
	}
	const std::lock_guard<std::mutex> l_lock(m_move_mutex);
	m_move_requests.push_back(MoveRequest{p_agent.get_id(), p_environment_id, p_options.m_priority});
	return {};
}

void cam::Environment::process_move_requests() {
	std::vector<MoveRequest> l_requests;
	{
		const std::lock_guard<std::mutex> l_lock(m_move_mutex);
		l_requests.swap(m_move_requests);
	}
	for (const auto& l_request: l_requests) {
		const AgentPointer l_agent = m_agent_collection.get(l_request.m_agent_id);
		if (!l_agent) {
			continue;
		}
		if (!m_member.m_endpoint) {
			stay(*l_agent, make_error(ErrorCategory::State, ErrorCode::NotConnected, "disconnected before the move"));
			continue;
		}
		// The offer goes through the endpoint that reaches the destination: the loopback for an environment of the process
		transport::Endpoint& l_endpoint = m_member.endpoint_for(l_request.m_target);
		Transit l_transit;
		l_transit.m_agent_id = l_request.m_agent_id;
		l_transit.m_target = l_request.m_target;
		l_transit.m_deadline = std::chrono::steady_clock::now() + l_endpoint.config().m_migration_timeout;
		l_transit.m_carried = l_agent->take_messages();

		const Agent& l_agent_ref = *l_agent;
		transport::AgentTransfer l_transfer;
		l_transfer.m_transfer_id = generate_uuid();
		l_transfer.m_type_name = AgentTypes::name_of(std::type_index(typeid(l_agent_ref))).value_or("");
		l_transfer.m_agent_id = l_agent->get_id().str();
		l_transfer.m_agent_name = l_agent->get_name();
		l_transfer.m_state_encoding = ContentEncoding::MessagePack;
		l_transfer.m_state = json::to_msgpack(l_agent->save_state());
		l_transfer.m_uses_observables = l_agent->is_using_observables();
		json l_observables = json::object();
		for (const auto& [l_key, l_value]: *l_agent->m_observables) {
			l_observables[l_key] = l_value;
		}
		l_transfer.m_observables = json::to_msgpack(l_observables);
		for (const auto& l_message: l_transit.m_carried) {
			if (l_message->get_receiver() != l_agent->get_id()) {
				continue;  // the reply to a question: it stays here, with the question
			}
			const auto l_encoding = transport::wire_encoding(l_message->get_content(), {});
			auto l_bytes = l_encoding ? transport::encode_content(l_message->get_content(), l_encoding.value())
									  : transport::Result<std::vector<std::uint8_t>>(l_encoding.error());
			if (!l_bytes) {
				on_delivery_failure(l_bytes.error());
				continue;
			}
			transport::Envelope l_queued;
			l_queued.m_version_minor = transport::ENVELOPE_VERSION_MINOR;
			l_queued.m_kind = transport::EnvelopeKind::Message;
			l_queued.m_sender_environment = m_member.m_id;
			l_queued.m_origin_environment = l_message->get_sender_environment();
			l_queued.m_epoch = l_endpoint.epoch();
			l_queued.m_stream_kind = transport::StreamKind::In;
			l_queued.m_stream_target = l_request.m_target;
			l_queued.m_sender_agent = l_message->get_sender().str();
			l_queued.m_sender_name = l_message->get_sender_name();
			l_queued.m_target_kind = transport::TargetKind::Id;
			l_queued.m_target_id = l_agent->get_id().str();
			l_queued.m_content_encoding = l_encoding.value();
			l_queued.m_content = std::move(l_bytes.value());
			l_transfer.m_queue.push_back(std::move(l_queued));
		}
		const std::string l_transfer_id = l_transfer.m_transfer_id;
		transport::Envelope l_offer = l_endpoint.make_envelope(transport::EnvelopeKind::AgentOffer);
		l_offer.m_priority = l_request.m_priority;
		l_offer.m_payload = std::move(l_transfer);
		const auto l_offer_address = l_endpoint.address(transport::AddressKind::EnvAgent, l_request.m_target);
		if (const auto l_result = l_endpoint.enqueue(l_offer_address, std::move(l_offer)); !l_result) {
			restore_agent(l_transit, l_result.error());
			continue;
		}
		m_transits.emplace(l_transfer_id, std::move(l_transit));
	}
}

void cam::Environment::send_control(const transport::EnvelopeKind p_kind, const std::string& p_environment_id,
									const std::string& p_transfer_id, const std::string& p_agent_id,
									const bool p_accepted, const std::string& p_reason, const std::uint32_t p_hold_ms,
									const std::vector<transport::StreamPosition>& p_delivered) {
	transport::AgentControl l_control;
	l_control.m_transfer_id = p_transfer_id;
	l_control.m_agent_id = p_agent_id;
	l_control.m_accepted = p_accepted;
	l_control.m_reason = p_reason;
	l_control.m_hold_ms = p_hold_ms;
	l_control.m_delivered = p_delivered;
	transport::Endpoint& l_endpoint = m_member.endpoint_for(p_environment_id);
	transport::Envelope l_envelope = l_endpoint.make_envelope(p_kind);
	l_envelope.m_payload = std::move(l_control);
	// Decisions of the destination go to the origin's inbox; orders of the origin go to the destination's agent key.
	const bool l_to_origin = p_kind == transport::EnvelopeKind::AgentAccept ||
							 p_kind == transport::EnvelopeKind::AgentReject ||
							 p_kind == transport::EnvelopeKind::AgentCommitted;
	const auto l_kind = l_to_origin ? transport::AddressKind::EnvIn : transport::AddressKind::EnvAgent;
	const auto l_address = l_endpoint.address(l_kind, p_environment_id);
	if (const auto l_result = l_endpoint.enqueue(l_address, std::move(l_envelope)); !l_result) {
		on_delivery_failure(l_result.error());
	}
}

std::vector<cam::transport::StreamPosition> cam::Environment::delivered_positions() const {
	std::vector<transport::StreamPosition> l_positions;
	l_positions.reserve(m_network_positions.size() + 2);
	for (const auto& [l_key, l_position]: m_network_positions) {
		l_positions.push_back(l_position);
	}
	// Its own messages of network scope reach its agents when they are sent: as far as each of its endpoints numbered
	for (const transport::Endpoint* l_endpoint: {m_member.m_endpoint.get(), m_member.m_loopback_endpoint.get()}) {
		if (l_endpoint) {
			const auto l_sequence = l_endpoint->last_sequence(l_endpoint->address(transport::AddressKind::AllIn));
			if (l_sequence != 0) {
				l_positions.push_back({m_member.m_id, l_endpoint->epoch(), l_sequence});
			}
		}
	}
	return l_positions;
}

void cam::Environment::note_network_position(const transport::Envelope& p_envelope) {
	const std::string l_key = p_envelope.m_sender_environment + '|' + std::to_string(p_envelope.m_epoch);
	auto& l_position = m_network_positions[l_key];
	if (l_position.m_environment_id.empty()) {
		l_position = {p_envelope.m_sender_environment, p_envelope.m_epoch, p_envelope.m_sequence};
	} else if (p_envelope.m_sequence > l_position.m_sequence) {
		l_position.m_sequence = p_envelope.m_sequence;
	}
}

std::unordered_set<cam::AgentId> cam::Environment::already_delivered(const transport::Envelope& p_envelope) const {
	std::unordered_set<AgentId> l_agents;
	for (const auto& [l_agent_id, l_arrived]: m_arrived_positions) {
		for (const auto& l_position: l_arrived.m_positions) {
			if (l_position.m_environment_id == p_envelope.m_sender_environment &&
				l_position.m_epoch == p_envelope.m_epoch && p_envelope.m_sequence <= l_position.m_sequence) {
				l_agents.insert(l_agent_id);
				break;
			}
		}
	}
	return l_agents;
}

void cam::Environment::restore_agent(const Transit& p_transit, const transport::Error& p_error) {
	// Kept apart once accepted: back at its place among the agents; still among them during the offer
	AgentPointer l_agent = m_agent_collection.thaw(p_transit.m_agent_id);
	if (!l_agent) {
		l_agent = m_agent_collection.get(p_transit.m_agent_id);
	}
	if (l_agent) {
		// Messages carried by the offer come back first, then those received while leaving.
		const auto l_held = l_agent->take_messages();
		for (const auto& l_message: p_transit.m_carried) {
			l_agent->post(l_message);
		}
		for (const auto& l_message: l_held) {
			l_agent->post(l_message);
		}
	}
	m_member.m_endpoint->count_migration_failed();
	on_delivery_failure(p_error);
	if (l_agent) {
		stay(*l_agent, p_error);
	}
}

void cam::Environment::stay(Agent& p_agent, const transport::Error& p_error) const {
	p_agent.m_in_transit = false;
	if (!m_is_closing) {
		p_agent.move_failed(p_error);
	}
}

void cam::Environment::settle_departures() {
	// What the last reading decided leaves first: the releases, the confirmations
	m_member.flush_outbox();
	// An offer not answered yet is withdrawn: its agent stays here
	for (auto l_it = m_transits.begin(); l_it != m_transits.end();) {
		if (l_it->second.m_confirming) {
			++l_it;
			continue;
		}
		const Transit l_transit = std::move(l_it->second);
		send_control(transport::EnvelopeKind::AgentAbort, l_transit.m_target, l_it->first, l_transit.m_agent_id.str(),
					 false, "the origin stopped");
		l_it = m_transits.erase(l_it);
		restore_agent(l_transit, make_error(ErrorCategory::State, ErrorCode::Cancelled,
											"stopped before " + l_transit.m_target + " answered for agent " +
												l_transit.m_agent_id.str()));
	}
	// An agent kept apart waits for the proof of its start or its release, confirmed again and given up at its
	// deadline as during the simulation; its destination decides before it waits in turn, so two environments that
	// stop together never wait for each other
	m_settling = true;
	const std::atomic<bool> l_never(false);
	while (m_agent_collection.frozen_count() != 0) {
		process_buffers();
		m_member.flush_outbox();
		if (m_agent_collection.frozen_count() != 0) {
			m_member.wait(next_deadline(), l_never);
		}
	}
	m_settling = false;
}

void cam::Environment::complete_departure(const Transit& p_transit, const std::optional<transport::Error>& p_unproved) {
	// Located at its destination first: a message sent from now on goes there, the ones that waited follow
	m_member.endpoint_for(p_transit.m_target).set_agent_location(p_transit.m_agent_id.str(), p_transit.m_target);
	if (const AgentPointer l_agent = m_agent_collection.drop_frozen(p_transit.m_agent_id); l_agent) {
		forward_messages(p_transit.m_agent_id, p_transit.m_target, l_agent->take_messages());
	} else if (const AgentPointer l_present = m_agent_collection.get(p_transit.m_agent_id); l_present) {
		// Accepted by a destination before 1.3: it leaves the agents now
		const auto l_held = l_present->take_messages();
		m_agent_collection.remove(p_transit.m_agent_id);
		forward_messages(p_transit.m_agent_id, p_transit.m_target, l_held);
	}
	m_moved_agents[p_transit.m_agent_id] = MovedAgent{p_transit.m_target, m_boundary};
	if (!p_unproved) {
		m_member.m_endpoint->count_migration_completed();
		return;
	}
	m_member.m_endpoint->count_migration_unconfirmed();
	on_delivery_failure(*p_unproved);
}

void cam::Environment::release_arrival(const std::string& p_transfer_id, const PendingArrival& p_arrival,
									   const std::string& p_why) {
	m_member.m_endpoint->count_migration_failed();
	if (!p_arrival.m_confirm) {
		return;  // an origin before 1.3 removed its agent at the acceptance: nothing to give back
	}
	const std::string l_reason = "released: " + p_why;
	const AgentId l_agent_id = p_arrival.m_agent->get_id();
	send_control(transport::EnvelopeKind::AgentReject, p_arrival.m_origin, p_transfer_id, l_agent_id.str(), false,
				 l_reason);
	// Kept as long as the origin may confirm again: the hold it was told, then the time an answer may take
	const auto& l_config = m_member.m_endpoint->config();
	const auto l_keep = l_config.m_accept_hold_timeout + l_config.m_migration_timeout;
	const auto l_forget = std::chrono::steady_clock::now() + l_keep;
	m_concluded_arrivals[p_transfer_id] = ConcludedArrival{p_arrival.m_origin, l_agent_id, false, l_reason, l_forget};
}

void cam::Environment::forward_messages(const AgentId& p_agent_id, const std::string& p_host,
										const std::vector<MessagePointer>& p_messages) {
	transport::Endpoint& l_endpoint = m_member.endpoint_for(p_host);
	for (const auto& l_message: p_messages) {
		if (l_message->get_receiver() != p_agent_id) {
			continue;  // the reply to a question that ended with the move
		}
		if (m_member.enqueue_content(l_endpoint, l_endpoint.address(transport::AddressKind::EnvIn, p_host),
									 transport::TargetKind::Id, p_agent_id.str(), {}, false,
									 l_message->get_sender().str(), l_message->get_sender_name(),
									 l_message->get_content(), {}, l_message->get_sender_environment())) {
			m_member.m_endpoint->count_forwarded();
		}
	}
}

void cam::Environment::expire_migrations() {
	const auto l_now = std::chrono::steady_clock::now();
	for (auto l_it = m_transits.begin(); l_it != m_transits.end();) {
		Transit& l_transit = l_it->second;
		if (l_now < l_transit.m_deadline) {
			// The confirmation or its proof may be lost: confirmed again until the proof
			if (l_transit.m_confirming && l_now >= l_transit.m_retry && m_boundary > l_transit.m_retry_boundary) {
				send_control(transport::EnvelopeKind::AgentCommit, l_transit.m_target, l_it->first,
							 l_transit.m_agent_id.str(), true, "", 0, l_transit.m_delivered);
				l_transit.m_retry = l_now + m_member.endpoint_for(l_transit.m_target).config().m_commit_retry;
				l_transit.m_retry_boundary = m_boundary;
			}
			++l_it;
			continue;
		}
		if (l_transit.m_confirming) {
			// Neither the proof nor a release within the hold of the destination: the agent leaves without the proof
			complete_departure(l_transit, make_error(ErrorCategory::Transport, ErrorCode::Timeout,
													 "no proof from " + l_transit.m_target + " that agent " +
														 l_transit.m_agent_id.str() + " started there"));
		} else {
			send_control(transport::EnvelopeKind::AgentAbort, l_transit.m_target, l_it->first,
						 l_transit.m_agent_id.str(), false, "timeout");
			restore_agent(l_transit, make_error(ErrorCategory::Transport, ErrorCode::Timeout,
												"no answer from " + l_transit.m_target + " for agent " +
													l_transit.m_agent_id.str()));
		}
		l_it = m_transits.erase(l_it);
	}
	for (auto l_it = m_arrivals.begin(); l_it != m_arrivals.end();) {
		if (l_now >= l_it->second.m_deadline) {
			release_arrival(l_it->first, l_it->second, "no confirmation within the hold");
			l_it = m_arrivals.erase(l_it);
		} else {
			++l_it;
		}
	}
	std::erase_if(m_concluded_arrivals, [l_now](const auto& p_entry) { return l_now >= p_entry.second.m_deadline; });
	std::erase_if(m_arrived_positions, [l_now](const auto& p_entry) { return l_now >= p_entry.second.m_deadline; });
	const std::uint64_t l_grace = m_member.m_endpoint->config().m_forward_grace_turns;
	for (auto l_it = m_moved_agents.begin(); l_it != m_moved_agents.end();) {
		if (m_boundary - l_it->second.m_boundary > l_grace) {
			l_it = m_moved_agents.erase(l_it);
		} else {
			++l_it;
		}
	}
}

struct cam::Environment::Moves {
	// Why an offer cannot be taken, whatever goes on here, or nothing: then the factory of its type
	static std::optional<std::string> refusal(const Environment& p_environment,
											  const transport::AgentTransfer& p_transfer,
											  AgentTypes::Factory& p_factory) {
		// The name of the administration service is reserved: no agent takes it, even one that arrives
		if (p_transfer.m_agent_name == Admin::NAME) {
			return std::string("reserved name ") + Admin::NAME;
		}
		const auto& l_types = p_environment.m_accepted_agent_types;
		if (!l_types || std::find(l_types->begin(), l_types->end(), p_transfer.m_type_name) != l_types->end()) {
			p_factory = AgentTypes::factory_of(p_transfer.m_type_name);
		}
		return p_factory ? std::nullopt : std::optional("unknown agent type " + p_transfer.m_type_name);
	}

	// The agent comes back, from its destination or from further, before the proof of its start: only an agent started
	// there could leave it, so the offer is that proof
	static void prove_departure(Environment& p_environment, const AgentId& p_agent_id) {
		auto& l_transits = p_environment.m_transits;
		const auto l_it = std::find_if(l_transits.begin(), l_transits.end(), [&p_agent_id](const auto& p_entry) {
			return p_entry.second.m_confirming && p_entry.second.m_agent_id == p_agent_id;
		});
		if (l_it != l_transits.end()) {
			const Transit l_transit = std::move(l_it->second);
			l_transits.erase(l_it);
			p_environment.complete_departure(l_transit, std::nullopt);
		}
	}

	// Gives the agent of an offer its identity, its observables and its state; throws when they cannot be read
	static void restore(Environment& p_environment, const transport::AgentTransfer& p_transfer,
						const AgentId& p_agent_id, Agent& p_agent) {
		p_agent.set_environment(&p_environment, &p_environment.m_agent_host);
		p_agent.set_identity(p_agent_id, p_transfer.m_agent_name);
		p_agent.m_is_using_observables = p_transfer.m_uses_observables;
		if (!p_transfer.m_observables.empty()) {
			const json l_observables = json::from_msgpack(p_transfer.m_observables);
			for (const auto& [l_key, l_value]: l_observables.items()) {
				p_agent.m_observables->insert_or_assign(l_key, l_value);
			}
		}
		if (!p_transfer.m_state.empty()) {
			const auto l_state = transport::decode_content(p_transfer.m_state, p_transfer.m_state_encoding);
			const auto* l_json = l_state ? std::get_if<std::shared_ptr<const json>>(&l_state.value()) : nullptr;
			if (!l_json || !*l_json) {
				throw std::runtime_error(l_state ? "agent state is not a JSON value" : l_state.error().m_message);
			}
			p_agent.load_state(**l_json);
		}
	}

	// The messages an agent had not read at its origin
	static void deliver_queue(Environment& p_environment, const transport::AgentTransfer& p_transfer,
							  const AgentId& p_agent_id, Agent& p_agent) {
		for (const auto& l_queued: p_transfer.m_queue) {
			auto l_content = transport::decode_content(l_queued.m_content, l_queued.m_content_encoding);
			const auto l_sender = AgentId::parse(l_queued.m_sender_agent);
			if (!l_content || !l_sender) {
				p_environment.m_member.m_endpoint->count_rejected();
				continue;
			}
			p_agent.receive(p_environment.make_message(*l_sender, l_queued.m_sender_name, p_agent_id,
													   std::move(l_content.value()),
													   l_queued.effective_sender_environment()));
		}
	}

	// Holds the agent until its origin commits the move, and accepts the offer
	static void hold(Environment& p_environment, const transport::Envelope& p_envelope,
					 const std::string& p_transfer_id, const AgentId& p_agent_id, AgentPointer&& p_agent) {
		// An origin that speaks 1.3 learns how long the agent is held here, and that its start will be proved
		const auto l_hold = p_environment.m_member.m_endpoint->config().m_accept_hold_timeout;
		PendingArrival l_arrival;
		l_arrival.m_agent = std::move(p_agent);
		l_arrival.m_origin = p_envelope.m_sender_environment;
		l_arrival.m_deadline = std::chrono::steady_clock::now() + l_hold;
		l_arrival.m_confirm = p_envelope.m_version_minor >= 3;
		constexpr std::chrono::milliseconds::rep l_longest = std::numeric_limits<std::uint32_t>::max();
		const auto l_announced = std::clamp(l_hold.count(), decltype(l_longest){1}, l_longest);
		const auto l_hold_ms = l_arrival.m_confirm ? static_cast<std::uint32_t>(l_announced) : std::uint32_t{0};
		p_environment.m_arrivals.emplace(p_transfer_id, std::move(l_arrival));
		p_environment.send_control(transport::EnvelopeKind::AgentAccept, p_envelope.m_sender_environment, p_transfer_id,
								   p_agent_id.str(), true, "", l_hold_ms);
	}

	// The destination holds the agent and will prove its start: it leaves the agents, kept apart with its mailbox until
	// then, counted and listed nowhere here
	static void keep_apart(Environment& p_environment, const transport::Envelope& p_envelope,
						   const transport::AgentControl& p_control, Transit& p_transit) {
		p_environment.m_agent_collection.freeze(p_transit.m_agent_id);
		const auto l_now = std::chrono::steady_clock::now();
		const auto& l_config = p_environment.m_member.endpoint_for(p_transit.m_target).config();
		p_transit.m_confirming = true;
		const std::chrono::milliseconds l_hold(p_control.m_hold_ms);
		p_transit.m_deadline = l_now + l_hold + l_config.m_migration_timeout;
		p_transit.m_retry = l_now + l_config.m_commit_retry;
		p_transit.m_retry_boundary = p_environment.m_boundary;
		// A destination of 1.4 learns what the agent got here of the messages of network scope: not again there
		if (p_envelope.m_version_minor >= 4) {
			p_transit.m_delivered = p_environment.delivered_positions();
		}
		p_environment.send_control(transport::EnvelopeKind::AgentCommit, p_transit.m_target, p_control.m_transfer_id,
								   p_transit.m_agent_id.str(), true, "", 0, p_transit.m_delivered);
	}

	// An answer of the destination: an acceptance, a refusal or a release, the proof of the start
	static void apply_answer(Environment& p_environment, const transport::Envelope& p_envelope,
							 const transport::AgentControl& p_control) {
		using transport::EnvelopeKind;
		const auto l_it = p_environment.m_transits.find(p_control.m_transfer_id);
		if (l_it == p_environment.m_transits.end() || l_it->second.m_target != p_envelope.m_sender_environment) {
			p_environment.m_member.m_endpoint->count_stale_control();
			return;
		}
		// An acceptance answers the offer, a proof the confirmation; a refusal or a release ends either
		const bool l_proof = p_envelope.m_kind == EnvelopeKind::AgentCommitted;
		if (p_envelope.m_kind != EnvelopeKind::AgentReject && l_proof != l_it->second.m_confirming) {
			p_environment.m_member.m_endpoint->count_stale_control();
			return;
		}
		if (p_envelope.m_kind == EnvelopeKind::AgentAccept && p_control.m_hold_ms != 0) {
			keep_apart(p_environment, p_envelope, p_control, l_it->second);
			return;
		}
		const Transit l_transit = std::move(l_it->second);
		p_environment.m_transits.erase(l_it);
		if (p_envelope.m_kind == EnvelopeKind::AgentReject) {
			const bool l_unknown_type = p_control.m_reason.rfind("unknown agent type", 0) == 0;
			p_environment.restore_agent(
				l_transit, make_error(ErrorCategory::Routing,
									  l_unknown_type ? ErrorCode::UnknownAgentType : ErrorCode::InvalidTarget,
									  "move refused by " + l_transit.m_target + ": " + p_control.m_reason));
			return;
		}
		if (!l_proof) {
			// A destination before 1.3 proves nothing: the agent leaves at its acceptance
			p_environment.send_control(EnvelopeKind::AgentCommit, l_transit.m_target, p_control.m_transfer_id,
									   l_transit.m_agent_id.str(), true, "");
		}
		p_environment.complete_departure(l_transit, std::nullopt);
	}

	// An order for an arrival that is not here: a confirmation sent again after the end of its arrival gets the same
	// answer, nothing runs twice
	static void answer_again(Environment& p_environment, const transport::Envelope& p_envelope,
							 const std::string& p_transfer_id) {
		using transport::EnvelopeKind;
		const auto l_done = p_environment.m_concluded_arrivals.find(p_transfer_id);
		if (p_envelope.m_kind == EnvelopeKind::AgentCommit && l_done != p_environment.m_concluded_arrivals.end() &&
			l_done->second.m_origin == p_envelope.m_sender_environment) {
			const ConcludedArrival& l_answer = l_done->second;
			const auto l_kind = l_answer.m_started ? EnvelopeKind::AgentCommitted : EnvelopeKind::AgentReject;
			p_environment.send_control(l_kind, l_answer.m_origin, p_transfer_id, l_answer.m_agent_id.str(),
									   l_answer.m_started, l_answer.m_reason);
			return;
		}
		p_environment.m_member.m_endpoint->count_stale_control();
	}

	// An order of the origin: the move confirmed, or withdrawn
	static void apply_order(Environment& p_environment, const transport::Envelope& p_envelope,
							const transport::AgentControl& p_control) {
		const auto l_it = p_environment.m_arrivals.find(p_control.m_transfer_id);
		if (l_it == p_environment.m_arrivals.end() || l_it->second.m_origin != p_envelope.m_sender_environment) {
			answer_again(p_environment, p_envelope, p_control.m_transfer_id);
			return;
		}
		const PendingArrival l_arrival = std::move(l_it->second);
		p_environment.m_arrivals.erase(l_it);
		if (p_envelope.m_kind == transport::EnvelopeKind::AgentAbort) {
			p_environment.m_member.m_endpoint->count_migration_failed();
			return;
		}
		start(p_environment, p_control, l_arrival);
	}

	// The agent held starts here: everyone learns where it is, its origin that it started
	static void start(Environment& p_environment, const transport::AgentControl& p_control,
					  const PendingArrival& p_arrival) {
		Member& l_member = p_environment.m_member;
		const AgentId l_agent_id = p_arrival.m_agent->get_id();
		const auto& l_config = l_member.m_endpoint->config();
		// Kept as long as the origin may confirm again, as a release
		const auto l_keep = l_config.m_accept_hold_timeout + l_config.m_migration_timeout;
		p_arrival.m_agent->reset();  // setup runs again on arrival (C#: MustRunSetup)
		p_environment.m_agent_collection.insert(p_arrival.m_agent);
		// What the agent got at its origin of the messages of network scope: a copy that reaches this environment only
		// now, the network delaying it, is not given to it again
		if (p_control.m_delivered.empty()) {
			p_environment.m_arrived_positions.erase(l_agent_id);
		} else {
			const auto l_forget = std::chrono::steady_clock::now() + l_keep;
			p_environment.m_arrived_positions[l_agent_id] = ArrivedPositions{p_control.m_delivered, l_forget};
		}
		p_environment.m_moved_agents.erase(l_agent_id);
		l_member.m_endpoint->set_agent_location(l_agent_id.str(), l_member.m_id);
		transport::DirectoryEvent l_event;
		l_event.m_event = transport::DirectoryEventKind::AgentMoved;
		l_event.m_agent_id = l_agent_id.str();
		l_event.m_agent_name = p_arrival.m_agent->get_name();
		l_event.m_environment_id = l_member.m_id;
		l_event.m_previous_environment_id = p_arrival.m_origin;
		l_member.publish_directory(l_event);
		l_member.m_endpoint->count_migration_completed();
		if (p_arrival.m_confirm) {
			const std::string& l_transfer_id = p_control.m_transfer_id;
			p_environment.send_control(transport::EnvelopeKind::AgentCommitted, p_arrival.m_origin, l_transfer_id,
									   l_agent_id.str(), true, "");
			const auto l_forget = std::chrono::steady_clock::now() + l_keep;
			p_environment.m_concluded_arrivals[l_transfer_id] =
				ConcludedArrival{p_arrival.m_origin, l_agent_id, true, "", l_forget};
		}
	}
};

void cam::Environment::apply_agent_offer(const transport::Envelope& p_envelope) {
	const auto* l_transfer = std::get_if<transport::AgentTransfer>(&p_envelope.m_payload);
	if (!l_transfer) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	const std::string& l_transfer_id = l_transfer->m_transfer_id;
	const auto l_agent_id = AgentId::parse(l_transfer->m_agent_id);
	const auto l_refuse = [&](const std::string& p_why) {
		send_control(transport::EnvelopeKind::AgentReject, p_envelope.m_sender_environment, l_transfer_id,
					 l_transfer->m_agent_id, false, p_why);
		m_member.m_endpoint->count_migration_failed();
	};
	// No agent identifier here is longer than AgentId::CAPACITY: such a transfer is refused
	if (!l_agent_id) {
		l_refuse("agent identifier longer than 15 characters");
		return;
	}
	AgentTypes::Factory l_factory;
	if (const auto l_why = Moves::refusal(*this, *l_transfer, l_factory); l_why) {
		l_refuse(*l_why);
		return;
	}
	if (m_arrivals.contains(l_transfer_id) || m_concluded_arrivals.contains(l_transfer_id)) {
		return;  // the same offer twice: already answered
	}
	Moves::prove_departure(*this, *l_agent_id);
	// A stop settles the moves under way: no new one starts here
	if (m_settling) {
		l_refuse("the destination is stopping");
		return;
	}
	if (m_agent_collection.contains(*l_agent_id)) {
		l_refuse("agent already present");
		return;
	}
	AgentPointer l_agent;
	try {
		l_agent = l_factory(l_transfer->m_agent_name);
		Moves::restore(*this, *l_transfer, *l_agent_id, *l_agent);
	} catch (const std::exception& p_exception) {
		l_refuse(std::string("invalid agent state: ") + p_exception.what());
		return;
	}
	Moves::deliver_queue(*this, *l_transfer, *l_agent_id, *l_agent);
	Moves::hold(*this, p_envelope, l_transfer_id, *l_agent_id, std::move(l_agent));
}

void cam::Environment::apply_agent_control(const transport::Envelope& p_envelope) {
	using transport::EnvelopeKind;
	const auto* l_control = std::get_if<transport::AgentControl>(&p_envelope.m_payload);
	if (!l_control) {
		m_member.m_endpoint->count_rejected();
		return;
	}
	switch (p_envelope.m_kind) {
		case EnvelopeKind::AgentAccept:
		case EnvelopeKind::AgentReject:
		case EnvelopeKind::AgentCommitted: Moves::apply_answer(*this, p_envelope, *l_control); return;
		case EnvelopeKind::AgentCommit:
		case EnvelopeKind::AgentAbort: Moves::apply_order(*this, p_envelope, *l_control); return;
		default: m_member.m_endpoint->count_rejected(); return;
	}
}
