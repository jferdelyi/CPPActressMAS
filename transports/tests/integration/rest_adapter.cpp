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

// The REST adapter (docs/ADAPTERS.md) on 127.0.0.1, a client of cpp-httplib playing the bus: it pushes to an agent,
// asks it and reads what it set, asks the administration service through a route with the payload alone, and meets the
// limits (no reply in time, no agent of the name, a body too large, a port taken, the adapter detached). The agents
// write to a Recorder and never assert.

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <httplib.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/rest/RestAdapter.h>

#include "MemoryAdapter.hpp"
#include "Recorder.hpp"
#include "wait_until.hpp"

namespace {

	using namespace std::chrono_literals;

	cam::test::Recorder g_recorder;

	// Keeps what is pushed to it, answers its state, and lowers the setpoint of a station that draws more than 40 kW.
	struct Supervisor final : cam::Agent {
		explicit Supervisor(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer& p_message) override {
			if (p_message->kind() != cam::ContentKind::Json) {
				g_recorder.record("text:" + p_message->to_string());
				return;
			}
			const cam::json& l_content = p_message->as_json();
			const std::string l_path = l_content.value("path", std::string());
			if (l_path.ends_with("/power")) {
				g_recorder.record("power:" + l_content["payload"].dump());
				if (l_content["payload"].is_number() && l_content["payload"].get<double>() > 40.0) {
					(void) send_by_name("web", cam::json{{"path", "/v1/stations/07/setpoint"}, {"payload", 32}});
				}
			} else if (l_path.ends_with("/state")) {
				(void) send(p_message->sender(), cam::json{{"state", "supervised"}, {"asked", l_content["payload"]}});
			} else if (l_path.ends_with("/echo")) {
				(void) send(p_message->sender(), "echo:" + l_content["payload"].dump());
			}
		}
	};

	// Never answers.
	struct Mute final : cam::Agent {
		explicit Mute(const std::string& p_name) : Agent(p_name) {}
		void action(const cam::MessagePointer&) override {}
	};

	// What the outside may ask
	void open_requests(cam::Environment& p_site) {
		p_site.answer_by("supervisor", "supervisor");
		p_site.answer_by("mute", "mute");
	}

	// Runs an environment in a thread; stops it and waits for its end when the test case ends, passed or failed.
	struct Started {
		explicit Started(cam::Environment& p_environment) :
				m_environment(p_environment),
				m_thread(&cam::Environment::start, &p_environment) {}
		Started(const Started&) = delete;
		Started& operator=(const Started&) = delete;
		~Started() {
			m_environment.stop();
			m_thread.join();
		}
		cam::Environment& m_environment;
		std::thread m_thread;
	};

	cam::EnvironmentConfig site() {
		return {.m_mode = cam::Mode::Parallel, .m_stop_if_empty = false};
	}

	cam::RestAdapterConfig web(const std::uint16_t p_port = 0) {
		return {.m_port = p_port,
				.m_push = {{"/v1/stations/:id/power", "supervisor"},
						   {"/v1/notes", "supervisor", true},
						   {"/v1/data.json", "supervisor", true}},
				.m_ask = {{"/v1/site/state", "supervisor"},
						  {"/v1/site/echo", "supervisor"},
						  {"/v1/site/mute", "mute"},
						  {"/v1/site/nobody", "nobody"},
						  {"/v1/cam-admin", "cam-admin", true}},
				.m_ask_timeout = 500ms};
	}

} // namespace

