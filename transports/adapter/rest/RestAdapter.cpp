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

#include "RestAdapter.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>

#include <httplib.h>

namespace {

	using cam::ErrorCategory;
	using cam::ErrorCode;
	using cam::make_error;

	// How often a question waiting for its reply looks whether the adapter closes
	constexpr std::chrono::milliseconds POLL{20};

	// A body in JSON when it is JSON, a text otherwise
	cam::json body_value(const std::string& p_body) {
		cam::json l_value = cam::json::parse(p_body, nullptr, false);
		return l_value.is_discarded() ? cam::json(p_body) : l_value;
	}

	// What a request carries: its body, or the parameters of a GET as a JSON object of strings
	cam::json request_payload(const httplib::Request& p_request) {
		if (p_request.method == "GET") {
			cam::json l_parameters = cam::json::object();
			for (const auto& [l_key, l_value]: p_request.params) {
				l_parameters[l_key] = l_value;
			}
			return l_parameters;
		}
		return p_request.body.empty() ? cam::json() : body_value(p_request.body);
	}

	// A value in an answer: a string as text, any other value as compact JSON
	void set_value(httplib::Response& p_response, const cam::json& p_value) {
		if (p_value.is_string()) {
			p_response.set_content(p_value.get<std::string>(), "text/plain");
		} else {
			p_response.set_content(p_value.dump(), "application/json");
		}
	}

	// Answers with a status and a JSON body {"error": ...}
	void set_error(httplib::Response& p_response, const int p_status, const std::string& p_error) {
		p_response.status = p_status;
		p_response.set_content(cam::json{{"error", p_error}}.dump(), "application/json");
	}

	// Answers 405 with the methods the path takes
	void set_not_allowed(httplib::Response& p_response, const std::string& p_allow) {
		p_response.set_header("Allow", p_allow);
		set_error(p_response, 405, "method not allowed, allowed: " + p_allow);
	}

	// A path without :name segments is compared as it is written, whatever characters it holds
	std::string literal_pattern(const std::string& p_path) {
		if (p_path.find("/:") != std::string::npos) {
			return p_path;
		}
		std::string l_pattern;
		for (const char l_char: p_path) {
			if (std::string_view(".^$|()[]{}*+?\\").find(l_char) != std::string_view::npos) {
				l_pattern += '\\';
			}
			l_pattern += l_char;
		}
		return l_pattern;
	}

	// The status of a push or a question the environment could not serve
	int status_of(const ErrorCode p_code) {
		switch (p_code) {
			case ErrorCode::UnknownDestination: return 404;
			case ErrorCode::Timeout: return 504;
			case ErrorCode::Cancelled:
			case ErrorCode::NotConnected: return 503;
			default: return 502;
		}
	}

	// True for a name or an address that only the machine has: localhost, 127.x.x.x, ::1, with or without brackets
	bool is_local(std::string p_host) {
		std::transform(p_host.begin(), p_host.end(), p_host.begin(),
					   [](const unsigned char p_char) { return static_cast<char>(std::tolower(p_char)); });
		// 127.example.org is a name, which anyone may own: digits and dots only
		return p_host == "localhost" || p_host == "::1" || p_host == "[::1]" ||
			   (p_host.starts_with("127.") && p_host.find_first_not_of("0123456789.") == std::string::npos);
	}

	// The host of a Host header, or of an origin once its scheme is off: "name:port", "[address]:port"
	std::string host_of(const std::string& p_authority) {
		const auto l_colon = p_authority.rfind(':');
		const auto l_bracket = p_authority.rfind(']');
		const bool l_port = l_colon != std::string::npos && (l_bracket == std::string::npos || l_bracket < l_colon);
		return l_port ? p_authority.substr(0, l_colon) : p_authority;
	}

