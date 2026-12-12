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

#include "Transports.h"

#if CAM_TRANSPORT_ACTRESSMAS
#include "../actressmas/ActressMasTransport.h"
#endif
#if CAM_TRANSPORT_MQTT
#include "../mqtt/MqttTransport.h"
#endif
#if CAM_TRANSPORT_ZENOH
#include "../zenoh/ZenohTransport.h"
#endif

namespace cam::transports {

	void enable_all() {
#if CAM_TRANSPORT_ACTRESSMAS
		transport::actressmas::enable();
#endif
#if CAM_TRANSPORT_MQTT
		transport::mqtt::enable();
#endif
#if CAM_TRANSPORT_ZENOH
		transport::zenoh::enable();
#endif
	}

} // namespace cam::transports
