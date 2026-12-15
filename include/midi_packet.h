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

/* Whether a packet is part of a SysEx: CIN 4 (start / continue), 6 and 7
 * (end with 2 / 3 bytes), and 5 when it carries the end (F7) -- CIN 5 is
 * also a 1-byte System Common (Tune Request). */
static inline int midi_packet_is_sysex(uint8_t cin, uint8_t b1)
{
    cin &= 0x0F;
    return cin == 0x4 || cin == 0x6 || cin == 0x7 || (cin == 0x5 && b1 == 0xF7);
}

/* A MIDI byte stream (a UART / DIN input) -> USB-MIDI packets, as they
 * become whole:
 *
 *   midi_packet_parser_t p;
 *   midi_packet_parser_reset(&p);
 *   uint8_t pkts[2][4];
 *   for each byte b:
 *       int n = midi_packet_parse_byte(&p, b, pkts);
 *       for (int i = 0; i < n; i++) forward(pkts[i]);   // pkts[i][0] = CIN (cable 0)
 *
 * Running status is followed (each message goes out with its status byte),
 * realtime bytes (F8..FF) go out at once wherever they fall -- inside
 * another message or a SysEx too -- and a SysEx goes out three bytes a
 * packet as it arrives (no length limit). A SysEx cut short by another
 * status byte is closed with an F7 first (the second packet then). Data
 * bytes without a status, a stray F7 and the undefined F4 / F5 / F9 / FD
 * are dropped. */
typedef struct {
    uint8_t status;   /* running status (0: none) */
    uint8_t need;     /* data bytes the status takes */
    uint8_t buf[3];
    uint8_t pos;      /* bytes in buf */
    uint8_t sysex;    /* inside a SysEx */
} midi_packet_parser_t;

static inline void midi_packet_parser_reset(midi_packet_parser_t *p)
{
    p->status = p->need = p->pos = p->sysex = 0;
}

/* Feed one byte; returns how many packets (0..2) it completed into `out`. */
int midi_packet_parse_byte(midi_packet_parser_t *p, uint8_t byte, uint8_t out[2][4]);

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
