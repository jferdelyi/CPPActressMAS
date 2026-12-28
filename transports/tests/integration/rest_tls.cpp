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


// The REST adapter with certificates (docs/ADAPTERS.md): who is served, who is refused, and that nothing is ever served in
// clear when a certificate is asked for. The certificates are those of tests/tools/certificates.sh, in the folder that
// CAM_TEST_CERTIFICATES names; the cases that need them say so and end without it.

#include <doctest/doctest.h>

#include <array>
#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include <httplib.h>

#include <CPPActressMAS/Environment.h>
#include <adapter/rest/RestAdapter.h>

#include "environment.hpp"

namespace {

	using namespace std::chrono_literals;

	// Answers "shown" to every question.
	struct Sign final : cam::Agent {
		using Agent::Agent;
		void action(const cam::MessagePointer& p_message) override { (void) send(p_message->sender(), "shown"); }
	};

	// An environment with a sign, its adapter, and its thread for the time of a scope.
	struct Site {
		explicit Site(cam::RestAdapterConfig p_config) :
				m_web(std::make_shared<cam::RestAdapter>("web", std::move(p_config))) {
			m_environment.add<Sign>("sign");
			m_environment.answer_by("sign", "sign");
			m_attached = m_environment.attach(m_web);
			m_thread = std::thread([this] { m_environment.start(); });
		}
		Site(const Site&) = delete;
		Site& operator=(const Site&) = delete;
		~Site() {
			m_environment.stop();
			m_thread.join();
		}

		cam::Environment m_environment{{.m_mode = cam::Mode::Parallel, .m_stop_if_empty = false}};
		std::shared_ptr<cam::RestAdapter> m_web;
		cam::Result<cam::AgentId> m_attached{cam::AgentId{}};
		std::thread m_thread;
	};

	cam::RestAdapterConfig web() {
		return {.m_port = 0, .m_ask = {{"/sign", "sign"}}};
	}

	std::string file(const std::string& p_name) {
		return cam::test::environment_variable("CAM_TEST_CERTIFICATES").value_or("") + "/" + p_name;
	}

	bool without_certificates() {
		if (cam::test::environment_variable("CAM_TEST_CERTIFICATES").value_or("").empty()) {
			MESSAGE("skipped: CAM_TEST_CERTIFICATES names no folder");
			return true;
		}
		return false;
	}

	cam::ErrorCode refusal(const cam::RestAdapterConfig& p_config) {
		cam::Environment l_environment;
		const auto l_attached = l_environment.attach(std::make_shared<cam::RestAdapter>("web", p_config));
		return l_attached ? cam::ErrorCode::None : l_attached.error().m_code;
	}

}  // namespace

#ifdef CPPHTTPLIB_OPENSSL_SUPPORT

namespace {

	cam::RestAdapterConfig secure() {
		cam::RestAdapterConfig l_config = web();
		l_config.m_certificate_file = file("member.crt");
		l_config.m_key_file = file("member.key");
		return l_config;
	}

	// The status a client gets, 0 when it is not served. It trusts an authority, and shows a certificate if one is named.
	int status(const Site& p_site, const std::string& p_authority, const std::string& p_certificate = {},
			   const httplib::Headers& p_headers = {}) {
		const auto l_ask = [&](httplib::SSLClient&& p_client) {
			p_client.set_ca_cert_path(file(p_authority + ".crt"));
			const auto l_answer = p_client.Get("/sign", p_headers);
			return l_answer ? l_answer->status : 0;
		};
		if (p_certificate.empty()) {
			return l_ask(httplib::SSLClient("127.0.0.1", p_site.m_web->port()));
		}
		return l_ask(httplib::SSLClient("127.0.0.1", p_site.m_web->port(), file(p_certificate + ".crt"),
										file(p_certificate + ".key")));
	}

}  // namespace

TEST_CASE("with a certificate, HTTPS serves who trusts its authority, and nothing is served in clear") {
	if (without_certificates()) {
		return;
	}
	const Site l_site(secure());
	REQUIRE(l_site.m_attached);
	CHECK(status(l_site, "ca") == 200);
	CHECK(status(l_site, "other-ca") == 0);  // the client refuses the certificate of the adapter
	httplib::Client l_clear("127.0.0.1", l_site.m_web->port());
	CHECK_FALSE(l_clear.Get("/sign"));
	CHECK(l_site.m_web->statistics().m_asked == 1);
}

