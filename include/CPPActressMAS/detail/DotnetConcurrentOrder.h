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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * CPPActressMAS
 **/
namespace cam {

	/**
	 * Hash of a name as the non-randomized string hash of .NET (String.GetNonRandomizedHashCode), on its UTF-16 code
	 * units: an invalid UTF-8 byte counts as U+FFFD.
	 * @param p_name The name, in UTF-8
	 * @return The hash
	 **/
	std::uint32_t dotnet_string_hash(std::string_view p_name);

	/**
	 * Hash of a name once a table of .NET has fallen back to the randomized hash: drawn per process, as in .NET.
	 * @param p_name The name
	 * @return The hash
	 **/
	std::uint32_t dotnet_randomized_string_hash(std::string_view p_name);

	/**
	 * Size of a hash table of .NET: the smallest prime of its table at least p_min (HashHelpers.GetPrime).
	 * @param p_min The smallest size
	 * @return The size
	 **/
	std::size_t dotnet_prime(std::size_t p_min);

	/**
	 * Order of the entries of a ConcurrentDictionary<string, ...> of .NET built by its default constructor, as Keys, Values
	 * and its enumerator give them: buckets in increasing order, each from its last added entry. The table is replayed
	 * with its own rules (37 buckets for up to 37 processors, the locks and their budget, the growth, the fall back to
	 * the randomized hash after more than 100 collisions), without the values. A name may come several times (the
	 * dictionary of the C# refuses it): each entry is a node of its own. Not thread-safe.
	 **/
	template<typename T>
	class DotnetConcurrentOrder final {
		/**
		 * No node: the end of a bucket, or of the free nodes.
		 **/
		static constexpr std::uint32_t NONE = std::numeric_limits<std::uint32_t>::max();

		/**
		 * An entry: its name, its hash, its value and the next node of its bucket, as a node of the dictionary.
		 **/
		struct Node {
			/**
			 * Name of the entry.
			 **/
			std::string m_name;

			/**
			 * Hash of the name, with the hash in use.
			 **/
			std::uint32_t m_hash = 0;

			/**
			 * Next node of its bucket (or of the free nodes), NONE at the end.
			 **/
			std::uint32_t m_next = NONE;

			/**
			 * Value of the entry.
			 **/
			T m_value{};
		};

		/**
		 * The nodes, in use or free.
		 **/
		std::vector<Node> m_nodes;

		/**
		 * First node of each bucket (its last added entry), NONE when empty.
		 **/
		std::vector<std::uint32_t> m_heads;

		/**
		 * First free node, NONE when none.
		 **/
		std::uint32_t m_free = NONE;

		/**
		 * Entries guarded by each lock of the dictionary (a bucket belongs to the lock of its number modulo their count).
		 **/
		std::vector<std::size_t> m_count_per_lock;

		/**
		 * Entries of a lock beyond which the table grows.
		 **/
		std::size_t m_budget;

		/**
		 * Number of entries.
		 **/
		std::size_t m_count = 0;

		/**
		 * True once the table uses the randomized hash.
		 **/
		bool m_randomized = false;

		/**
		 * Hash of a name with the hash in use.
		 * @param p_name The name
		 * @return The hash
		 **/
		[[nodiscard]] std::uint32_t hash(const std::string_view p_name) const {
			return m_randomized ? dotnet_randomized_string_hash(p_name) : dotnet_string_hash(p_name);
		}

		/**
		 * Grow the table, or double the budget of its locks, as GrowTable does.
		 * @param p_resize_desired True if a lock went beyond its budget
		 * @param p_force_rehash True if an addition met more than 100 nodes in its bucket with the non-randomized hash
		 **/
		void grow(const bool p_resize_desired, const bool p_force_rehash) {
			const bool l_upgrade = p_force_rehash && !m_randomized;
			std::size_t l_length = m_heads.size();
			if (p_resize_desired) {
				// A table still mostly empty keeps its size: only the budget doubles
				if (!l_upgrade && m_count < m_heads.size() / 4) {
					m_budget = m_budget > std::numeric_limits<std::size_t>::max() / 2 ? std::numeric_limits<std::size_t>::max() : 2 * m_budget;
					return;
				}
				l_length = dotnet_prime(m_heads.size() * 2);
			}
			const std::size_t l_locks = m_count_per_lock.size() < 1024 ? m_count_per_lock.size() * 2 : m_count_per_lock.size();
			m_randomized = m_randomized || l_upgrade;

			// The old buckets in order, each from its head, every node becoming the head of its new bucket
			std::vector<std::uint32_t> l_order;
			l_order.reserve(m_count);
			for (const std::uint32_t l_head: m_heads) {
				for (std::uint32_t l_node = l_head; l_node != NONE; l_node = m_nodes[l_node].m_next) {
					l_order.push_back(l_node);
				}
			}
			m_heads.assign(l_length, NONE);
			std::vector<std::size_t> l_count_per_lock(l_locks, 0);
			for (const std::uint32_t l_node: l_order) {
				Node& l_entry = m_nodes[l_node];
				if (l_upgrade) {
					l_entry.m_hash = hash(l_entry.m_name);
				}
				const std::size_t l_index = l_entry.m_hash % l_length;
				l_entry.m_next = m_heads[l_index];
				m_heads[l_index] = l_node;
				l_count_per_lock[l_index % l_locks]++;
			}
			m_count_per_lock = std::move(l_count_per_lock);
			m_budget = std::max<std::size_t>(1, l_length / l_locks);
		}

