# The codecs

How an envelope, and the content of its message, become bytes. A transport uses one codec: `protobuf`, unless
`NetworkConfig::m_codec` says otherwise.

| File | What it holds |
|---|---|
| `EnvelopeCodec.h` | the interface of a codec, the 4 bytes that start every envelope, the checks of an envelope, `make_codec` |
| `ProtobufCodec.h` | the default, written by hand: no protobuf library |
| `envelope.proto` | its schema, for who reads it in another language |
| `ContentCodec.h` | the content of a message: encoded once when it leaves, decoded once when it arrives |

Two more codecs are internal, in `src/CPPActressMAS/transport/codec/`: `CompactCodec.h`, with fixed fields, and `JsonCodec.h`,
readable. `Codecs.cpp`, beside them, is the only file that knows all three.

The format, and what each version from 1.0 to 1.4 added: [docs/PROTOCOL.md](../../../../docs/PROTOCOL.md). Its test vectors:
`tests/unit/vectors/envelope/`.
