# Changelog

No version is released yet. This page says what the first one will hold.

## Unreleased

**The core**
- The port of ActressMAS v3.1: environments, agents, messages, three ways to run a turn.
- What an agent shows and looks at, and what an environment shares, are types of the program, in place of the
  observables and the global data of the C#.
- An agent is told of what the others change, with `watch`, instead of looking at all of them at each turn.
- Messages that carry a text, a JSON value or bytes.
- Pause, one turn at a time, resume, from any thread.
- In parallel, the agents follow the order of their addition, no longer the one of the C#, which .NET does not guarantee.
  All the agents of a parallel turn see the others as they were when it began.
- A question asked from outside or by an agent, with its answers or its deadline.
- An environment declares the requests it answers to the outside, itself or through an agent that stays hidden.
- An agent is private; `make_public` opens one to the outside, by its name and its id.
- A conversation id on every message, as in the C#.
- A simulation in the background, one source of draws, and lines printed whole from any thread.
- Spaces for the agents that stand somewhere: a grid, a plane, or one of yours, for which you write the geometry alone.
  The agents around, a ground, a picture for a window. The others do without.
- An option, `CAM_MIMALLOC`, for the programs that want a faster allocator.

**Between programs**
- The environments of a program meet with nothing to set up, and those of one machine when they ask for it.
- Three network transports: Zenoh, MQTT, and the server of ActressMAS in C#.
- Certificates on every path that can have them: Zenoh, MQTT, and HTTPS for the REST adapter.
- An agent that comes from a network enters only if its type is registered.
- A Zenoh program whose meeting point is its own machine is reached from this machine only.
- With ActressMAS in C#: messages, questions and conversations both ways; what does not cross is refused at once.
- An agent moves with its state and its messages, and its origin keeps it until it has started on the other side.
- A documented protocol, version 1.5, with test vectors for another language.

**Around a running system**
- An administration channel: read a system, pause it, add, move and remove agents, write to one.
- Adapters for REST, with a token or certificates, and MQTT, over TLS.
- In Rust: `cam`, a command line; `cam-console`, a window; `cam-wanderers`, the window of an example.
- The console shows its figures and its first environment together in the smallest window, 960 by 540.

**The examples**
- 21 examples, from one agent to a flock in a window and a system drawn by another program.
- The examples of ActressMAS that run agents, ported line by line and compared with the original.