TEST_CASE("the bus pushes to an agent, asks it, and reads the value the agent set") {
	g_recorder.clear();
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	const auto l_web = std::make_shared<cam::RestAdapter>("web", web());
	REQUIRE(l_site.attach(l_web));
	REQUIRE(l_web->port() != 0);
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());

	// Push: the agent receives the path and the payload, read as JSON, or a text
	const auto l_pushed = l_client.Post("/v1/stations/07/power", "48.5", "application/json");
	REQUIRE(l_pushed);
	CHECK(l_pushed->status == 202);
	REQUIRE(l_client.Post("/v1/notes", "hello", "text/plain"));
	CHECK(cam::test::wait_until([] { return g_recorder.contains("power:48.5") && g_recorder.contains("text:hello"); },
								5s));

	// Act: the agent set the value of a path, read by a GET; nothing there before
	CHECK(cam::test::wait_until(
		[&l_client] {
			const auto l_read = l_client.Get("/v1/stations/07/setpoint");
			return l_read && l_read->status == 200 && l_read->body == "32";
		},
		5s));
	const auto l_nothing = l_client.Get("/v1/stations/08/setpoint");
	REQUIRE(l_nothing);
	CHECK(l_nothing->status == 404);

	// Ask: by POST with a body, by GET with parameters; the reply of the agent is the answer
	const auto l_posted = l_client.Post("/v1/site/state", R"({"q": "all"})", "application/json");
	REQUIRE(l_posted);
	CHECK(l_posted->status == 200);
	CHECK(l_posted->get_header_value("Content-Type") == "application/json");
	CHECK(cam::json::parse(l_posted->body) == cam::json{{"state", "supervised"}, {"asked", {{"q", "all"}}}});
	const auto l_got = l_client.Get("/v1/site/echo?unit=kW");
	REQUIRE(l_got);
	CHECK(l_got->status == 200);
	CHECK(l_got->get_header_value("Content-Type") == "text/plain");
	CHECK(l_got->body == R"(echo:{"unit":"kW"})");

	const cam::RestAdapterStatistics l_statistics = l_web->statistics();
	CHECK(l_statistics.m_pushed == 2);
	CHECK(l_statistics.m_asked == 2);
	CHECK(l_statistics.m_answered == 2);
	CHECK(l_statistics.m_set == 1);
	CHECK(l_statistics.m_read >= 1);
}

TEST_CASE("the bus asks the administration service through a route with the payload alone") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	const auto l_web = std::make_shared<cam::RestAdapter>("web", web());
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	const auto l_agents = l_client.Post("/v1/cam-admin", R"({"cam-admin": 1, "op": "agents"})", "application/json");
	REQUIRE(l_agents);
	CHECK(l_agents->status == 200);
	const cam::json l_answer = cam::json::parse(l_agents->body);
	REQUIRE(l_answer.contains("agents"));
	REQUIRE(l_answer["agents"].size() == 1);
	CHECK(l_answer["agents"][0]["name"] == "supervisor");
	const auto l_environment =
		l_client.Post("/v1/cam-admin", R"({"cam-admin": 1, "op": "environment"})", "application/json");
	REQUIRE(l_environment);
	CHECK(cam::json::parse(l_environment->body)["id"] == l_site.id());
}

TEST_CASE("with a token, a request without it or with another one gets 401 and reaches no agent") {
	g_recorder.clear();
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	cam::RestAdapterConfig l_config = web();
	l_config.m_token = "s3cret-token";
	const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	const auto l_push = [&l_client](const httplib::Headers& p_headers, const std::string& p_body = "12") {
		const auto l_answer = l_client.Post("/v1/stations/07/power", p_headers, p_body, "application/json");
		REQUIRE(l_answer);
		CHECK(l_answer->get_header_value("WWW-Authenticate") == (l_answer->status == 401 ? "Bearer" : ""));
		return l_answer->status;
	};
	CHECK(l_push({}) == 401);
	// One character wrong, at each place; too short, too long; the scheme alone, another one, none
	for (std::size_t i = 0; i < l_config.m_token.size(); i++) {
		std::string l_wrong = l_config.m_token;
		l_wrong[i] = '#';
		CHECK(l_push({{"Authorization", "Bearer " + l_wrong}}) == 401);
	}
	for (const char* l_header: {"Bearer s3cret-toke", "Bearer s3cret-tokens", "Bearer", "Basic s3cret-token",
								"Basics s3cret-token", "s3cret-token"}) {
		CAPTURE(l_header);
		CHECK(l_push({{"Authorization", l_header}}) == 401);
	}
	// Refused without its body being read: 401, not 413
	CHECK(l_push({}, std::string(l_config.m_max_body + 1, ' ')) == 401);
	// Any path: a value, the administration channel, a path that is nothing
	for (const char* l_path: {"/v1/stations/07/setpoint", "/v1/cam-admin", "/v1/nothing"}) {
		const auto l_read = l_client.Get(l_path);
		REQUIRE(l_read);
		CHECK(l_read->status == 401);
	}
	const std::uint64_t l_refused = l_web->statistics().m_refused;
	CHECK(l_refused == 1 + l_config.m_token.size() + 6 + 1 + 3);
	CHECK(l_web->statistics().m_pushed == 0);
	CHECK(l_push({{"Authorization", "Bearer s3cret-token"}}) == 202);
	CHECK(l_push({{"Authorization", "bearer s3cret-token"}}) == 202);  // the scheme has no case
	// The token is enough: a page of another site that has it is served
	CHECK(l_push({{"Authorization", "Bearer s3cret-token"}, {"Origin", "https://example.org"}}) == 202);
	CHECK(l_web->statistics().m_refused == l_refused);
	CHECK(cam::test::wait_until([] { return g_recorder.entries().size() == 3; }, 5s));
}

