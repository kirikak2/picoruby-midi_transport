# picoruby-midi_transport

The registry and helpers that MIDI transport gems for PicoRuby share. C only:
it defines no Ruby class.

A transport gem (USB-MIDI host or device, UART / DIN MIDI, BLE-MIDI, a synth)
registers itself here and reports what happens to it. Whoever uses the
transports -- [picoruby-midi](https://github.com/kirikak2/picoruby-midi)'s
input task, routes and note scheduler -- finds them here and listens. A
transport gem therefore depends on this gem only, and builds and runs without
picoruby-midi: with picoruby-midibase, say, where nobody listens and the
registry just sits there.

```
picoruby-midi ─────┐
                   ├─→ picoruby-midi_transport
transport gems ────┘
```

Everything is plain C with no OS behind it.

## Registry (`include/midi_transport.h`)

A transport is a `midi_transport_t`: an op-table (`send_packet`,
`read_bytes`, `bytes_available`, `is_connected`, `transport_id`, and an
optional `start_input` for one that must be told to receive) and a context.
Each gets one bit of a 16-bit `midi_tmask_t`: the lowest free one when it
registers. No bit is reserved, so a bit says nothing about which transport
holds it and may differ from one start to the next -- a transport tells its
own (its gem's `*_transport_bit()`, `transport_id` in Ruby), and what is kept
across starts goes by names, not bits.

```c
static const midi_transport_t my_transport = { &my_ops, NULL };

midi_tmask_t bit = MIDI_transport_register_with(&my_transport,
                                                MIDI_TRANSPORT_F_PACKET_SOURCE);
```

- `MIDI_transport_register` / `_register_with(t, flags)`: the lowest free
  bit, or 0 when full; the same transport again gets the bit it has
- `MIDI_transport_get` / `_flags` / `_with_flags` / `_unregister`
- `MIDI_transport_send(mask, cable, cin, b1, b2, b3)`: one USB-MIDI packet to
  every transport in `mask`

Flags say what a transport asks of whoever reads it:

| Flag | Meaning |
|---|---|
| `MIDI_TRANSPORT_F_PACKET_SOURCE` | read it for its input; `read_bytes()` hands out whole 4-byte packets |
| `MIDI_TRANSPORT_F_BYTE_SOURCE` | read it for its input; `read_bytes()` hands out the MIDI byte stream (a UART), which the reader parses |
| `MIDI_TRANSPORT_F_TRACK_CLOCK` | measure the tempo of a MIDI clock it receives |

A reader calls `start_input` (when the transport has one) before it starts
reading, as when a route first starts from it: a UART starts its receive
task there.

## Events

```c
MIDI_transport_notify(bit, MIDI_TRANSPORT_EV_CONNECTED);
```

| Event | When |
|---|---|
| `MIDI_TRANSPORT_EV_REGISTERED` / `_UNREGISTERED` | sent by the registry itself |
| `MIDI_TRANSPORT_EV_CONNECTED` / `_DISCONNECTED` | the device behind the bit came / went |
| `MIDI_TRANSPORT_EV_DATA_READY` | input is ready now (wake whoever polls it) |

There is one listener (`MIDI_transport_set_listener`), picoruby-midi when it
is in the build. Without one, `MIDI_transport_notify` does nothing. Setting a
listener replays `REGISTERED` for what is registered already. The listener
may be called from any task or a timer callback and must be quick.

## Packets (`include/midi_packet.h`)

For transports that carry 4-byte USB-MIDI packets but are also driven by a
byte-stream layer (picoruby-midibase's `getevent` / `putevent`):

- `midi_packet_send_message(bytes, n, send, arg)`: one whole message (a
  SysEx with its F0 / F7) into its packets
- `midi_packet_reader_next(reader, read, arg)`: packets back to the MIDI
  bytes they carry, one at a time
- `midi_packet_length(cin)`
- `midi_packet_is_sysex(cin, b1)`: whether a packet is part of a SysEx
  (CIN 4 / 6 / 7, and 5 when it carries the F7)
- `midi_packet_parse_byte(parser, byte, out)`: a MIDI byte stream (a UART)
  into packets as they become whole -- running status, System Common,
  realtime wherever it falls, and SysEx three bytes a packet as it arrives

## BLE-MIDI codec (`include/ble_midi_codec.h`)

BLE-MIDI 1.0 packets to and from USB-MIDI packets, the clock-sync that
spaces received messages as the sender did, and the service and
characteristic UUIDs. Shared by picoruby-ble_midi_device and
picoruby-ble_midi_host.

## Timed packet ring (`include/midi_timed_ring.h`, `ports/esp32/`)

For a transport whose input arrives in bursts (BLE-MIDI, per connection
event): packets go in with the time they may be read (and the time they were
sent), the ring calls the wake function given to `midi_timed_ring_new` when
they come due -- the transport reports `MIDI_TRANSPORT_EV_DATA_READY` there --
and `midi_timed_ring_read` hands out what is due.
`midi_timed_ring_pop_now` takes the oldest at once with its sent time
instead, for a reader that wants it so (picoruby-midibase). ESP32 only: it
uses esp_timer, and puts its buffers in PSRAM when there is some.

## Build

```ruby
conf.gem github: 'kirikak2/picoruby-midi_transport'
```

A gem that uses it declares `spec.add_dependency 'picoruby-midi_transport'`,
which puts `include/` on its include path. Code built outside the mruby
build (an ESP-IDF component compiling a gem's `ports/`) adds `include/`
itself. A user of the timed ring also compiles
`ports/esp32/midi_timed_ring.c` there.

## Tests

```
make -C host_test
```

## License

MIT
