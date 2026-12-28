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

// The administration channel of an environment (docs/ADMIN.md): each operation, and the answer sent back

#include <CPPActressMAS/Environment.h>

#include <algorithm>
#include <array>
#include <shared_mutex>
#include <string_view>

#include <CPPActressMAS/Agent.h>
#include <CPPActressMAS/detail/Admin.h>
#include <CPPActressMAS/transport/codec/ContentCodec.h>

namespace {

	using cam::ErrorCode;

	const char* mode_name(const cam::Mode p_mode) {
		switch (p_mode) {
			case cam::Mode::Parallel: return "parallel";
			case cam::Mode::Sequential: return "sequential";
			case cam::Mode::SequentialRandom: return "sequential_random";
		}
		return "";
	}

	// The name of an environment on its network, or the one it will take
	const std::string& own_name(const cam::transport::Endpoint* p_endpoint, const cam::EndpointConfig& p_config) {
		return p_endpoint ? p_endpoint->name() : p_config.m_name;
	}

	// The agents alive, in the order of addition in every mode, those added and not inserted yet last: the
	// administration channel has no counterpart in the C#, whose dictionary order only all_agents() follows
	std::vector<cam::AgentPointer> agents_alive(const tsl::ordered_map<cam::AgentId, cam::AgentPointer>& p_agents,
												const std::vector<cam::AgentPointer>& p_pending) {
		std::vector<cam::AgentPointer> l_agents;
		for (const auto& [l_id, l_agent]: p_agents) {
			if (!l_agent->is_dead()) {
				l_agents.push_back(l_agent);
			}
		}
		for (const auto& l_agent: p_pending) {
			if (!l_agent->is_dead()) {
				l_agents.push_back(l_agent);
			}
		}
		return l_agents;
	}

	// The answer to "create": an environment of the program, made by its factory; a name already online would make two
	// of that name
	cam::json create_answer(const cam::Environment::EnvironmentFactory& p_factory, const std::string& p_own_name,
							const cam::Environment& p_environment, const cam::json& p_request) {
		const std::string l_name = p_request["name"].get<std::string>();
		if (!p_factory) {
			return cam::Admin::error("create", "this program creates no environment");
		}
		if (l_name == p_own_name || std::ranges::any_of(p_environment.environments(), [&l_name](const auto& p_info) {
				return p_info.m_online && p_info.m_name == l_name;
			})) {
			return cam::Admin::error("create", "an environment of this name is online");
		}
		try {
			p_factory(l_name);
		} catch (const std::exception& p_exception) {
			return cam::Admin::error("create",
									 std::string("the environment could not be created: ") + p_exception.what());
		}
		return cam::Admin::done("create", p_request);
	}

	// The answer to "add": an agent of a type of the catalogue accepted here, built from its name as an agent arriving
	// by migration, then its state
	cam::json add_answer(cam::Environment& p_environment, const cam::json& p_request) {
		const std::string l_type = p_request["type"].get<std::string>();
		if (!p_environment.is_agent_type_registered(l_type)) {
			return cam::Admin::error("add", "unknown agent type");
		}
		cam::AgentPointer l_agent;
		try {
			l_agent = cam::AgentTypes::factory_of(l_type)(p_request["name"].get<std::string>());
		} catch (const std::exception& p_exception) {
			return cam::Admin::error("add", std::string("the agent could not be built: ") + p_exception.what());
		}
		if (p_request.contains("saved_state")) {
			try {
				l_agent->load_state(p_request["saved_state"]);
			} catch (const std::exception& p_exception) {
				return cam::Admin::error("add", std::string("load_state failed: ") + p_exception.what());
			}
		}
		try {
			p_environment.add(l_agent);
		} catch (const std::invalid_argument& p_exception) { return cam::Admin::error("add", p_exception.what()); }
		return cam::Admin::added(*l_agent);
	}

	// Why the move of an agent did not start
	cam::json move_refused(const cam::Error& p_error) {
		switch (p_error.m_code) {
			case ErrorCode::NotConnected: return cam::Admin::error("move", "not connected");
			case ErrorCode::InTransit: return cam::Admin::error("move", "in transit");
			case ErrorCode::InvalidTarget: return cam::Admin::error("move", "already in this environment");
			case ErrorCode::UnknownDestination: return cam::Admin::error("move", "unknown destination");
			case ErrorCode::UnknownAgentType: return cam::Admin::error("move", "unknown agent type");
			default: return cam::Admin::error("move", p_error.m_message);
		}
	}

} // namespace

/**
 * The administration channel of an environment, at the turn boundary: a request read and checked, then its operation, a
 * function each, which gives the answer.
 **/