TEST_CASE("without a token, listening beyond the machine is refused, unless anyone is allowed") {
	for (const char* l_host: {"0.0.0.0", "", "::", "127.example.org", "192.0.2.1"}) {
		CAPTURE(l_host);
		cam::Environment l_site(site());
		open_requests(l_site);
		cam::RestAdapterConfig l_config = web();
		l_config.m_host = l_host;
		const auto l_attached = l_site.attach(std::make_shared<cam::RestAdapter>("web", l_config));
		REQUIRE_FALSE(l_attached);
		CHECK(l_attached.error().m_code == cam::ErrorCode::InvalidConfiguration);
	}
	for (const char* l_host: {"localhost", "127.0.0.1"}) {
		CAPTURE(l_host);
		cam::Environment l_site(site());
		open_requests(l_site);
		cam::RestAdapterConfig l_config = web();
		l_config.m_host = l_host;
		CHECK(l_site.attach(std::make_shared<cam::RestAdapter>("web", l_config)));
	}
	for (const bool l_token: {true, false}) {
		cam::Environment l_site(site());
		open_requests(l_site);
		cam::RestAdapterConfig l_config = web();
		l_config.m_host = "0.0.0.0";
		l_config.m_token = l_token ? "s3cret-token" : "";
		l_config.m_allow_anonymous = !l_token;
		const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
		REQUIRE(l_site.attach(l_web));
		httplib::Client l_client("127.0.0.1", l_web->port());
		const auto l_read = l_client.Get("/v1/anything", httplib::Headers{{"Host", "site.example.org"}});
		REQUIRE(l_read);
		CHECK(l_read->status == (l_token ? 401 : 404));
	}
}

TEST_CASE("without a token, the page of another site gets 403, a program and a page of the machine are served") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	const auto l_web = std::make_shared<cam::RestAdapter>("web", web());
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	const auto l_push = [&l_client](const httplib::Headers& p_headers) {
		const auto l_answer = l_client.Post("/v1/notes", p_headers, "hello", "text/plain");
		REQUIRE(l_answer);
		return l_answer->status;
	};
	const std::vector<httplib::Headers> l_elsewhere{
		{{"Origin", "https://example.org"}},
		{{"Origin", "https://localhost.example.org:8080"}},
		{{"Origin", "http://127.example.org"}},
		{{"Origin", "null"}},  // a page without an origin: a file, a frame kept apart
		{{"Host", "example.org"}},  // a name of another site, pointed to this machine
		{{"Host", "127.0.0.1.example.org:8080"}},
		{{"Sec-Fetch-Site", "cross-site"}}};
	for (const auto& l_headers: l_elsewhere) {
		CAPTURE(l_headers.begin()->first);
		CAPTURE(l_headers.begin()->second);
		CHECK(l_push(l_headers) == 403);
	}
	CHECK(l_web->statistics().m_refused == l_elsewhere.size());
	CHECK(l_web->statistics().m_pushed == 0);
	const std::vector<httplib::Headers> l_here{{},
											   {{"Origin", "http://localhost:3000"}, {"Sec-Fetch-Site", "cross-site"}},
											   {{"Origin", "http://127.0.0.1:8080"}},
											   {{"Origin", "http://[::1]:8080"}},
											   {{"Host", "LOCALHOST:8080"}},
											   {{"Host", "[::1]:8080"}},
											   {{"Host", "[::1]"}},
											   {{"Sec-Fetch-Site", "same-origin"}},
											   {{"Sec-Fetch-Site", "none"}}};
	for (const auto& l_headers: l_here) {
		CHECK(l_push(l_headers) == 202);
	}
	CHECK(l_web->statistics().m_refused == l_elsewhere.size());
}

