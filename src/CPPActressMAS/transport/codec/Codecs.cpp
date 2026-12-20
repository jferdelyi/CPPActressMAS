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

#include <CPPActressMAS/transport/codec/EnvelopeCodec.h>

#include <CPPActressMAS/transport/codec/CompactCodec.h>
#include <CPPActressMAS/transport/codec/JsonCodec.h>
#include <CPPActressMAS/transport/codec/ProtobufCodec.h>

// The codecs by their name (EnvelopeCodec.h): the only file that knows them all, so that none depends on another
namespace cam::transport {

	std::shared_ptr<const EnvelopeCodec> make_codec(const std::string_view p_name) {
		if (p_name == "protobuf") {
			return std::make_shared<ProtobufCodec>();
		}
		if (p_name == "compact") {
			return std::make_shared<CompactCodec>();
		}
		if (p_name == "json") {
			return std::make_shared<JsonCodec>();
		}
		return nullptr;
	}

	std::vector<std::string> codec_names() {
		return {"protobuf", "compact", "json"};
	}

} // namespace cam::transport