TEST_CASE("with the authority of its clients, one without its certificate is refused") {
	if (without_certificates()) {
		return;
	}
	cam::RestAdapterConfig l_config = secure();
	l_config.m_client_ca_file = file("ca.crt");
	const Site l_site(l_config);
	REQUIRE(l_site.m_attached);
	CHECK(status(l_site, "ca", "member") == 200);
	CHECK(status(l_site, "ca", "elsewhere") == 200);  // the authority is what counts, not the name
	CHECK(status(l_site, "ca") == 0);
	CHECK(status(l_site, "ca", "stranger") == 0);
	CHECK(status(l_site, "ca", "expired") == 0);
	CHECK(l_site.m_web->statistics().m_asked == 2);
}

TEST_CASE("a client with its certificate asks by any name, but the page of another site is refused") {
	if (without_certificates()) {
		return;
	}
	cam::RestAdapterConfig l_config = secure();
	l_config.m_client_ca_file = file("ca.crt");
	const Site l_site(l_config);
	REQUIRE(l_site.m_attached);
	const std::string l_name = "site.example.org";
	CHECK(status(l_site, "ca", "member", {{"Host", l_name}}) == 200);
	CHECK(status(l_site, "ca", "member", {{"Host", l_name}, {"Origin", "https://" + l_name}}) == 200);
	CHECK(status(l_site, "ca", "member", {{"Host", l_name}, {"Origin", "https://evil.example.com"}}) == 403);
	CHECK(status(l_site, "ca", "member", {{"Host", l_name}, {"Sec-Fetch-Site", "cross-site"}}) == 403);
	// Without the certificates of the clients, the name must be of the machine, as in HTTP
	const Site l_open(secure());
	REQUIRE(l_open.m_attached);
	CHECK(status(l_open, "ca", "", {{"Host", l_name}}) == 403);
}

TEST_CASE("beyond the machine, the certificates of the clients are enough; a certificate of its own is not") {
	if (without_certificates()) {
		return;
	}
	cam::RestAdapterConfig l_config = secure();
	l_config.m_host = "0.0.0.0";
	CHECK(refusal(l_config) == cam::ErrorCode::InvalidConfiguration);
	l_config.m_client_ca_file = file("ca.crt");
	CHECK(refusal(l_config) == cam::ErrorCode::None);
}

TEST_CASE("certificates that cannot be used are refused, never replaced by HTTP") {
	if (without_certificates()) {
		return;
	}
	const std::string l_ca = file("ca.crt");
	const std::string l_certificate = file("member.crt");
	const std::string l_key = file("member.key");
	for (const auto& [l_shown, l_with, l_clients]:
		 {std::array<std::string, 3>{l_certificate, "", ""}, std::array<std::string, 3>{"", l_key, ""},
		  std::array<std::string, 3>{"", "", l_ca}, std::array<std::string, 3>{file("absent.crt"), l_key, ""},
		  std::array<std::string, 3>{l_certificate, file("absent.key"), ""},
		  std::array<std::string, 3>{l_certificate, l_key, file("absent.crt")},
		  std::array<std::string, 3>{l_certificate, file("stranger.key"), ""},  // the key of another certificate
		  std::array<std::string, 3>{l_certificate, l_key, l_key}}) {  // not a certificate
		cam::RestAdapterConfig l_config = web();
		l_config.m_certificate_file = l_shown;
		l_config.m_key_file = l_with;
		l_config.m_client_ca_file = l_clients;
		CAPTURE(l_shown);
		CAPTURE(l_with);
		CAPTURE(l_clients);
		CHECK(refusal(l_config) == cam::ErrorCode::InvalidConfiguration);
	}
}

#else

TEST_CASE("a build without HTTPS refuses a certificate, rather than serving in clear") {
	cam::RestAdapterConfig l_config = web();
	l_config.m_certificate_file = "certificate.crt";
	l_config.m_key_file = "certificate.key";
	CHECK(refusal(l_config) == cam::ErrorCode::NotSupported);
}

#endif