class cam::Environment::Administration final {
public:
	/**
	 * The answer to a request, read, checked and allowed here: what the network and the name of the service ask the same
	 * way.
	 * @param p_environment The environment
	 * @param p_content The request: a JSON value, or a text holding one
	 * @param p_role What it may do
	 * @param p_asker Where its answer goes, and the sender of the message it asks to send
	 * @return The answer
	 **/
	static json answer(Environment& p_environment, const MessageContent& p_content, const AdminRole p_role,
					   const AgentId& p_asker) {
		json l_answer;
		std::optional<json> l_request;
		if (const auto* l_value = std::get_if<std::shared_ptr<const json>>(&p_content); l_value && *l_value) {
			l_request = **l_value;
		} else if (const auto* l_text = std::get_if<std::string>(&p_content)) {
			if (json l_parsed = json::parse(*l_text, nullptr, false); !l_parsed.is_discarded()) {
				l_request = std::move(l_parsed);
			} else {
				l_answer = Admin::error({}, "the text of the request is not JSON");
			}
		} else {
			l_answer = Admin::error({}, "a request is a JSON value or a JSON text");
		}
		if (l_request) {
			if (const auto l_invalid = Admin::check(*l_request); l_invalid) {
				l_answer = *l_invalid;
			} else if (!p_environment.m_admin) {
				l_answer = Admin::error(Admin::operation(*l_request), "administration off");
			} else if (const std::string l_operation = Admin::operation(*l_request);
					   !Admin::allows(p_role, l_operation)) {
				l_answer = Admin::refused(l_operation, p_role);
			} else {
				l_answer = Administration(p_environment, *l_request, p_role, p_asker).operate(l_operation);
			}
		}
		return l_answer;
	}

private:
	/**
	 * Constructor.
	 * @param p_environment The environment
	 * @param p_request The request
	 * @param p_role What the asker may do
	 * @param p_asker Where its answer goes, and the sender of the message it asks to send
	 **/
	Administration(Environment& p_environment, const json& p_request, const AdminRole p_role, const AgentId& p_asker) :
			m_environment(p_environment),
			m_request(p_request),
			m_role(p_role),
			m_asker(p_asker) {}

	/**
	 * Do an operation.
	 * @param p_operation Its name
	 * @return The answer
	 **/
	json operate(const std::string& p_operation) {
		struct Operation {
			std::string_view m_name;
			json (Administration::*m_answer)();
		};
		static constexpr std::array<Operation, 10> s_operations{{{"environment", &Administration::environment},
																 {"agents", &Administration::agents},
																 {"agent", &Administration::agent},
																 {"types", &Administration::types},
																 {"pause", &Administration::pause},
																 {"resume", &Administration::resume},
																 {"step", &Administration::step},
																 {"stop", &Administration::stop},
																 {"create", &Administration::create},
																 {"add", &Administration::add}}};
		const auto l_operation = std::ranges::find(s_operations, p_operation, &Operation::m_name);
		return l_operation != s_operations.end() ? (this->*l_operation->m_answer)() : on_agent(p_operation);
	}

	/**
	 * The agent named by "id".
	 * @return The agent, or null
	 **/
	AgentPointer named() const {
		const auto l_id = AgentId::parse(m_request["id"].get<std::string>());
		return l_id ? m_environment.get(*l_id) : nullptr;
	}

	json environment() {
		const Member& l_member = m_environment.m_member;
		AdminEnvironment l_facts;
		l_facts.m_id = l_member.m_id;
		l_facts.m_name = own_name(l_member.m_endpoint.get(), l_member.m_endpoint_config);
		l_facts.m_namespace = l_member.m_network.m_namespace;
		l_facts.m_node = l_member.m_endpoint && l_member.m_endpoint->transport()
							 ? l_member.m_endpoint->transport()->node_id()
							 : std::string();
		l_facts.m_mode = mode_name(m_environment.m_agent_collection.m_environment_mas_mode);
		l_facts.m_boundaries = m_environment.m_boundary;
		l_facts.m_agents = m_environment.agents_count();
		l_facts.m_statistics = m_environment.statistics();
		l_facts.m_paused = m_environment.is_paused();
		l_facts.m_role = m_role;
		return Admin::environment(l_facts);
	}

	json agents() {
		const AgentCollection& l_collection = m_environment.m_agent_collection;
		return Admin::agents(agents_alive(l_collection.m_agents, l_collection.pending_agents()),
							 m_request.value("observables", false));
	}

	json agent() {
		const AgentPointer l_agent = named();
		return l_agent ? Admin::agent(*l_agent) : Admin::error("agent", "unknown agent");
	}

	json types() {
		std::vector<std::string> l_types = AgentTypes::names();
		std::erase_if(l_types,
					  [this](const std::string& p_type) { return !m_environment.is_agent_type_registered(p_type); });
		return Admin::types(l_types);
	}

	json pause() {
		m_environment.pause();
		return Admin::paused("pause", m_environment.is_paused());
	}

	json resume() {
		m_environment.resume();
		return Admin::paused("resume", m_environment.is_paused());
	}

	json step() {
		const int l_turns = Admin::turns(m_request);
		m_environment.step(l_turns);
		return Admin::paused("step", m_environment.is_paused(), l_turns);
	}

