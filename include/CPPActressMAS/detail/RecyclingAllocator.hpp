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
#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <new>
#include <utility>

// AddressSanitizer must see every free to report a use after free or a double free: no recycling under it
#if defined(__SANITIZE_ADDRESS__)
#define CAM_RECYCLE_BLOCKS 0
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CAM_RECYCLE_BLOCKS 0
#endif
#endif
#ifndef CAM_RECYCLE_BLOCKS
#define CAM_RECYCLE_BLOCKS 1
#endif

/**
 * CPPActressMAS.
 **/
namespace cam {

	/**
	 * True when the blocks are recycled; false under AddressSanitizer, where every block goes back to the allocator.
	 **/
	inline constexpr bool RECYCLE_BLOCKS = CAM_RECYCLE_BLOCKS != 0;

	/**
	 * Free memory blocks of one size, kept by each thread. A block freed by a thread goes to that thread, which hands
	 * it out again at its next request of that size: once warm, no thread calls the allocator. A thread that frees more
	 * than it takes gives its blocks, BATCH_SIZE at a time, to a store of the process, where a thread that takes more
	 * than it frees finds them: a broadcast is made by one thread and dropped by all the others.
	 **/
	template<std::size_t SIZE> class FreeBlocks final {
	private:
		/**
		 * A free block, linked to the next one.
		 **/
		struct Block {
			/**
			 * The next free block, null for the last one.
			 **/
			Block* m_next;

			/**
			 * For the first block of a batch in the store: the next batch, null for the last one.
			 **/
			Block* m_next_batch;
		};

		/**
		 * The batches that a thread had in excess. Never destroyed: a thread may end after the statics of the process.
		 **/
		struct Store {
			/**
			 * Guards the batches.
			 **/
			std::mutex m_mutex;

			/**
			 * The last batch given, null when there is none.
			 **/
			Block* m_batches = nullptr;

			/**
			 * Number of batches, read without the lock to know that there is none.
			 **/
			std::atomic<std::size_t> m_count{0};
		};

		/**
		 * The free blocks of a thread (trivially destructible: usable until the thread ends).
		 **/
		struct Stock {
			/**
			 * The blocks at hand, fewer than BATCH_SIZE.
			 **/
			Block* m_free;

			/**
			 * Number of blocks at hand.
			 **/
			std::size_t m_count;

			/**
			 * A full batch, null when there is none: a thread around a multiple of BATCH_SIZE leaves the store alone.
			 **/
			Block* m_spare;

			/**
			 * True once the blocks of the thread are given back: the blocks released later are freed at once.
			 **/
			bool m_is_closed;
		};

		/**
		 * The free blocks of the current thread.
		 **/
		static inline thread_local constinit Stock s_stock{nullptr, 0, nullptr, false};

		/**
		 * The store of the process.
		 * @return The store
		 **/
		static Store& store() {
			static Store* const s_store = new Store();
			return *s_store;
		}

		/**
		 * Free a list of blocks.
		 **/
		static void free_all(Block* p_block) {
			while (p_block) {
				::operator delete(std::exchange(p_block, p_block->m_next));
			}
		}

		/**
		 * Give a full batch to the store, or to the allocator when the store has enough.
		 **/
		static void give(Block* p_batch) {
			Store& l_store = store();
			{
				const std::lock_guard<std::mutex> l_lock(l_store.m_mutex);
				const std::size_t l_count = l_store.m_count.load(std::memory_order_relaxed);
				if (l_count < MAX_BATCHES) {
					p_batch->m_next_batch = l_store.m_batches;
					l_store.m_batches = p_batch;
					l_store.m_count.store(l_count + 1, std::memory_order_relaxed);
					return;
				}
			}
			free_all(p_batch);
		}

		/**
		 * Take a full batch from the store.
		 * @return The batch, null when there is none
		 **/
		static Block* take() {
			Store& l_store = store();
			if (l_store.m_count.load(std::memory_order_relaxed) == 0) {
				return nullptr;
			}
			const std::lock_guard<std::mutex> l_lock(l_store.m_mutex);
			Block* const l_batch = l_store.m_batches;
			if (l_batch) {
				l_store.m_batches = l_batch->m_next_batch;
				l_store.m_count.store(l_store.m_count.load(std::memory_order_relaxed) - 1, std::memory_order_relaxed);
			}
			return l_batch;
		}

		/**
		 * A block when the thread has none at hand: from its spare batch, from the store, else a new one.
		 **/
		static void* acquire_elsewhere() {
			Block* l_batch = std::exchange(s_stock.m_spare, nullptr);
			if (!l_batch) {
				l_batch = take();
			}
			if (!l_batch) {
				return ::operator new(BLOCK_SIZE);
			}
			s_stock.m_free = l_batch->m_next;
			s_stock.m_count = BATCH_SIZE - 1;
			return l_batch;
		}

		/**
		 * Gives the blocks of a thread back when it ends.
		 **/
		struct Owner {
			/**
			 * The full batch serves the next threads, the others are freed.
			 **/
			~Owner() {
				if (s_stock.m_spare) {
					give(s_stock.m_spare);
				}
				free_all(s_stock.m_free);
				s_stock = {nullptr, 0, nullptr, true};
			}
		};

	public:
		/**
		 * Size of a block, enough for the links.
		 **/
		static constexpr std::size_t BLOCK_SIZE = SIZE < sizeof(Block) ? sizeof(Block) : SIZE;

		/**
		 * Number of blocks that change hands at once, between 16 and 256: a thread keeps fewer than two batches, about 1 MiB.
		 **/
		static constexpr std::size_t BATCH_SIZE =
			std::min<std::size_t>(256, std::max<std::size_t>(16, (std::size_t{1} << 19) / BLOCK_SIZE));

		/**
		 * Most batches in the store, about 4 MiB of them and 256 at most; beyond them a batch goes back to the allocator.
		 **/
		static constexpr std::size_t MAX_BATCHES =
			std::min<std::size_t>(256, std::max<std::size_t>(4, (std::size_t{4} << 20) / (BLOCK_SIZE * BATCH_SIZE)));

		/**
		 * Take a free block of the current thread, or a new one.
		 * @return The block, BLOCK_SIZE bytes aligned for any standard type
		 **/
		static void* acquire() {
			if constexpr (!RECYCLE_BLOCKS) {
				return ::operator new(BLOCK_SIZE);
			} else {
				Block* const l_block = s_stock.m_free;
				if (l_block == nullptr) {
					return acquire_elsewhere();
				}
				s_stock.m_free = l_block->m_next;
				s_stock.m_count--;
				return l_block;
			}
		}

		/**
		 * Give a block back to the current thread, whatever thread took it.
		 * @param p_block A block from acquire
		 **/
		static void release(void* p_block) {
			if constexpr (!RECYCLE_BLOCKS) {
				::operator delete(p_block);
			} else {
				if (s_stock.m_is_closed) {
					::operator delete(p_block);
					return;
				}
				if (s_stock.m_free == nullptr) {
					// The first block kept by this thread makes sure that they are given back when the thread ends
					static thread_local Owner s_owner;
					(void) s_owner;
				}
				auto* const l_block = static_cast<Block*>(p_block);
				l_block->m_next = s_stock.m_free;
				s_stock.m_free = l_block;
				if (++s_stock.m_count == BATCH_SIZE) {
					if (s_stock.m_spare) {
						give(s_stock.m_spare);
					}
					s_stock.m_spare = std::exchange(s_stock.m_free, nullptr);
					s_stock.m_count = 0;
				}
			}
		}
	};

