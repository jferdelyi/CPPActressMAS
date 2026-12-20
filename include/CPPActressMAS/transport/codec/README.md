# CPPActressMAS: codecs

How an envelope, and the content of a message, become bytes on the wire. Every envelope codec writes the same 4-byte
header (magic, codec id, version); a transport uses one codec, chosen by the URL option `codec=` (`protobuf` by default).

| File | Role |
|---|---|
| `EnvelopeCodec.{h,cpp}` | The codec interface, the 4-byte envelope header, envelope validation, and the declaration of `make_codec`. |
| `Codecs.cpp` (in `src/`) | `make_codec` and `codec_names`: the only file that knows every codec, so that no codec depends on another. |
| `CompactCodec.{h,cpp}`, internal | Codec 1: fixed-width little-endian fields, no dependency. |
| `ProtobufCodec.{h,cpp}` | Codec 2, the default: the proto3 wire format of `envelope.proto`, written by hand (no libprotobuf). |
| `JsonCodec.{h,cpp}`, internal | Codec 3: readable JSON, bytes in base64 (`util/Base64`). |
| `envelope.proto` | Schema of the envelope (reference for the protobuf codec; not compiled by the project). |
| `ContentCodec.{h,cpp}` | Encoding of a message content at the network boundary: once when it leaves the node, once when it arrives. |

The binary vectors of each envelope codec are under `tests/unit/vectors/envelope/<codec>/v1/`.

Minor versions of the envelope (`version_minor`, the same major version for every codec):
- 1.0: the first version.
- 1.1: the name of the sender agent of a message (`sender_name`), so that a receiver names it once the sender is gone
  or when it lives in another environment. Compact: a text right after `sender_agent`, present from 1.1 only; protobuf:
  field 24, absent when empty; JSON: key `sender_name`, absent when empty. A 1.1 decoder reads a 1.0 envelope (no
  name). A compact 1.0 decoder refuses a 1.1 envelope (trailing bytes); protobuf and JSON 1.0 decoders ignore the name.
- 1.2: the kind of a presence (`kind`): an environment, or a client (a member of the space that hosts no agent, left
  out of the lists of environments). Compact: one byte at the end of the presence, present from 1.2 only and for a
  client only; protobuf: field 10 of the presence, absent for an environment; JSON: key `kind` (`"client"`), absent for
  an environment. A presence without a kind is that of an environment, so a 1.2 decoder reads the presences written
  before. A compact 1.1 decoder refuses the presence of a client (trailing bytes); protobuf and JSON 1.1 decoders ignore
  the kind and read a client as an environment.
- 1.3: the proof that a moved agent started (`AgentCommitted`, kind 10) and the hold of an acceptance (`hold_ms`, how
  long the destination keeps the agent waiting for its confirmation). Compact: four bytes at the end of the control,
  written only in a 1.3 envelope and not when 0; protobuf: field 5 of `AgentControl`, absent when 0; JSON: key
  `hold_ms`, absent when 0. A 1.3 decoder reads the envelopes written before (no hold). A destination announces a hold,
  and a proof, only to a 1.3 offer: a compact 1.2 decoder would refuse the hold (trailing bytes), and every 1.2 decoder
  refuses kind 10.
- 1.4: the positions of a confirmation (`delivered`): how far the origin had delivered the messages of network scope of
  each sender when the agent left it, so that the destination does not give them to the agent again. Compact: after the
  hold (written then even when 0), a count and, for each, the environment id, the epoch and the sequence, written only
  in a 1.4 envelope and not when empty; protobuf: field 6 of `AgentControl`, a repeated `StreamPosition`; JSON: key
  `delivered`, absent when empty. A 1.4 decoder reads the envelopes written before (no positions). An origin sends
  positions only to a destination whose acceptance is a 1.4 envelope: a compact 1.3 decoder would refuse them (trailing
  bytes); protobuf and JSON 1.3 decoders ignore them.
