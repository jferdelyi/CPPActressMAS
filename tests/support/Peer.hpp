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

// The tests across two processes: a test program starts itself in a peer mode (PeerProcess), and the agents both sides
// use. The peer serves two environments of its process on one network, which share one transport.

#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#define CAM_PEER_GETPID _getpid
#else
#include <unistd.h>
#define CAM_PEER_GETPID getpid
#endif

#include <CPPActressMAS/Client.h>
#include <CPPActressMAS/Environment.h>

#include "Recorder.hpp"
#include "environment.hpp"
#include "wait_until.hpp"

namespace cam::test::peer {

	using namespace std::chrono_literals;

	/**
	 * A peer never outlives it, even when the test that started it is gone.
	 **/
	constexpr std::chrono::seconds DEADLINE{40};

	/**
	 * Answers "pong" by id to each message, from the next turn on when the directory does not know the sender yet.
	 **/
	struct Echo final : cam::Agent {
		Echo(const std::string& p_name, const std::atomic<bool>& p_stop) : Agent(p_name), m_stop(p_stop) {}
		void action(const cam::MessagePointer& p_message) override {
			m_pending.push_back(p_message->get_sender());
			reply();
		}
		void default_action() override {
			reply();
			if (m_stop.load()) {
				stop();
			}
		}

	private:
		void reply() {
			while (!m_pending.empty() && send(m_pending.front(), json("pong"))) {
				m_pending.erase(m_pending.begin());
			}
		}
		const std::atomic<bool>& m_stop;
		std::vector<cam::AgentId> m_pending;
	};

	/**
	 * Records each message it receives as "<name>:<message>".
	 **/
	struct Listener final : cam::Agent {
		Listener(const std::string& p_name, Recorder& p_recorder, const std::atomic<bool>& p_stop) :
				Agent(p_name),
				m_recorder(p_recorder),
				m_stop(p_stop) {}
		void action(const cam::MessagePointer& p_message) override {
			m_recorder.record(get_name() + ":" + p_message->to_string());
		}
		void default_action() override {
			if (m_stop.load()) {
				stop();
			}
		}

	private:
		Recorder& m_recorder;
		const std::atomic<bool>& m_stop;
	};

	/**
	 * Sends "ping" by id to a remote agent, every turn until the transport takes it, and records the answers.
	 **/
	struct Caller final : cam::Agent {
		Caller(const std::string& p_name, const cam::AgentId p_target, Recorder& p_recorder,
			   const std::atomic<bool>& p_stop) :
				Agent(p_name),
				m_target(p_target),
				m_recorder(p_recorder),
				m_stop(p_stop) {}
		void action(const cam::MessagePointer& p_message) override {
			m_recorder.record(get_name() + ":" + p_message->to_string());
		}
		void default_action() override {
			if (!m_sent) {
				m_sent = static_cast<bool>(send(m_target, json("ping")));
			}
			if (m_stop.load()) {
				stop();
			}
		}

	private:
		cam::AgentId m_target;
		Recorder& m_recorder;
		const std::atomic<bool>& m_stop;
		bool m_sent = false;
	};

	/**
	 * Broadcasts "wave" on the network once, as soon as its environment sees a number of other environments online.
	 **/
	struct Waver final : cam::Agent {
		Waver(const std::string& p_name, const std::size_t p_environments, const std::atomic<bool>& p_stop) :
				Agent(p_name),
				m_environments(p_environments),
				m_stop(p_stop) {}
		void default_action() override {
			if (!m_done) {
				std::size_t l_online = 0;
				for (const auto& l_environment: get_environment()->environments()) {
					l_online += l_environment.m_online ? 1 : 0;
				}
				if (l_online >= m_environments) {
					m_done = static_cast<bool>(broadcast(
						json("wave"), cam::transport::SendOptions{.m_scope = cam::transport::Scope::Network}));
				}
			}
			if (m_stop.load()) {
				stop();
			}
		}

	private:
		std::size_t m_environments;
		const std::atomic<bool>& m_stop;
		bool m_done = false;
	};

	/**
	 * An environment of the peer, recording its hooks as "<label>:joined:<name>" and "<label>:left:<name>".
	 **/
	struct PeerEnvironment final : cam::Environment {
		PeerEnvironment(std::string p_label, Recorder& p_recorder) :
				Environment({.m_turns = 0,
							 .m_mode = cam::EnvironmentMasMode::Sequential,
							 .m_delay_after_turn = 20,
							 .m_endpoint = {.m_name = p_label}}),
				m_label(std::move(p_label)),
				m_recorder(p_recorder) {}

	protected:
		void on_environment_joined(const cam::transport::EnvironmentInfo& p_info) override {
			m_recorder.record(m_label + ":joined:" + p_info.m_name);
		}
		void on_environment_left(const cam::transport::EnvironmentInfo& p_info) override {
			m_recorder.record(m_label + ":left:" + p_info.m_name);
		}

	private:
		std::string m_label;
		Recorder& m_recorder;
	};

