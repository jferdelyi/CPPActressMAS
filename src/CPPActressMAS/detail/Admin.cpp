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

#include <CPPActressMAS/detail/Admin.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <limits>
#include <string_view>
#include <typeindex>

#include <CPPActressMAS/AgentTypes.h>

namespace {
	/**
	 * A text that a request must give.
	 **/
	struct Required {
		std::string_view m_operation;
		const char* m_key;
		const char* m_error;
	};

	/**
	 * The texts of each operation, in the order they are checked.
	 **/
	constexpr std::array<Required, 8> REQUIRED{{
		{"agent", "id", "no agent \"id\""},
		{"remove", "id", "no agent \"id\""},
		{"send", "id", "no agent \"id\""},
		{"move", "id", "no agent \"id\""},
		{"move", "to", "no environment \"to\""},
		{"create", "name", "no environment \"name\""},
		{"add", "type", "no agent \"type\""},
		{"add", "name", "no agent \"name\""},
	}};

	bool is_text(const cam::json& p_request, const char* p_key) {
		return p_request.contains(p_key) && p_request[p_key].is_string();
	}

	/**
	 * A whole number from 1, within an int (a JSON number may be a fraction, or larger).
	 **/
	bool is_turn_count(const cam::json& p_turns) {
		if (p_turns.is_number_unsigned()) {
			const auto l_turns = p_turns.get<std::uint64_t>();
			return l_turns >= 1 && l_turns <= static_cast<std::uint64_t>(std::numeric_limits<int>::max());
		}
		// A signed number above zero, as a request made in this program may hold
		return p_turns.is_number_integer() && p_turns.get<std::int64_t>() >= 1 &&
			   p_turns.get<std::int64_t>() <= std::numeric_limits<int>::max();
	}
}  // namespace

std::optional<cam::json> cam::Admin::check(const json& p_request) {
	if (!p_request.is_object()) {
		return error({}, "a request is a JSON object");
	}
	const std::string l_operation = is_text(p_request, "op") ? p_request["op"].get<std::string>() : std::string();
	if (!p_request.contains(KEY) || !p_request[KEY].is_number_integer()) {
		return error(l_operation, std::string("no \"") + KEY + "\" version");
	}
	if (p_request[KEY].get<int>() != VERSION) {
		return error(l_operation, "version " + std::to_string(p_request[KEY].get<int>()) +
									  " unknown, this environment speaks version " + std::to_string(VERSION));
	}
	// clang-format off
	static const std::array<std::string_view, 13> s_operations{"environment", "agents", "agent",  "types", "pause",  "resume",
																"step",        "add",    "remove", "move",  "create", "stop", "send"};
	// clang-format on
	if (std::find(s_operations.begin(), s_operations.end(), l_operation) == s_operations.end()) {
		return error(l_operation, l_operation.empty() ? "no \"op\"" : "unknown operation " + l_operation);
	}
	for (const Required& l_field: REQUIRED) {
		if (l_operation == l_field.m_operation && !is_text(p_request, l_field.m_key)) {
			return error(l_operation, l_field.m_error);
		}
	}
	if (l_operation == "send" && !p_request.contains("content")) {
		return error(l_operation, "no \"content\"");
	}
	if (l_operation == "agents" && p_request.contains("observables") && !p_request["observables"].is_boolean()) {
		return error(l_operation, "\"observables\" is true or false");
	}
	if (l_operation == "step" && p_request.contains("turns") && !is_turn_count(p_request["turns"])) {
		return error(l_operation,
					 "\"turns\" is a whole number from 1 to " + std::to_string(std::numeric_limits<int>::max()));
	}
	return std::nullopt;
}

std::string cam::Admin::operation(const json& p_request) {
	return p_request["op"].get<std::string>();
}

bool cam::Admin::allows(const AdminRole p_role, const std::string& p_operation) {
	const bool l_reads =
		p_operation == "environment" || p_operation == "agents" || p_operation == "agent" || p_operation == "types";
	return p_role == AdminRole::Act || (p_role == AdminRole::Read && l_reads);
}

const char* cam::Admin::role_name(const AdminRole p_role) {
	switch (p_role) {
		case AdminRole::Act: return "act";
		case AdminRole::Read: return "read";
		case AdminRole::None: break;
	}
	return "none";
}

cam::json cam::Admin::refused(const std::string& p_operation, const AdminRole p_role) {
	json l_answer = error(p_operation, "not allowed");
	l_answer["role"] = role_name(p_role);
	return l_answer;
}

int cam::Admin::turns(const json& p_request) {
	return p_request.contains("turns") ? static_cast<int>(p_request["turns"].get<std::int64_t>()) : 1;
}

