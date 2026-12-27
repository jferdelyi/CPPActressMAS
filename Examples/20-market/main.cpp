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

// A value that every agent reads and changes: the board of a market. At each turn, whoever agrees with its price adds one
// to it, all at the same time, from several threads. The market then moves the price, until as many want to buy as to
// sell. At the end, a clerk asks each trader what it did, and compares with the board: no change was lost.

#include <cstdint>
#include <string>

#include <CPPActressMAS/Environment.h>

namespace {

	//! [board]
	// What the environment shares with all its agents: any type of the program
	struct Board {
			int m_price = 0;
			int m_buyers = 0;  // who would buy at this price
			int m_sellers = 0;  // who would sell
			bool m_is_open = true;
	};
	//! [board]

	enum class Side : std::uint8_t { Buys, Sells };

	//! [trader]
	class Trader final : public cam::Agent {
		private:
			Side m_side;
			int m_limit;  // the most a buyer pays, the least a seller takes

			[[nodiscard]] bool agrees(const int p_price) const {
				return m_side == Side::Buys ? p_price <= m_limit : p_price >= m_limit;
			}

		public:
			Trader(const std::string& p_name, const Side p_side, const int p_limit) :
					Agent(p_name),
					m_side(p_side),
					m_limit(p_limit) {}

			// In parallel, all of them read the board as it was when the turn began, and their changes add up
			void default_action() override {
				const Board& l_board = shared<Board>();
				if (l_board.m_is_open && agrees(l_board.m_price)) {
					change<Board>(
						[this](Board& p_board) { (m_side == Side::Buys ? p_board.m_buyers : p_board.m_sellers)++; });
				}
			}

			// The clerk asks once the market is closed: the last price is the one of the deal
			void action(const cam::MessagePointer& p_message) override {
				send(p_message->sender(), agrees(shared<Board>().m_price) ? "yes" : "no");
				stop();
			}
	};
	//! [trader]

	//! [clerk]
	class Clerk final : public cam::Agent {
		private:
			bool m_has_asked = false;

		public:
			Clerk() : Agent("clerk") {}

			void default_action() override {
				if (shared<Board>().m_is_open || m_has_asked) {
					return;
				}
				m_has_asked = true;
				ask(agents_by_fragment("buyer-"), "did you buy?", 5, [this](const Replies& p_replies) {
					int l_yes = 0;
					for (const auto& l_reply: p_replies) {
						l_yes += l_reply->as_text() == "yes" ? 1 : 0;
					}
					cam::print("the board says ", shared<Board>().m_buyers, " buyers; ", l_yes, " of ",
							   p_replies.size(), " say they bought");
					environment()->stop();
				});
			}
	};
	//! [clerk]

	//! [market]
	// Between two turns, nobody else touches the board: the market reads what the traders wrote, and moves the price
	class Market final : public cam::Environment {
		public:
			using Environment::Environment;

			void turn_finished(const int p_turn) override {
				const Board l_board = shared<Board>();
				if (p_turn == 0 || !l_board.m_is_open) {  // the turn of the setups; the market is closed
					return;
				}
				cam::print("price ", l_board.m_price, ": ", l_board.m_buyers, " buy, ", l_board.m_sellers, " sell");
				change<Board>([](Board& p_board) {
					if (p_board.m_buyers == p_board.m_sellers) {
						p_board.m_is_open = false;
						return;
					}
					p_board.m_price += p_board.m_buyers > p_board.m_sellers ? 1 : -1;
					p_board.m_buyers = 0;
					p_board.m_sellers = 0;
				});
			}
	};
	//! [market]

}  // namespace

int main() {
	Market l_market({.m_mode = cam::Mode::Parallel});
	l_market.share(Board{.m_price = 8});
	for (int i = 1; i <= 20; i++) {
		l_market.add<Trader>("buyer-" + std::to_string(i), Side::Buys, i);  // would pay 1 to 20
	}
	for (int i = 4; i <= 15; i++) {
		l_market.add<Trader>("seller-" + std::to_string(i), Side::Sells, i);  // would take 4 to 15
	}
	l_market.add<Clerk>();
	l_market.start();
	return 0;
}