TEST_CASE("a question without a reply, to no agent, or too large, and a path without route, get their status") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	l_site.add<Mute>("mute");
	cam::RestAdapterConfig l_config = web();
	l_config.m_max_body = 64;
	const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	const auto l_mute = l_client.Post("/v1/site/mute", "{}", "application/json");
	REQUIRE(l_mute);
	CHECK(l_mute->status == 504);
	const auto l_nobody = l_client.Post("/v1/site/nobody", "{}", "application/json");
	REQUIRE(l_nobody);
	CHECK(l_nobody->status == 404);  // the environment knows every agent: no agent of that name, said at once
	const auto l_large = l_client.Post("/v1/site/state", std::string(200, 'x'), "text/plain");
	REQUIRE(l_large);
	CHECK(l_large->status == 413);
	const auto l_unknown = l_client.Post("/v1/elsewhere", "{}", "application/json");
	REQUIRE(l_unknown);
	CHECK(l_unknown->status == 404);
	// A path is compared as it is written: its dot is not any character
	const auto l_dot = l_client.Post("/v1/dataXjson", "{}", "application/json");
	REQUIRE(l_dot);
	CHECK(l_dot->status == 404);
	const auto l_exact = l_client.Post("/v1/data.json", "{}", "application/json");
	REQUIRE(l_exact);
	CHECK(l_exact->status == 202);
	CHECK(l_web->statistics().m_unanswered == 2);
}

TEST_CASE("offline, a push to a request nobody answers is refused with 404 and counted") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	cam::RestAdapterConfig l_config = web();
	l_config.m_push.push_back({"/v1/nobody", "nobody"});
	const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	const auto l_pushed = l_client.Post("/v1/nobody", "{}", "application/json");
	REQUIRE(l_pushed);
	CHECK(l_pushed->status == 404);
	CHECK(l_web->statistics().m_refused == 1);
	CHECK(l_web->statistics().m_pushed == 0);
}

TEST_CASE("a method that a path does not take gets 405 and the methods it takes; a path that is nothing gets 404") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Supervisor>("supervisor");
	const auto l_web = std::make_shared<cam::RestAdapter>("web", web());
	const auto l_id = l_site.attach(l_web);
	REQUIRE(l_id);
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	// A value set on a path that is no route: read by a GET
	const auto l_order = std::make_shared<const cam::json>(cam::json{{"path", "/v1/limit"}, {"payload", 40}});
	REQUIRE(l_site.send(cam::AgentId::generate(), l_id.value(), l_order));
	REQUIRE(cam::test::wait_until(
		[&l_client] {
			const auto l_read = l_client.Get("/v1/limit");
			return l_read && l_read->status == 200;
		},
		5s));
	const auto l_check = [&l_client](const char* p_method, const std::string& p_path, const int p_status,
									 const std::string& p_allow) {
		httplib::Request l_request;
		l_request.method = p_method;
		l_request.path = p_path;
		const auto l_answer = l_client.send(l_request);
		REQUIRE(l_answer);
		CHECK(l_answer->status == p_status);
		CHECK(l_answer->get_header_value("Allow") == p_allow);
	};
	l_check("PUT", "/v1/limit", 405, "GET");
	l_check("POST", "/v1/limit", 405, "GET");
	l_check("DELETE", "/v1/notes", 405, "POST");
	l_check("PATCH", "/v1/stations/07/power", 405, "POST");
	l_check("DELETE", "/v1/site/state", 405, "GET, POST");
	l_check("OPTIONS", "/v1/site/state", 405, "GET, POST");
	l_check("PUT", "/v1/nothing", 404, "");
	l_check("POST", "/v1/nothing", 404, "");
}

TEST_CASE("a request beyond the queue of the server is turned away and counted") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Mute>("mute");
	cam::RestAdapterConfig l_config = web();
	l_config.m_threads = 1;
	l_config.m_max_queued = 1;
	l_config.m_ask_timeout = 1500ms;
	const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	const std::uint16_t l_port = l_web->port();
	const auto l_ask_mute = [l_port] {
		httplib::Client l_client("127.0.0.1", l_port);
		(void) l_client.Post("/v1/site/mute", "{}", "application/json");
	};
	// The thread of the server waits for the mute agent, a second request waits in the queue, a third is turned away
	std::thread l_held(l_ask_mute);
	REQUIRE(cam::test::wait_until([&l_web] { return l_web->statistics().m_asked == 1; }, 5s));
	std::thread l_queued(l_ask_mute);
	std::this_thread::sleep_for(300ms);  // accepted and queued: nothing tells it
	httplib::Client l_client("127.0.0.1", l_port);
	const auto l_turned_away = l_client.Post("/v1/site/mute", "{}", "application/json");
	CHECK_FALSE(l_turned_away);
	CHECK(cam::test::wait_until([&l_web] { return l_web->statistics().m_refused == 1; }, 5s));
	l_held.join();
	l_queued.join();
}