	json stop() {
		m_environment.stop();
		return Admin::done("stop", m_request);
	}

	json create() {
		const Member& l_member = m_environment.m_member;
		return create_answer(m_environment.m_environment_factory,
							 own_name(l_member.m_endpoint.get(), l_member.m_endpoint_config), m_environment, m_request);
	}

	json add() { return add_answer(m_environment, m_request); }

	/**
	 * "remove", "move" and "send": an agent named by "id"; unknown, or already removed, it is not there.
	 * @param p_operation Which one
	 * @return The answer
	 **/
	json on_agent(const std::string& p_operation) {
		const AgentPointer l_agent = named();
		if (!l_agent || l_agent->is_dead()) {
			return Admin::error(p_operation, "unknown agent");
		}
		if (p_operation == "remove") {
			m_environment.remove(l_agent->id());
		} else if (p_operation == "send") {
			// A string is a text for the agent; its reply, if it makes one, goes to who asked
			const json& l_content = m_request["content"];
			l_agent->receive(make_message(m_asker, Admin::NAME, l_agent->id(),
										  l_content.is_string()
											  ? MessageContent(l_content.get<std::string>())
											  : MessageContent(std::make_shared<const json>(l_content)),
										  {}));
		} else {
			// "move": the migration of the agent, started now, even while the simulation holds
			if (const auto l_started = l_agent->move(m_request["to"].get<std::string>()); !l_started) {
				return move_refused(l_started.error());
			}
			m_environment.process_move_requests();
		}
		return Admin::done(p_operation, m_request);
	}

	/**
	 * The environment.
	 **/
	Environment& m_environment;

	/**
	 * The request.
	 **/
	const json& m_request;

	/**
	 * What its asker may do.
	 **/
	AdminRole m_role;

	/**
	 * Its asker.
	 **/
	const AgentId& m_asker;
};

void cam::Environment::answer_admin(const AgentId& p_reply_to, const transport::Envelope& p_request,
									const AdminRole p_role) {
	// The request: a JSON value in any JSON encoding, or a JSON text
	json l_answer;
	if (auto l_content = transport::decode_content(p_request.m_content, p_request.m_content_encoding); !l_content) {
		l_answer = Admin::error({}, "unreadable content: " + l_content.error().m_message);
	} else {
		l_answer = Administration::answer(*this, l_content.value(), p_role, p_reply_to);
	}
	// The answer takes the encoding of the request: a text for a text, the same JSON encoding otherwise
	static const AgentId s_admin(Admin::NAME);
	SendOptions l_options;
	MessageContent l_content;
	if (p_request.m_content_encoding == ContentEncoding::Text) {
		l_content = l_answer.dump();
	} else {
		l_content = std::make_shared<const json>(l_answer);
		if (p_request.m_content_encoding != ContentEncoding::Raw) {
			l_options.m_encoding = p_request.m_content_encoding;
		}
	}
	const std::string& l_name = m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
	if (const auto l_sent = send_content(s_admin, l_name, p_reply_to, std::move(l_content), l_options);
		!l_sent && l_sent.error().m_code == ErrorCode::TooLarge) {
		// Too large for one envelope (many agents, a large state): said in a short answer
		const json l_short = Admin::error(l_answer.value("op", std::string()), "too large");
		MessageContent l_small = p_request.m_content_encoding == ContentEncoding::Text
									 ? MessageContent(l_short.dump())
									 : MessageContent(std::make_shared<const json>(l_short));
		(void) send_content(s_admin, l_name, p_reply_to, std::move(l_small), l_options);
	}
}

void cam::Environment::serve_admin() {
	if (!m_admin_pending.load()) {
		return;
	}
	std::vector<AdminRequest> l_requests;
	{
		const std::lock_guard<std::mutex> l_lock(m_admin_mutex);
		l_requests.swap(m_admin_inbox);
		m_admin_pending = false;
	}
	// The answers first (they read the agents under their own lock), then sent as the adapters send
	std::vector<MessageContent> l_answers;
	l_answers.reserve(l_requests.size());
	for (const AdminRequest& l_request: l_requests) {
		auto l_answer = std::make_shared<const json>(
			Administration::answer(*this, l_request.m_content, l_request.m_role, l_request.m_reply_to));
		// A text for a text, a JSON value otherwise
		if (std::holds_alternative<std::string>(l_request.m_content)) {
			l_answers.emplace_back(l_answer->dump());
		} else {
			l_answers.emplace_back(std::move(l_answer));
		}
	}
	static const AgentId s_admin(Admin::NAME);
	const std::string& l_name = m_member.m_endpoint ? m_member.m_endpoint->name() : m_member.m_endpoint_config.m_name;
	const std::shared_lock<std::shared_mutex> l_lock(m_agent_collection.m_agents_mutex);
	for (std::size_t l_index = 0; l_index < l_requests.size(); ++l_index) {
		(void) send_content(s_admin, l_name, l_requests[l_index].m_reply_to, std::move(l_answers[l_index]), {});
	}
}
