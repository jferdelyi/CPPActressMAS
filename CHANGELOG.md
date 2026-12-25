# Changelog

No version is released yet. This page says what the first one will hold.

## Unreleased

**The core**
- The port of ActressMAS v3.1: environments, agents, messages, observables, three ways to run a turn.
- Messages that carry a text, a JSON value or bytes.
- Pause, one turn at a time, resume, from any thread.
- In parallel, the agents follow the order of their addition, no longer the one of the C#, which .NET does not guarantee.
  All the agents of a parallel turn see the others as they were when it began.
- A question asked from outside, with its answer or its deadline.

**Between programs**
- The environments of one machine meet with nothing to set up.
- Three network transports: Zenoh, MQTT, and the server of ActressMAS in C#.
- An agent moves with its state and its messages, and its origin keeps it until it has started on the other side.
- A documented protocol, version 1.4, with test vectors for another language.

**Around a running system**
- An administration channel: read a system, pause it, add, move and remove agents.
- Adapters for REST, with a token, and MQTT, over TLS.
- In Rust: `cam`, a command line; `cam-console`, a window; `cam-wanderers`, the window of an example.

**The examples**
- 17 examples, from one agent to a system drawn by another program.
- The examples of ActressMAS that run agents, ported line by line and compared with the original.