	// True for a request that the page of another site makes in a browser of the machine: its origin is not of the
	// machine; or the browser says it comes from another site; or it asks for a name that is not of the machine, which
	// another site may have pointed to it. A program sends none of the three
	// With the certificates of its clients, any name will do: a browser checks that the certificate shown is of that name
	bool is_from_another_site(const httplib::Request& p_request, const bool p_any_name) {
		const std::string l_name = host_of(p_request.get_header_value("Host"));
		if (!p_any_name && p_request.has_header("Host") && !is_local(l_name)) {
			return true;
		}
		if (p_request.has_header("Origin")) {
			const std::string l_origin = p_request.get_header_value("Origin");
			const auto l_scheme = l_origin.find("://");
			if (l_scheme == std::string::npos) {
				return true;
			}
			const std::string l_from = host_of(l_origin.substr(l_scheme + 3));
			return !is_local(l_from) && !(p_any_name && l_from == l_name);
		}
		return p_request.get_header_value("Sec-Fetch-Site") == "cross-site";
	}

	// True if a request carries the token; the time taken does not tell how much of it is right
	bool has_token(const httplib::Request& p_request, const std::string& p_token) {
		const std::string l_header = p_request.get_header_value("Authorization");
		constexpr std::string_view l_scheme = "bearer ";
		if (l_header.size() != l_scheme.size() + p_token.size()) {
			return false;
		}
		const bool l_bearer =
			std::equal(l_scheme.begin(), l_scheme.end(), l_header.begin(), [](const char p_left, const char p_right) {
				return p_left == static_cast<char>(std::tolower(static_cast<unsigned char>(p_right)));
			});
		unsigned int l_difference = 0;
		for (std::size_t i = 0; i < p_token.size(); i++) {
			l_difference |= static_cast<unsigned int>(static_cast<unsigned char>(p_token[i])) ^
							static_cast<unsigned int>(static_cast<unsigned char>(l_header[l_scheme.size() + i]));
		}
		return l_bearer && l_difference == 0;
	}

	// The server of a configuration: HTTPS with a certificate, HTTP without; an error rather than HTTP when a certificate
	// is asked and cannot be used
	cam::Result<std::unique_ptr<httplib::Server>> make_server(const cam::RestAdapterConfig& p_config) {
		if (p_config.m_certificate_file.empty() && p_config.m_key_file.empty() && p_config.m_client_ca_file.empty()) {
			return std::make_unique<httplib::Server>();
		}
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
		if (p_config.m_certificate_file.empty() || p_config.m_key_file.empty()) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
							  "HTTPS needs m_certificate_file and m_key_file");
		}
		for (const std::string* l_file:
			 {&p_config.m_certificate_file, &p_config.m_key_file, &p_config.m_client_ca_file}) {
			if (!l_file->empty() && !std::ifstream(*l_file)) {
				return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration, "cannot read " + *l_file);
			}
		}
		auto l_server = std::make_unique<httplib::SSLServer>(
			p_config.m_certificate_file.c_str(), p_config.m_key_file.c_str(),
			p_config.m_client_ca_file.empty() ? nullptr : p_config.m_client_ca_file.c_str());
		if (!l_server->is_valid()) {
			return make_error(ErrorCategory::State, ErrorCode::InvalidConfiguration,
							  "HTTPS cannot use " + p_config.m_certificate_file + " with " + p_config.m_key_file +
								  (p_config.m_client_ca_file.empty() ? "" : " and " + p_config.m_client_ca_file));
		}
		return std::unique_ptr<httplib::Server>(std::move(l_server));
#else
		return make_error(ErrorCategory::State, ErrorCode::NotSupported,
						  "this build of the REST adapter has no HTTPS (CAM_ADAPTER_REST_TLS, OpenSSL 3 or later)");
#endif
	}

} // namespace

struct cam::RestAdapter::Server {
	RestAdapter& m_adapter;
	std::unique_ptr<httplib::Server> m_http;
	std::thread m_listen;
	std::atomic<bool> m_stopping{false};

	std::mutex m_values_mutex;
	std::map<std::string, cam::json> m_values;

	Server(RestAdapter& p_adapter, std::unique_ptr<httplib::Server> p_http) :
			m_adapter(p_adapter),
			m_http(std::move(p_http)) {}

