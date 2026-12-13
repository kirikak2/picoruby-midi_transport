/*
 * picoruby-midi_transport - MIDI messages <-> USB-MIDI packets
 *
 * Transports that carry 4-byte USB-MIDI event packets
 * ([cable << 4 | CIN][b1][b2][b3]) and are also driven by a byte-stream
 * layer (picoruby-midibase: getevent parses bytes, putevent encodes whole
 * messages) need both directions:
 *
 *   midi_packet_send_message()   one whole message -> its packets
 *   midi_packet_reader_next()    packets -> the MIDI bytes they carry
 *
 * Plain C, no OS (host tests: host_test/test_midi_packet.c).
 */

#ifndef MIDI_PACKET_DEFINED_H_
#define MIDI_PACKET_DEFINED_H_

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* MIDI bytes a packet with this Code Index Number carries (0 for the
 * reserved CINs 0 and 1) */
uint8_t midi_packet_length(uint8_t cin);

/* Sends one packet (the cable is the caller's). 0 on success. */
typedef int (*midi_packet_send_fn)(void *arg, uint8_t cin, uint8_t b1, uint8_t b2, uint8_t b3);

/* Split one whole message -- status byte first, a SysEx with its F0 and F7,
 * as picoruby-midibase's MIDIBASE.encode makes it -- into packets and send
 * them in order. Stops at the first packet `send` refuses and returns its
 * value; 0 when all went. A message with no known status goes a byte a
 * packet (CIN 0xF). */
int midi_packet_send_message(const uint8_t *bytes, size_t n,
                             midi_packet_send_fn send, void *arg);

/* Reads one 4-byte packet into `pkt`; returns how many bytes it read
 * (4, or less when there is none). */
typedef int (*midi_packet_read_fn)(void *arg, uint8_t pkt[4]);

/* Hands out the MIDI bytes of the packets `read` returns, one at a time. */
typedef struct {
    uint8_t bytes[3];
    uint8_t len, pos;
} midi_packet_reader_t;

static inline void midi_packet_reader_reset(midi_packet_reader_t *r) { r->len = r->pos = 0; }

/* The next MIDI byte, or -1 when `read` has no packet. Packets of the
 * reserved CINs carry nothing and are skipped. */
int midi_packet_reader_next(midi_packet_reader_t *r, midi_packet_read_fn read, void *arg);

#ifdef __cplusplus
}
#endif

#endif /* MIDI_PACKET_DEFINED_H_ */
