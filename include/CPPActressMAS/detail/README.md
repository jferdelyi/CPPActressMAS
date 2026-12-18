# CPPActressMAS: internals

The internals of the library, which the user does not handle: the agents of an environment and its turns, the threads of
the `Parallel` mode, the queues and the memory of the messages. Namespace `cam`, no dependency. These headers are public
because the classes of the user hold these objects by value (`Environment`, `Agent`, `Message`), not to be included by
a program; `Admin.h` and `TestHooks.h`, which only the core and its tests include, are internal, in
`src/CPPActressMAS/detail/`.

| File | Role |
|---|---|
| `AgentCollection.{h,cpp}` | The agents of one environment, in insertion order (a `Parallel` environment also keeps the order of the C#, `DotnetConcurrentOrder`, for its turns and its listings: additions and stops are recorded as ranked events in parts per thread, without a common lock, and replayed by the next reader), with the name index and the agents added during a turn; runs one turn in the chosen mode (`Sequential`, `SequentialRandom`, `Parallel`) and removes the dead agents at the turn boundary: during a turn its collections never change, a stopped or removed agent is only marked, no longer counted. An agent on the move is kept apart with its mailbox (`freeze`), out of the turns, the counts and the searches, until its destination proves that it started (`drop_frozen`) or releases it (`thaw`). |
| `DotnetConcurrentOrder.{h,cpp}` | The order of a `ConcurrentDictionary<string, ...>` of .NET, the one of the agents of a parallel environment in the C#: its table replayed without the values (the non-randomized string hash, 37 buckets, locks per processor and their budget, growth, fall back to the randomized hash after more than 100 collisions). |
| `TurnPool.{h,cpp}` | Persistent threads of the `Parallel` mode: one wake-up per turn, agents taken one by one through an atomic index, the calling thread working too; the exceptions of the agents leave the turn together, in an `AggregateException`. |
| `MPSCQueue.hpp` | Lock-free queue, several producers and one consumer: the messages of each agent, and the agents added during a turn. Its nodes come from `FreeBlocks`, so a warm queue allocates nothing. |
| `RecyclingAllocator.hpp` | `FreeBlocks`: memory blocks of one size kept by each thread, reused at the next request, freed when the thread ends (the messages and the queue nodes take theirs from it); `RecyclingAllocator`, the allocator of the agents, the JSON contents and the name index. |
| `Admin.{h,cpp}`, internal | The answers of the administration channel (`cam-admin`, `docs/ADMIN.md`): checks a request and the role of its sender (reading needs `read`, acting needs `act`), and builds the answer about an environment, its agents, one agent or its agent types from what the environment gathers or did at its turn boundary. |
| `TestHooks.{h,cpp}`, internal | Points where a test acts in the middle of the work of the core, empty outside the tests: `set_before_serve` sets the function called on the serving thread before an adapter receives its messages (a test detaches the adapter there). |
| `Member.{h,cpp}` | The member of the space: what joins a space (its id, its endpoints and their connection, its requests and the routes of their replies, its adapters, its presence with its kind and the directory, its wait for work). An environment and a client each hold one; it asks its host, through `MemberHost`, for what differs: apply a message or a migration, list its agents, its handlers. Its directory keeps the clients to route to them; its list of environments and the handlers leave them out. |