	/**
	 * Allocator whose single objects come from FreeBlocks: for objects made and dropped at a high rate, such as the
	 * agents and the JSON contents through std::allocate_shared. Arrays go to std::allocator. Not final: the standard containers of
	 * libstdc++ derive from their allocator.
	 **/
	template<typename T> class RecyclingAllocator {
	public:
		using value_type = T;

		static_assert(alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__, "the blocks only have the default alignment");

		/**
		 * Stateless allocator.
		 **/
		RecyclingAllocator() = default;

		/**
		 * Rebound copy, used by the standard containers and std::allocate_shared.
		 **/
		template<typename U> RecyclingAllocator(const RecyclingAllocator<U>&) noexcept {}

		/**
		 * Memory for p_count objects.
		 * @param p_count Number of objects
		 * @return The memory
		 **/
		[[nodiscard]] T* allocate(const std::size_t p_count) {
			if (p_count != 1) {
				return std::allocator<T>().allocate(p_count);
			}
			return static_cast<T*>(FreeBlocks<sizeof(T)>::acquire());
		}

		/**
		 * Give memory back, from any thread.
		 * @param p_pointer Memory from allocate
		 * @param p_count Number of objects it was allocated for
		 **/
		void deallocate(T* p_pointer, const std::size_t p_count) noexcept {
			if (p_count != 1) {
				std::allocator<T>().deallocate(p_pointer, p_count);
				return;
			}
			FreeBlocks<sizeof(T)>::release(static_cast<void*>(p_pointer));
		}

		/**
		 * Every instance can free what another allocated.
		 * @return True
		 **/
		friend bool operator==(const RecyclingAllocator&, const RecyclingAllocator&) noexcept { return true; }
	};

} // namespace cam