	/**
	 * The rendezvous folder of a peer that left the machine bus of the test (leave_machine_bus).
	 * @param p_pid The process id of the peer
	 * @return The folder
	 **/
	inline std::filesystem::path isolated_folder(const long p_pid) {
		const std::string l_name = "cam-peer-" + std::to_string(p_pid);
#if defined(_WIN32)
		return std::filesystem::temp_directory_path() / l_name;
#else
		return std::filesystem::path("/tmp") / l_name;  // short: a socket path holds 104 characters under macOS
#endif
	}

	/**
	 * Give this process a rendezvous folder of its own on the machine bus (CAM_LOCAL_DIR), so that it meets the test
	 * only through the network: what the network tests across two processes need.
	 **/
	inline void leave_machine_bus() {
		const std::string l_folder = isolated_folder(static_cast<long>(CAM_PEER_GETPID())).string();
#if defined(_WIN32)
		_putenv_s("CAM_LOCAL_DIR", l_folder.c_str());
#else
		setenv("CAM_LOCAL_DIR", l_folder.c_str(), 1);
#endif
	}

	/**
	 * Tell the peer to end, from a client of the test: a client is never seen leaving, an environment is.
	 * @param p_client The client, in the namespace of the peer
	 **/
	inline void say_bye(const cam::Client& p_client) {
		(void) p_client.ask_by_name("listener-a", std::string("bye"), 1s, {.m_scope = cam::transport::Scope::Network});
	}

	/**
	 * The peer mode of a test program ("--peer serve <port> <namespace>"). Two environments of this process on one
	 * network, which share one transport: "peer-a" (agents "echo" and "listener-a") and "peer-b" ("listener-b"); both
	 * accept the agent type "Traveler". Without a protocol in the network, they connect to nothing and join the loopback
	 * of the machine at their start, as a program without configuration. It prints "pid <id>", "ready <id of peer-a>
	 * <id of peer-b>", "agent echo <id>", then each record as "record <entry>", and ends with "bye" once peer-a saw the
	 * environment "parent" leave, once "listener-a" got "bye" (say_bye: a client is never seen leaving), or at its
	 * deadline.
	 * @tparam Traveler The agent type that migrates there and back
	 * @param p_network The network of both environments
	 * @param p_recorder The recorder of the program (its agents record into it)
	 * @param p_stop The flag that stops the agents of the program
	 * @param p_with_client Whether a client "peer-client" joins first, on the same network, its id printed as "client <id>"
	 * @return The exit code of the program
	 **/
	template<typename Traveler>
	int serve(const cam::NetworkConfig& p_network, Recorder& p_recorder, std::atomic<bool>& p_stop,
			  const bool p_with_client = false) {
		std::cout << "pid " << CAM_PEER_GETPID() << std::endl;
		p_stop = false;
		std::optional<cam::Client> l_client;
		if (p_with_client) {
			l_client.emplace(p_network, cam::transport::EndpointConfig{.m_name = "peer-client"});
			std::cout << "client " << l_client->get_id() << std::endl;
		}
		PeerEnvironment l_a("peer-a", p_recorder);
		PeerEnvironment l_b("peer-b", p_recorder);
		for (PeerEnvironment* l_environment: {&l_a, &l_b}) {
			l_environment->register_agent_type<Traveler>("Traveler");
			if (p_network.m_protocol == cam::Protocol::None) {
				continue;
			}
			const auto l_network = l_environment->set_network(p_network);
			const auto l_connected = l_network ? l_environment->connect() : l_network;
			if (!l_connected) {
				std::cout << "error " << l_connected.error().m_message << std::endl;
				return 1;
			}
		}
		const cam::AgentId l_echo = l_a.add<Echo>("echo", p_stop);
		l_a.add<Listener>("listener-a", p_recorder, p_stop);
		l_b.add<Listener>("listener-b", p_recorder, p_stop);
		std::cout << "ready " << l_a.get_id() << " " << l_b.get_id() << std::endl;
		std::cout << "agent echo " << l_echo.str() << std::endl;
		std::thread l_thread_a(&cam::Environment::start, &l_a);
		std::thread l_thread_b(&cam::Environment::start, &l_b);
		std::size_t l_printed = 0;
		const auto l_print = [&] {
			const auto l_entries = p_recorder.entries();
			for (; l_printed < l_entries.size(); l_printed++) {
				std::cout << "record " << l_entries[l_printed] << std::endl;
			}
		};
		(void) wait_until(
			[&] {
				l_print();
				return p_recorder.contains("peer-a:left:parent") || p_recorder.contains("listener-a:bye");
			},
			DEADLINE);
		p_stop = true;
		l_thread_a.join();
		l_thread_b.join();
		l_print();
		(void) l_a.disconnect();
		(void) l_b.disconnect();
		if (const auto l_folder = environment_variable("CAM_LOCAL_DIR");
			l_folder && std::filesystem::path(*l_folder) == isolated_folder(static_cast<long>(CAM_PEER_GETPID()))) {
			std::error_code l_ignored;
			std::filesystem::remove_all(*l_folder, l_ignored);  // a folder of its own: nobody else cleans it
		}
		std::cout << "bye" << std::endl;
		return 0;
	}

} // namespace cam::test::peer
