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

// A type of your own in a message. An order travels as a JSON value: to_json and from_json say how, and the shop reads
// it back as an Order. Between the agents of one process, the value is passed as it is, never encoded.

#include <iostream>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [type]
	struct Order {
			std::string m_item;
			int m_quantity = 0;
	};

	// How an order becomes a JSON value, and back (nlohmann::json finds them by their argument)
	void to_json(json& p_json, const Order& p_order) {
		p_json = json{{"item", p_order.m_item}, {"quantity", p_order.m_quantity}};
	}

	void from_json(const json& p_json, Order& p_order) {
		p_json.at("item").get_to(p_order.m_item);
		p_json.at("quantity").get_to(p_order.m_quantity);
	}
	//! [type]

	//! [send]
	class Customer final : public cam::Agent {
		public:
			explicit Customer(const std::string& p_name) : Agent(p_name) {}

			void setup() override { send_by_name("shop", json(Order{"apple", 3})); }

			void action(const cam::MessagePointer& p_message) override {
				std::cout << get_name() << " got: " << p_message->as_text() << std::endl;
				stop();
			}
	};
	//! [send]

	//! [read]
	class Shop final : public cam::Agent {
		public:
			explicit Shop(const std::string& p_name) : Agent(p_name) {}

			void action(const cam::MessagePointer& p_message) override {
				const auto l_order = p_message->as_json().get<Order>();
				const std::string l_what = std::to_string(l_order.m_quantity) + " x " + l_order.m_item;
				std::cout << get_name() << ": " << p_message->get_sender_name() << " orders " << l_what << std::endl;
				send(p_message->get_sender(), "ready: " + l_what);
				stop();
			}
	};
	//! [read]

} // namespace

int main() {
	cam::Environment l_environment;
	l_environment.add<Customer>("alice");
	l_environment.add<Shop>("shop");
	l_environment.start();
	return 0;
}
