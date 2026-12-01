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

#include "Admin.h"

#include <exception>
#include <typeindex>

#include "../AgentTypes.h"

std::optional<json> cam::Admin::check(const json& p_request) {
	if (!p_request.is_object()) {
		return error({}, "a request is a JSON object");
	}
	const std::string l_operation = p_request.contains("op") && p_request["op"].is_string() ? p_request["op"].get<std::string>() : std::string();
	if (!p_request.contains(KEY) || !p_request[KEY].is_number_integer()) {
		return error(l_operation, std::string("no \"") + KEY + "\" version");
	}
	if (p_request[KEY].get<int>() != VERSION) {
		return error(l_operation, "version " + std::to_string(p_request[KEY].get<int>()) + " unknown, this environment speaks version " +
								  std::to_string(VERSION));
	}
	if (l_operation != "environment" && l_operation != "agents" && l_operation != "agent") {
		return error(l_operation, l_operation.empty() ? "no \"op\"" : "unknown operation " + l_operation);
	}
	if (l_operation == "agent" && (!p_request.contains("id") || !p_request["id"].is_string())) {
		return error(l_operation, "no agent \"id\"");
	}
	return std::nullopt;
}

std::string cam::Admin::operation(const json& p_request) {
	return p_request["op"].get<std::string>();
}

json cam::Admin::environment(const AdminEnvironment& p_environment) {
	const transport::Statistics& l_statistics = p_environment.m_statistics;
	return {{KEY, VERSION},
			{"op", "environment"},
			{"id", p_environment.m_id},
			{"name", p_environment.m_name},
			{"namespace", p_environment.m_namespace},
			{"node", p_environment.m_node},
			{"mode", p_environment.m_mode},
			{"boundaries", p_environment.m_boundaries},
			{"agents", p_environment.m_agents},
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
			  {"migrations_completed", l_statistics.m_migrations_completed}}}};
}

json cam::Admin::agents(const std::vector<AgentPointer>& p_agents) {
	json l_list = json::array();
	for (const AgentPointer& l_agent: p_agents) {
		l_list.push_back(summary(*l_agent));
	}
	return {{KEY, VERSION}, {"op", "agents"}, {"agents", std::move(l_list)}};
}

json cam::Admin::agent(const Agent& p_agent) {
	json l_answer = summary(p_agent);
	l_answer[KEY] = VERSION;
	l_answer["op"] = "agent";
	json l_observables = json::object();
	if (const ObservablesPointer l_published = p_agent.get_observables()) {
		for (const auto& [l_key, l_value]: *l_published) {
			l_observables[l_key] = l_value;
		}
	}
	l_answer["observables"] = std::move(l_observables);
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

json cam::Admin::error(const std::string& p_operation, const std::string& p_message) {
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

json cam::Admin::summary(const Agent& p_agent) {
	const auto l_type = AgentTypes::name_of(std::type_index(typeid(p_agent)));
	return {{"id", p_agent.get_id().str()},
			{"name", p_agent.get_name()},
			{"type", l_type ? json(*l_type) : json(nullptr)},
			{"state", state_of(p_agent)}};
}