	// The socket, the threads and the bounds of the server
	void configure() {
		// One server on a port: no SO_REUSEPORT, which would share it with another server in silence
		m_http->set_socket_options([](const socket_t p_socket) {
#ifdef _WIN32
			(void) httplib::set_socket_opt(p_socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
			(void) httplib::set_socket_opt(p_socket, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
		});
		const RestAdapterConfig& l_config = m_adapter.m_config;
		m_http->set_payload_max_length(l_config.m_max_body);
		const std::size_t l_threads = l_config.m_threads > 0 ? l_config.m_threads : 1;
		const std::size_t l_queued = l_config.m_max_queued;
		m_http->new_task_queue = [l_threads, l_queued] { return new httplib::ThreadPool(l_threads, 0, l_queued); };
		// A request beyond the queue: its connection closed by the server, which says so here
		m_http->set_error_logger([this](const httplib::Error& p_error, const httplib::Request*) {
			if (p_error == httplib::Error::ResourceExhaustion) {
				m_adapter.m_refused.fetch_add(1);
			}
		});
	}

	// Who may ask, before any route and before the body is read
	void guard() {
		m_http->set_pre_routing_handler([this](const httplib::Request& p_request, httplib::Response& p_response) {
			const RestAdapterConfig& l_config = m_adapter.m_config;
			if (!l_config.m_token.empty()) {
				if (has_token(p_request, l_config.m_token)) {
					return httplib::Server::HandlerResponse::Unhandled;
				}
				p_response.set_header("WWW-Authenticate", "Bearer");
				set_error(p_response, 401, "the token is missing or wrong (Authorization: Bearer <token>)");
			} else if (!l_config.m_allow_anonymous &&
					   is_from_another_site(p_request, !l_config.m_client_ca_file.empty())) {
				set_error(p_response, 403,
						  "a request from the page of another site, or for another name than this machine: "
						  "set m_token, or m_allow_anonymous");
			} else {
				return httplib::Server::HandlerResponse::Unhandled;
			}
			m_adapter.m_refused.fetch_add(1);
			return httplib::Server::HandlerResponse::Handled;
		});
	}

	// The content of a route: wrapped with its path, or the payload alone (a text stays a text)
	static MessageContent content_of(const AdapterRoute& p_route, const httplib::Request& p_request) {
		cam::json l_payload = request_payload(p_request);
		if (p_route.m_payload_only) {
			return l_payload.is_string() ? MessageContent(l_payload.get<std::string>())
										 : MessageContent(std::make_shared<const cam::json>(std::move(l_payload)));
		}
		return MessageContent(
			std::make_shared<const cam::json>(cam::json{{"path", p_request.path}, {"payload", std::move(l_payload)}}));
	}

	// The bus asks: a request holds a thread until the reply, its deadline, or the close of the adapter
	void ask(const AdapterRoute& p_route, const httplib::Request& p_request, httplib::Response& p_response) {
		AdapterContext* const l_context = m_adapter.m_context.load();
		if (!l_context) {
			set_error(p_response, 503, "the adapter is closing");
			return;
		}
		auto l_reply = l_context->ask(p_route.m_request, content_of(p_route, p_request),
									  m_adapter.m_config.m_ask_timeout, p_route.m_environment);
		m_adapter.m_asked.fetch_add(1);
		// The reply comes by the deadline of the request; a close does not wait for it
		while (l_reply.wait_for(POLL) != std::future_status::ready) {
			if (m_stopping.load()) {
				m_adapter.m_unanswered.fetch_add(1);
				set_error(p_response, 503, "the adapter is closing");
				return;
			}
		}
		const auto l_result = l_reply.get();
		if (!l_result) {
			m_adapter.m_unanswered.fetch_add(1);
			set_error(p_response, status_of(l_result.error().m_code), l_result.error().m_message);
			return;
		}
		const Message& l_message = *l_result.value();
		if (l_message.kind() == ContentKind::Json) {
			p_response.set_content(l_message.as_json().dump(), "application/json");
		} else {
			p_response.set_content(l_message.to_string(), "text/plain");
		}
		m_adapter.m_answered.fetch_add(1);
	}

	// The bus pushes
	void push(const AdapterRoute& p_route, const httplib::Request& p_request, httplib::Response& p_response) {
		AdapterContext* const l_context = m_adapter.m_context.load();
		if (!l_context) {
			set_error(p_response, 503, "the adapter is closing");
			return;
		}
		if (const auto l_sent =
				l_context->tell(p_route.m_request, content_of(p_route, p_request), p_route.m_environment);
			!l_sent) {
			m_adapter.m_refused.fetch_add(1);
			set_error(p_response, status_of(l_sent.error().m_code), l_sent.error().m_message);
			return;
		}
		m_adapter.m_pushed.fetch_add(1);
		p_response.status = 202;
	}

	// What the agents set: the value of a path, read by a GET
	void read(const httplib::Request& p_request, httplib::Response& p_response) {
		std::optional<cam::json> l_value;
		{
			const std::lock_guard<std::mutex> l_lock(m_values_mutex);
			if (const auto l_it = m_values.find(p_request.path); l_it != m_values.end()) {
				l_value = l_it->second;
			}
		}
		if (!l_value) {
			set_error(p_response, 404, "nothing at " + p_request.path);
			return;
		}
		m_adapter.m_read.fetch_add(1);
		set_value(p_response, *l_value);
	}

	bool has_value(const std::string& p_path) {
		const std::lock_guard<std::mutex> l_lock(m_values_mutex);
		return m_values.contains(p_path);
	}

	// The routes of the configuration, then the values
	void serve() {
		for (const AdapterRoute& l_route: m_adapter.m_config.m_ask) {
			const httplib::Server::Handler l_ask = [this, l_route = l_route](const httplib::Request& p_request,
																			 httplib::Response& p_response) {
				ask(l_route, p_request, p_response);
			};
			const std::string l_pattern = literal_pattern(l_route.m_pattern);
			m_http->Get(l_pattern, l_ask);
			m_http->Post(l_pattern, l_ask);
		}
		for (const AdapterRoute& l_route: m_adapter.m_config.m_push) {
			m_http->Post(literal_pattern(l_route.m_pattern),
						 [this, l_route = l_route](const httplib::Request& p_request, httplib::Response& p_response) {
							 push(l_route, p_request, p_response);
						 });
		}
		m_http->Get(R"(/.*)", [this](const httplib::Request& p_request, httplib::Response& p_response) {
			read(p_request, p_response);
		});
	}

	// A method that no route takes
	void on_other_methods(const std::string& p_pattern, const httplib::Server::Handler& p_handler) {
		m_http->Put(p_pattern, p_handler);
		m_http->Delete(p_pattern, p_handler);
		m_http->Patch(p_pattern, p_handler);
		m_http->Options(p_pattern, p_handler);
	}

	// A method that a path does not take: 405 and the methods it takes, where the path is a route or holds a value
	// (a GET, or a HEAD, reads a value on any path); 404 where it is neither. After the routes, which come first
	void refuse_the_rest() {
		for (const AdapterRoute& l_route: m_adapter.m_config.m_ask) {
			on_other_methods(literal_pattern(l_route.m_pattern),
							 [](const httplib::Request&, httplib::Response& p_response) {
								 set_not_allowed(p_response, "GET, POST");
							 });
		}
		for (const AdapterRoute& l_route: m_adapter.m_config.m_push) {
			on_other_methods(literal_pattern(l_route.m_pattern),
							 [this](const httplib::Request& p_request, httplib::Response& p_response) {
								 set_not_allowed(p_response, has_value(p_request.path) ? "GET, POST" : "POST");
							 });
		}
		const httplib::Server::Handler l_elsewhere = [this](const httplib::Request& p_request,
															httplib::Response& p_response) {
			if (has_value(p_request.path)) {
				set_not_allowed(p_response, "GET");
			} else {
				set_error(p_response, 404, "nothing at " + p_request.path);
			}
		};
		m_http->Post(R"(/.*)", l_elsewhere);
		on_other_methods(R"(/.*)", l_elsewhere);
	}
};

cam::RestAdapter::RestAdapter(std::string p_name, RestAdapterConfig p_config) :
		m_name(std::move(p_name)),
		m_config(std::move(p_config)) {}

cam::RestAdapter::~RestAdapter() {
	shutdown();
}

const std::string& cam::RestAdapter::name() const {
	return m_name;
}

cam::Result<void> cam::RestAdapter::open(AdapterContext& p_context) {
	if (m_server) {
		return make_error(ErrorCategory::State, ErrorCode::AlreadyConnected, "REST adapter already open");
	}
	if (m_config.m_token.empty() && m_config.m_client_ca_file.empty() && !m_config.m_allow_anonymous &&
		!is_local(m_config.m_host)) {
		return make_error(
			ErrorCategory::State, ErrorCode::InvalidConfiguration,
			"listening on " + m_config.m_host +
				" opens the adapter beyond this machine: set m_client_ca_file, m_token, or m_allow_anonymous");
	}
	auto l_made = make_server(m_config);
	if (!l_made) {
		return l_made.error();
	}
	m_server = std::make_unique<Server>(*this, std::move(l_made.value()));
	Server& l_server = *m_server;
	httplib::Server& l_http = *l_server.m_http;
	l_server.configure();
	l_server.guard();
	l_server.serve();
	l_server.refuse_the_rest();

	// In the table before it listens: the context of a request is there from the first one
	m_context = &p_context;
	const int l_port = m_config.m_port == 0
						   ? l_http.bind_to_any_port(m_config.m_host)
						   : (l_http.bind_to_port(m_config.m_host, m_config.m_port) ? m_config.m_port : -1);
	if (l_port <= 0) {
		shutdown();
		return make_error(ErrorCategory::Transport, ErrorCode::TransportFailure,
						  "cannot listen on " + m_config.m_host + ":" + std::to_string(m_config.m_port));
	}
	m_port = static_cast<std::uint16_t>(l_port);
	l_server.m_listen = std::thread([&l_http] { (void) l_http.listen_after_bind(); });
	l_http.wait_until_ready();
	return {};
}

void cam::RestAdapter::close() {
	shutdown();
}

void cam::RestAdapter::shutdown() {
	if (!m_server) {
		m_context = nullptr;
		return;
	}
	// The questions in progress give up first, then the server waits for its requests to end
	m_server->m_stopping = true;
	m_server->m_http->stop();
	if (m_server->m_listen.joinable()) {
		m_server->m_listen.join();
	}
	m_context = nullptr;
	m_port = 0;
	m_server.reset();
}

void cam::RestAdapter::receive(const MessagePointer& p_message) {
	// {"path": "/...", "payload": ...}, as a JSON value or a JSON text
	cam::json l_order = p_message->kind() == ContentKind::Json
							? p_message->as_json()
							: cam::json::parse(p_message->to_string(), nullptr, false);
	if (!m_server || l_order.is_discarded() || !l_order.is_object() || !l_order.contains("path") ||
		!l_order["path"].is_string() || !l_order["path"].get<std::string>().starts_with('/')) {
		m_refused.fetch_add(1);
		return;
	}
	{
		const std::lock_guard<std::mutex> l_lock(m_server->m_values_mutex);
		m_server->m_values[l_order["path"].get<std::string>()] =
			l_order.contains("payload") ? l_order["payload"] : cam::json();
	}
	m_set.fetch_add(1);
}

std::uint16_t cam::RestAdapter::port() const {
	return m_port.load();
}

cam::RestAdapterStatistics cam::RestAdapter::statistics() const {
	return {m_pushed.load(), m_asked.load(), m_answered.load(), m_unanswered.load(),
			m_set.load(),    m_read.load(),  m_refused.load()};
}
