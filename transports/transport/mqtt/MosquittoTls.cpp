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

#include "MosquittoTls.h"

#include <cerrno>
#include <cstring>

#if !defined(_WIN32)
#include <signal.h>
#endif

namespace cam::transport::detail {

	namespace {

		// Over TLS, OpenSSL writes to the socket of libmosquitto without MSG_NOSIGNAL: once libmosquitto shut it for
		// writing after a DISCONNECT, the closing alert that answers the one of the broker raises SIGPIPE. Its default
		// action, which ends the process, becomes "ignored", so that the write fails with EPIPE as libmosquitto
		// expects; a handler of the application stays. zenoh-c ignores SIGPIPE for the whole process when it loads.
		void ignore_sigpipe_if_default() {
#if !defined(_WIN32)
			struct sigaction l_current{};
			// NOLINTNEXTLINE(bugprone-signed-bitwise): the flags of sigaction are an int
			if (sigaction(SIGPIPE, nullptr, &l_current) != 0 || (l_current.sa_flags & SA_SIGINFO) != 0 ||
				l_current.sa_handler != SIG_DFL) {
				return;
			}
			struct sigaction l_ignore{};
			l_ignore.sa_handler = SIG_IGN;
			sigemptyset(&l_ignore.sa_mask);
			(void) sigaction(SIGPIPE, &l_ignore, nullptr);
#endif
		}

	} // namespace

	Result<void> configure_tls(struct mosquitto* p_handle, const TlsSettings& p_settings) {
		if (p_settings.m_ca_file.empty()) {
			// No file of the authority: those of the system, the default ones of OpenSSL (SSL_CERT_FILE, SSL_CERT_DIR).
			// libmosquitto takes a certificate of the client only with a file of the authority.
			if (!p_settings.m_certificate_file.empty() || !p_settings.m_key_file.empty()) {
				return make_error(
					ErrorCategory::State, ErrorCode::InvalidConfiguration,
					"a certificate of the client needs the file of the authority (m_ca_file, or ca= in a URL)");
			}
			mosquitto_int_option(p_handle, MOSQ_OPT_TLS_USE_OS_CERTS, 1);
		} else {
			const int l_rc = mosquitto_tls_set(
				p_handle, p_settings.m_ca_file.c_str(), nullptr,
				p_settings.m_certificate_file.empty() ? nullptr : p_settings.m_certificate_file.c_str(),
				p_settings.m_key_file.empty() ? nullptr : p_settings.m_key_file.c_str(), nullptr);
			if (l_rc != MOSQ_ERR_SUCCESS) {
				return library_error("TLS configuration failed", l_rc);
			}
		}
		ignore_sigpipe_if_default();
		mosquitto_tls_opts_set(p_handle, p_settings.m_verify_peer ? 1 : 0, nullptr, nullptr);
		mosquitto_tls_insecure_set(p_handle, !p_settings.m_verify_peer);
		return {};
	}

	Error library_error(const std::string& p_what, const int p_rc) {
		std::string l_message = p_what + ": " + mosquitto_strerror(p_rc);
		if (p_rc == MOSQ_ERR_ERRNO) {
			l_message += std::string(" (") + std::strerror(errno) + ")";
		}
		return transport_failure(l_message, p_rc);
	}

} // namespace cam::transport::detail