cam::json cam::Admin::paused(const std::string& p_operation, const bool p_paused, const int p_turns) {
	json l_answer = {{KEY, VERSION}, {"op", p_operation}, {"paused", p_paused}};
	if (p_operation == "step") {
		l_answer["turns"] = p_turns;
	}
	return l_answer;
}

cam::json cam::Admin::environment(const AdminEnvironment& p_environment) {
	const Statistics& l_statistics = p_environment.m_statistics;
	return {{KEY, VERSION},
			{"op", "environment"},
			{"id", p_environment.m_id},
			{"name", p_environment.m_name},
			{"namespace", p_environment.m_namespace},
			{"node", p_environment.m_node},
			{"mode", p_environment.m_mode},
			{"boundaries", p_environment.m_boundaries},
			{"agents", p_environment.m_agents},
			{"paused", p_environment.m_paused},
			{"role", role_name(p_environment.m_role)},
			{"statistics",
			 {{"sent", l_statistics.m_sent},
			  {"received", l_statistics.m_received},
			  {"delivered", l_statistics.m_delivered},
			  {"duplicates", l_statistics.m_duplicates},
			  {"out_of_order", l_statistics.m_out_of_order},
			  {"lost", l_statistics.m_lost},
			  {"rejected", l_statistics.m_rejected},
			  {"inbox_overflow", l_statistics.m_inbox_overflow},
			  {"outbox_overflow", l_statistics.m_outbox_overflow},
			  {"forwarded", l_statistics.m_forwarded},
			  {"unknown_destination", l_statistics.m_unknown_destination},
			  {"stale_control", l_statistics.m_stale_control},
			  {"migrations_completed", l_statistics.m_migrations_completed},
			  {"migrations_failed", l_statistics.m_migrations_failed},
			  {"migrations_unconfirmed", l_statistics.m_migrations_unconfirmed}}}};
}

cam::json cam::Admin::types(const std::vector<std::string>& p_types) {
	return {{KEY, VERSION}, {"op", "types"}, {"types", p_types}};
}

cam::json cam::Admin::added(const Agent& p_agent) {
	json l_answer = summary(p_agent);
	l_answer[KEY] = VERSION;
	l_answer["op"] = "add";
	return l_answer;
}

cam::json cam::Admin::done(const std::string& p_operation, const json& p_request) {
	json l_answer = {{KEY, VERSION}, {"op", p_operation}};
	for (const char* l_key: {"id", "to", "name"}) {
		if (p_request.contains(l_key)) {
			l_answer[l_key] = p_request[l_key];
		}
	}
	return l_answer;
}

cam::json cam::Admin::agents(const std::vector<AgentPointer>& p_agents, const bool p_with_observables) {
	json l_list = json::array();
	for (const AgentPointer& l_agent: p_agents) {
		json l_row = summary(*l_agent);
		if (p_with_observables) {
			l_row["observables"] = observables_of(*l_agent);
		}
		l_list.push_back(std::move(l_row));
	}
	return {{KEY, VERSION}, {"op", "agents"}, {"agents", std::move(l_list)}};
}

cam::json cam::Admin::agent(const Agent& p_agent) {
	json l_answer = summary(p_agent);
	l_answer[KEY] = VERSION;
	l_answer["op"] = "agent";
	l_answer["observables"] = observables_of(p_agent);
	// save_state() is the code of the agent: what it throws becomes the error of the answer, the rest stays
	try {
		l_answer["saved_state"] = p_agent.save_state();
	} catch (const std::exception& p_exception) {
		l_answer["saved_state"] = nullptr;
		l_answer["error"] = std::string("save_state failed: ") + p_exception.what();
	} catch (...) {
		l_answer["saved_state"] = nullptr;
		l_answer["error"] = "save_state failed";
	}
	return l_answer;
}

cam::json cam::Admin::error(const std::string& p_operation, const std::string& p_message) {
	json l_answer = {{KEY, VERSION}, {"error", p_message}};
	if (!p_operation.empty()) {
		l_answer["op"] = p_operation;
	}
	return l_answer;
}

const char* cam::Admin::state_of(const Agent& p_agent) {
	if (p_agent.is_dead()) {
		return "dead";
	}
	return p_agent.is_in_transit() ? "transit" : "alive";
}

cam::json cam::Admin::observables_of(const Agent& p_agent) {
	return p_agent.shown();
}

cam::json cam::Admin::summary(const Agent& p_agent) {
	const auto l_type = AgentTypes::name_of(std::type_index(typeid(p_agent)));
	return {{"id", p_agent.id().str()},
			{"name", p_agent.name()},
			{"type", l_type ? json(*l_type) : json(nullptr)},
			{"state", state_of(p_agent)}};
}