	public:
		/**
		 * An empty table, as the default constructor of the dictionary on a machine of p_processor_count processors.
		 * @param p_processor_count Environment.ProcessorCount of .NET, the number of locks (at least 1)
		 **/
		explicit DotnetConcurrentOrder(const std::size_t p_processor_count) :
				m_heads(dotnet_prime(std::max<std::size_t>(31, std::max<std::size_t>(1, p_processor_count))), NONE),
				m_count_per_lock(std::max<std::size_t>(1, p_processor_count), 0),
				m_budget(m_heads.size() / m_count_per_lock.size()) {
		}

		/**
		 * Add an entry, as TryAdd of a new key.
		 * @param p_name Its name
		 * @param p_value Its value
		 **/
		void add(std::string p_name, T p_value) {
			const std::uint32_t l_string_hash = dotnet_string_hash(p_name);  // before the name is moved
			add(std::move(p_name), l_string_hash, std::move(p_value));
		}

		/**
		 * Add an entry whose non-randomized hash is known (computed by the caller, out of a lock).
		 * @param p_name Its name
		 * @param p_string_hash dotnet_string_hash of its name
		 * @param p_value Its value
		 **/
		void add(std::string p_name, const std::uint32_t p_string_hash, T p_value) {
			const std::uint32_t l_hash = m_randomized ? hash(p_name) : p_string_hash;
			const std::size_t l_index = l_hash % m_heads.size();
			std::size_t l_collisions = 0;
			for (std::uint32_t l_node = m_heads[l_index]; l_node != NONE; l_node = m_nodes[l_node].m_next) {
				l_collisions++;
			}
			// A free node if any, the new head of its bucket
			std::uint32_t l_node = m_free;
			if (l_node != NONE) {
				m_free = m_nodes[l_node].m_next;
				m_nodes[l_node] = Node{std::move(p_name), l_hash, m_heads[l_index], std::move(p_value)};
			} else {
				l_node = static_cast<std::uint32_t>(m_nodes.size());
				m_nodes.push_back(Node{std::move(p_name), l_hash, m_heads[l_index], std::move(p_value)});
			}
			m_heads[l_index] = l_node;
			m_count++;
			const bool l_resize_desired = ++m_count_per_lock[l_index % m_count_per_lock.size()] > m_budget;
			const bool l_force_rehash = l_collisions > 100 && !m_randomized;
			if (l_resize_desired || l_force_rehash) {
				grow(l_resize_desired, l_force_rehash);
			}
		}

		/**
		 * Remove the entry of this name whose value p_is accepts, as TryRemove; the order of the others does not change.
		 * @param p_name Its name
		 * @param p_is Predicate on the value of an entry of this name
		 * @return True if an entry was removed
		 **/
		template<typename F>
		bool remove(const std::string_view p_name, F p_is) {
			return remove(p_name, dotnet_string_hash(p_name), p_is);
		}

		/**
		 * Remove as above, the non-randomized hash of the name being known (computed by the caller, out of a lock).
		 * @param p_name Its name
		 * @param p_string_hash dotnet_string_hash of its name
		 * @param p_is Predicate on the value of an entry of this name
		 * @param p_removed When given, receives the value of the removed entry (released by the caller)
		 * @return True if an entry was removed
		 **/
		template<typename F>
		bool remove(const std::string_view p_name, const std::uint32_t p_string_hash, F p_is, T* p_removed = nullptr) {
			const std::size_t l_index = (m_randomized ? hash(p_name) : p_string_hash) % m_heads.size();
			for (std::uint32_t* l_link = &m_heads[l_index]; *l_link != NONE; l_link = &m_nodes[*l_link].m_next) {
				Node& l_entry = m_nodes[*l_link];
				if (p_is(l_entry.m_value) && l_entry.m_name == p_name) {
					// Unlinked and freed: its value released now, the node kept for the next addition
					const std::uint32_t l_node = *l_link;
					*l_link = l_entry.m_next;
					if (p_removed) {
						*p_removed = std::move(l_entry.m_value);
					}
					l_entry.m_value = T{};
					l_entry.m_next = m_free;
					m_free = l_node;
					m_count--;
					m_count_per_lock[l_index % m_count_per_lock.size()]--;
					return true;
				}
			}
			return false;
		}

		/**
		 * Visit the entries in the order of the dictionary.
		 * @param p_visit Called with the name and the value of each entry
		 **/
		template<typename F>
		void for_each(F p_visit) const {
			for (const std::uint32_t l_head: m_heads) {
				for (std::uint32_t l_node = l_head; l_node != NONE; l_node = m_nodes[l_node].m_next) {
					p_visit(m_nodes[l_node].m_name, m_nodes[l_node].m_value);
				}
			}
		}

		/**
		 * Number of entries.
		 * @return The number
		 **/
		[[nodiscard]] std::size_t size() const { return m_count; }

		/**
		 * True once the table uses the randomized hash.
		 * @return True if randomized
		 **/
		[[nodiscard]] bool is_randomized() const { return m_randomized; }
	};
}
