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

// cam::transports::enable_all() (transport/all/Transports.h): the network transports of this build in one call. This
// program links CPPActressMAS_transports; which transports it holds depends on the options of the build
// (CAM_TRANSPORT_ACTRESSMAS, CAM_TRANSPORT_MQTT, CAM_TRANSPORT_ZENOH, public definitions of their libraries).

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

#include <CPPActressMAS/transport/Facade.h>
#include <transport/all/Transports.h>

namespace {

	// How many times a scheme is listed
	long listed(const std::string& p_scheme) {
		const auto l_schemes = cam::transport::schemes();
		return static_cast<long>(std::count(l_schemes.begin(), l_schemes.end(), p_scheme));
	}

	// The schemes of the transports of this build
	std::vector<std::string> built() {
		std::vector<std::string> l_schemes;
#if CAM_TRANSPORT_ACTRESSMAS
		l_schemes.emplace_back("actressmas");
#endif
#if CAM_TRANSPORT_MQTT
		l_schemes.emplace_back("mqtt");
		l_schemes.emplace_back("mqtts");
#endif
#if CAM_TRANSPORT_ZENOH
		l_schemes.emplace_back("zenoh");
#endif
		return l_schemes;
	}

} // namespace

TEST_SUITE("transports") {

	TEST_CASE("enable_all() registers each transport of this build once, however many times it is called") {
		CHECK(cam::transport::schemes() == std::vector<std::string>{"loopback"});
		cam::transports::enable_all();
		cam::transports::enable_all();
		CHECK(cam::transport::schemes().size() == built().size() + 1);
		CHECK(listed("loopback") == 1);
		for (const auto& l_scheme: built()) {
			CAPTURE(l_scheme);
			CHECK(listed(l_scheme) == 1);
		}
	}

}
