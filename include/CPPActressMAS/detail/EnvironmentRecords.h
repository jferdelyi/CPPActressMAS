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

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <CPPActressMAS/AdminRights.h>
#include <CPPActressMAS/AgentId.h>
#include <CPPActressMAS/Message.h>
#include <CPPActressMAS/transport/Envelope.h>

/**
 * CPPActressMAS
 **/
namespace cam {

	class Agent;

	/**
	 * The records an environment keeps of its migrations and of the requests to its administration service, apart from
	 * Environment.h; Environment names each of them as its own.
	 **/
	struct EnvironmentRecords {
		/**
		 * A move asked by an agent during a turn, handled at the end of the turn.
		 **/
		struct MoveRequest {
			/**
			 * Agent that moves.
			 **/
			AgentId m_agent_id;

			/**
			 * Environment it moves to.
			 **/
			std::string m_target;

			/**
			 * Priority of the move, copied to its offer (reserved, 0 today).
			 **/
			std::uint32_t m_priority = 0;
		};

		/**
		 * The moves asked during a turn, by any thread.
		 **/
		class MoveRequests {
		private:
			/**
			 * Guards m_requests.
			 **/
			std::mutex m_mutex;

			/**
			 * The moves asked since the last take().
			 **/
			std::vector<MoveRequest> m_requests;

			/**
			 * True while there is one: a turn without a move takes no lock.
			 **/
			std::atomic<bool> m_has_requests{false};

		public:
			/**
			 * Add a move.
			 * @param p_request The move
			 **/
			void add(MoveRequest p_request) {
				const std::lock_guard<std::mutex> l_lock(m_mutex);
				m_requests.push_back(std::move(p_request));
				m_has_requests = true;
			}

			/**
			 * Take them all.
			 * @return The moves, in the order they were asked
			 **/
			std::vector<MoveRequest> take() {
				std::vector<MoveRequest> l_requests;
				if (m_has_requests) {
					const std::lock_guard<std::mutex> l_lock(m_mutex);
					l_requests.swap(m_requests);
					m_has_requests = false;
				}
				return l_requests;
			}
		};

		/**
		 * A migration started here, waiting for the destination: for its answer, then, when it holds the agent, for the
		 * proof that it started it. The agent stays among the agents, in transit, during the offer, and is kept apart
		 * from the acceptance to the proof.
		 **/
		struct Transit {
			/**
			 * Agent on the move.
			 **/
			AgentId m_agent_id;

			/**
			 * Environment it moves to.
			 **/
			std::string m_target;

			/**
			 * When the move fails without an answer (EndpointConfig::m_migration_timeout); once accepted with a hold,
			 * when the agent leaves without the proof (that hold, plus the migration timeout).
			 **/
			std::chrono::steady_clock::time_point m_deadline;
			std::vector<MessagePointer> m_carried;  ///< messages sent with the offer, given back if the move fails

			/**
			 * True once the destination accepted with a hold: the confirmation is sent until it proves the start.
			 **/
			bool m_confirming = false;

			/**
			 * While confirming: when the confirmation is sent again (EndpointConfig::m_commit_retry).
			 **/
			std::chrono::steady_clock::time_point m_retry;

			/**
			 * While confirming: the turn boundary of the last confirmation sent, never sent twice in one.
			 **/
			std::uint64_t m_retry_boundary = 0;

			/**
			 * Accepted by a destination of 1.4: how far this environment had delivered the messages of network scope of
			 * each sender when the agent left its agents, sent with every confirmation.
			 **/
			std::vector<transport::StreamPosition> m_delivered;
		};

		/**
		 * An agent received here, waiting for the confirmation of its origin.
		 **/
		struct PendingArrival {
			/**
			 * The agent received, not inserted yet.
			 **/
			std::shared_ptr<Agent> m_agent;

			/**
			 * Environment it comes from.
			 **/
			std::string m_origin;

			/**
			 * When its migration fails without the confirmation of its origin (EndpointConfig::m_accept_hold_timeout).
			 **/
			std::chrono::steady_clock::time_point m_deadline;

			/**
			 * True when the origin speaks 1.3: it is told that the agent started, or that it is released.
			 **/
			bool m_confirm = false;
		};

		/**
		 * The messages of network scope an agent arrived here got at its origin.
		 **/
		struct ArrivedPositions {
			/**
			 * How far its origin had delivered those of each sender when the agent left it.
			 **/
			std::vector<transport::StreamPosition> m_positions;

			/**
			 * When they are forgotten: a copy delayed beyond reaches the agent again.
			 **/
			std::chrono::steady_clock::time_point m_deadline;
		};

		/**
		 * A migration received here and ended, remembered for a hold: a confirmation its origin sends again gets the
		 * same answer.
		 **/
		struct ConcludedArrival {
			/**
			 * Environment the agent came from.
			 **/
			std::string m_origin;

			/**
			 * The agent.
			 **/
			AgentId m_agent_id;

			/**
			 * True if the agent started here, false if it was released.
			 **/
			bool m_started = false;

			/**
			 * Why it was released, if it was.
			 **/
			std::string m_reason;

			/**
			 * When it is forgotten.
			 **/
			std::chrono::steady_clock::time_point m_deadline;
		};

		/**
		 * An agent that left: messages still arriving for it are forwarded for a few turns.
		 **/
		struct MovedAgent {
			/**
			 * Its new environment.
			 **/
			std::string m_host;

			/**
			 * Turn boundary when it left.
			 **/
			std::uint64_t m_boundary;
		};

		/**
		 * A request to the administration service by its name, from this environment (docs/ADMIN.md).
		 **/
		struct AdminRequest {
			/**
			 * Its sender: the answer goes there.
			 **/
			AgentId m_reply_to;

			/**
			 * The request: a JSON value or a JSON text.
			 **/
			MessageContent m_content;

			/**
			 * What it may do: an agent of the environment acts, an adapter has the role it was attached with.
			 **/
			AdminRole m_role = AdminRole::Act;
		};
	};

} // namespace cam