TEST_CASE("an adapter already open is refused by another environment, and goes on serving the first") {
	cam::Environment l_site(site());
	open_requests(l_site);
	cam::Environment l_other(site());
	const auto l_web = std::make_shared<cam::RestAdapter>("web", web());
	REQUIRE(l_site.attach(l_web));
	const std::uint16_t l_port = l_web->port();
	const auto l_again = l_other.attach(l_web);
	REQUIRE_FALSE(l_again);
	CHECK(l_again.error().m_code == cam::ErrorCode::AlreadyConnected);
	CHECK(l_web->port() == l_port);
	httplib::Client l_client("127.0.0.1", l_port);
	CHECK(l_client.Get("/v1/anything"));
}

TEST_CASE("a port taken by another server is refused, and a detached adapter no longer listens") {
	cam::Environment l_site(site());
	open_requests(l_site);
	const auto l_first = std::make_shared<cam::RestAdapter>("first", web());
	REQUIRE(l_site.attach(l_first));
	const std::uint16_t l_port = l_first->port();
	const auto l_second = l_site.attach(std::make_shared<cam::RestAdapter>("second", web(l_port)));
	REQUIRE_FALSE(l_second);
	CHECK(l_second.error().m_code == cam::ErrorCode::TransportFailure);
	{
		const Started l_started(l_site);
		httplib::Client l_client("127.0.0.1", l_port);
		REQUIRE(l_client.Get("/v1/anything"));
		REQUIRE(l_site.detach("first"));
		CHECK(l_first->port() == 0);
		httplib::Client l_after("127.0.0.1", l_port);
		l_after.set_connection_timeout(1s);
		CHECK_FALSE(l_after.Get("/v1/anything"));
	}
}

TEST_CASE("a question in progress when the adapter is detached ends at once") {
	cam::Environment l_site(site());
	open_requests(l_site);
	l_site.add<Mute>("mute");
	cam::RestAdapterConfig l_config = web();
	l_config.m_ask_timeout = 10s;
	const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	std::atomic<int> l_status{0};
	std::thread l_asker([&l_status, l_port = l_web->port()] {
		httplib::Client l_client("127.0.0.1", l_port);
		l_client.set_read_timeout(20s);
		if (const auto l_answer = l_client.Post("/v1/site/mute", "{}", "application/json")) {
			l_status = l_answer->status;
		}
	});
	REQUIRE(cam::test::wait_until([&l_web] { return l_web->statistics().m_asked == 1; }, 5s));
	const auto l_begin = std::chrono::steady_clock::now();
	REQUIRE(l_site.detach("web"));
	l_asker.join();
	CHECK(std::chrono::steady_clock::now() - l_begin < 5s);
	CHECK(l_status.load() == 503);
}

TEST_CASE("a question to an environment that stays idle ends at its deadline all the same") {
	// No agent: the environment stays idle, and still ends the request at its deadline
	cam::Environment l_site(site());
	open_requests(l_site);
	REQUIRE(l_site.attach(std::make_shared<cam::test::MemoryAdapter>("silent")));
	cam::RestAdapterConfig l_config = web();
	l_config.m_ask = {{"/v1/silent", "silent"}};
	l_site.answer_by("silent", "silent");
	const auto l_web = std::make_shared<cam::RestAdapter>("web", l_config);
	REQUIRE(l_site.attach(l_web));
	const Started l_started(l_site);
	httplib::Client l_client("127.0.0.1", l_web->port());
	l_client.set_read_timeout(10s);
	const auto l_begin = std::chrono::steady_clock::now();
	const auto l_answer = l_client.Post("/v1/silent", "{}", "application/json");
	REQUIRE(l_answer);
	CHECK(l_answer->status == 504);
	CHECK(std::chrono::steady_clock::now() - l_begin < 5s);
}
