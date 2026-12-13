# Host build for picoruby-midi_transport unit tests (transport registry,
# packet helpers, BLE-MIDI codec). No OS -- just gcc/clang + libc.
#
#     make            # build + run
#     make clean

CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wno-unused-parameter -std=c99 -I..
LDFLAGS ?=

TESTS = test_midi_transport test_midi_packet test_ble_midi_codec

all: run

test_midi_transport: ../src/midi_transport_registry.c test_midi_transport.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test_midi_packet: ../src/midi_packet.c test_midi_packet.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

test_ble_midi_codec: ../src/ble_midi_codec.c test_ble_midi_codec.c
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

run: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

clean:
	rm -f $(TESTS)

.PHONY: all run clean
