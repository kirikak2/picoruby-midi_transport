/*
 * Host tests: MIDI messages <-> USB-MIDI packets
 *   make -C host_test
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../include/midi_packet.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static uint8_t g_pkts[32][4];
static int g_n, g_refuse_at = -1;

static int sink(void *arg, uint8_t cin, uint8_t b1, uint8_t b2, uint8_t b3)
{
    (void)arg;
    if (g_n == g_refuse_at) return -1;
    g_pkts[g_n][0] = cin; g_pkts[g_n][1] = b1; g_pkts[g_n][2] = b2; g_pkts[g_n][3] = b3;
    g_n++;
    return 0;
}

static int pkt_is(int i, uint8_t cin, uint8_t b1, uint8_t b2, uint8_t b3)
{
    return g_pkts[i][0] == cin && g_pkts[i][1] == b1 && g_pkts[i][2] == b2 && g_pkts[i][3] == b3;
}

static int send(const uint8_t *b, size_t n) { g_n = 0; return midi_packet_send_message(b, n, sink, NULL); }

/* Reader source: the packets in g_pkts */
static int g_rd;
static int source(void *arg, uint8_t pkt[4])
{
    (void)arg;
    if (g_rd >= g_n) return 0;
    memcpy(pkt, g_pkts[g_rd++], 4);
    return 4;
}

int main(void)
{
    const uint8_t note_on[] = { 0x91, 60, 100 };
    CHECK(send(note_on, 3) == 0 && g_n == 1 && pkt_is(0, 0x9, 0x91, 60, 100));

    const uint8_t pc[] = { 0xC2, 5 };
    CHECK(send(pc, 2) == 0 && g_n == 1 && pkt_is(0, 0xC, 0xC2, 5, 0));

    const uint8_t clock[] = { 0xF8 };
    CHECK(send(clock, 1) == 0 && g_n == 1 && pkt_is(0, 0xF, 0xF8, 0, 0));

    const uint8_t spp[] = { 0xF2, 0x10, 0x01 };
    CHECK(send(spp, 3) == 0 && g_n == 1 && pkt_is(0, 0x3, 0xF2, 0x10, 0x01));

    const uint8_t mtc[] = { 0xF1, 0x23 };
    CHECK(send(mtc, 2) == 0 && g_n == 1 && pkt_is(0, 0x2, 0xF1, 0x23, 0));

    const uint8_t tune[] = { 0xF6 };
    CHECK(send(tune, 1) == 0 && g_n == 1 && pkt_is(0, 0x5, 0xF6, 0, 0));

    /* SysEx: 3 a packet, the end packet says how many */
    const uint8_t sx2[] = { 0xF0, 0xF7 };
    CHECK(send(sx2, 2) == 0 && g_n == 1 && pkt_is(0, 0x6, 0xF0, 0xF7, 0));
    const uint8_t sx6[] = { 0xF0, 1, 2, 3, 4, 0xF7 };
    CHECK(send(sx6, 6) == 0 && g_n == 2 && pkt_is(0, 0x4, 0xF0, 1, 2) && pkt_is(1, 0x7, 3, 4, 0xF7));
    const uint8_t sx7[] = { 0xF0, 1, 2, 3, 4, 5, 0xF7 };
    CHECK(send(sx7, 7) == 0 && g_n == 3 && pkt_is(1, 0x4, 3, 4, 5) && pkt_is(2, 0x5, 0xF7, 0, 0));

    /* A refusal stops it and comes back */
    g_refuse_at = 1;
    CHECK(send(sx7, 7) == -1 && g_n == 1);
    g_refuse_at = -1;

    CHECK(send(note_on, 0) == 0 && g_n == 0);

    /* Reader: packets back to bytes, reserved CINs skipped */
    g_n = 0;
    sink(NULL, 0x9, 0x90, 60, 100);
    sink(NULL, 0x0, 0x11, 0x22, 0x33);     /* reserved: carries nothing */
    sink(NULL, 0xF, 0xF8, 0, 0);
    sink(NULL, 0x4, 0xF0, 1, 2);
    sink(NULL, 0x6, 3, 0xF7, 0);
    const int want[] = { 0x90, 60, 100, 0xF8, 0xF0, 1, 2, 3, 0xF7 };
    midi_packet_reader_t r;
    midi_packet_reader_reset(&r);
    g_rd = 0;
    for (size_t i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
        int b = midi_packet_reader_next(&r, source, NULL);
        if (b != want[i]) { printf("FAIL reader byte %zu: %d != %d\n", i, b, want[i]); g_fail++; }
    }
    CHECK(midi_packet_reader_next(&r, source, NULL) == -1);

    CHECK(midi_packet_length(0x9) == 3 && midi_packet_length(0xF) == 1 && midi_packet_length(0x1) == 0);

    /* SysEx packets */
    CHECK(midi_packet_is_sysex(0x4, 0xF0) && midi_packet_is_sysex(0x4, 0x01));
    CHECK(midi_packet_is_sysex(0x6, 0x01) && midi_packet_is_sysex(0x7, 0x01));
    CHECK(midi_packet_is_sysex(0x5, 0xF7) && !midi_packet_is_sysex(0x5, 0xF6));
    CHECK(!midi_packet_is_sysex(0x9, 0x90) && !midi_packet_is_sysex(0xF, 0xF8));

    /* Byte stream -> packets */
    {
        static const uint8_t stream[] = {
            0x90, 60, 100, 62, 0,          /* note on, then running status */
            0xF0, 1, 2, 0xF8, 3, 4, 0xF7,  /* SysEx with a clock inside */
            0x05,                          /* data with no status: dropped */
            0xC1, 7,                       /* program change */
            0xF2, 0x10, 0x20,              /* song position */
            0xF3, 2,                       /* song select */
            0xF6,                          /* tune request */
            0xF0, 0xF7,                    /* empty SysEx */
            0xF0, 9, 0xB0, 7, 100,         /* SysEx cut short by a CC */
            0xF7,                          /* stray F7 */
            0xF0, 1, 2, 3, 0xF7,           /* SysEx ending with 1 byte */
            0xFE, 0xF9,                    /* active sensing, undefined */
        };
        static const uint8_t want[][4] = {
            { 0x9, 0x90, 60, 100 }, { 0x9, 0x90, 62, 0 },
            { 0x4, 0xF0, 1, 2 }, { 0xF, 0xF8, 0, 0 }, { 0x7, 3, 4, 0xF7 },
            { 0xC, 0xC1, 7, 0 },
            { 0x3, 0xF2, 0x10, 0x20 },
            { 0x2, 0xF3, 2, 0 },
            { 0x5, 0xF6, 0, 0 },
            { 0x6, 0xF0, 0xF7, 0 },
            { 0x7, 0xF0, 9, 0xF7 }, { 0xB, 0xB0, 7, 100 },
            { 0x4, 0xF0, 1, 2 }, { 0x6, 3, 0xF7, 0 },
            { 0xF, 0xFE, 0, 0 },
        };
        const int nwant = (int)(sizeof(want) / sizeof(want[0]));
        midi_packet_parser_t p;
        midi_packet_parser_reset(&p);
        uint8_t got[64][4];
        int n = 0;
        for (size_t i = 0; i < sizeof(stream); i++) {
            uint8_t out[2][4];
            int k = midi_packet_parse_byte(&p, stream[i], out);
            for (int j = 0; j < k && n < 64; j++) memcpy(got[n++], out[j], 4);
        }
        CHECK(n == nwant);
        for (int i = 0; i < n && i < nwant; i++) {
            if (memcmp(got[i], want[i], 4) != 0) {
                printf("FAIL parse packet %d: %02X %02X %02X %02X\n", i,
                       got[i][0], got[i][1], got[i][2], got[i][3]);
                g_fail++;
            }
        }

        /* A long SysEx goes out as it comes, three bytes a packet */
        midi_packet_parser_reset(&p);
        int packets = 0, ends = 0, bytes = 0;
        uint8_t out[2][4];
        packets += midi_packet_parse_byte(&p, 0xF0, out);
        for (int i = 0; i < 1000; i++) {
            int k = midi_packet_parse_byte(&p, (uint8_t)(i & 0x7F), out);
            packets += k;
            if (k) bytes += 3;
        }
        int k = midi_packet_parse_byte(&p, 0xF7, out);
        packets += k;
        if (k == 1 && out[0][0] >= 0x5 && out[0][0] <= 0x7) { ends++; bytes += out[0][0] - 0x4; }
        CHECK(ends == 1 && bytes == 1002 && packets == 334);
    }

    if (g_fail) { printf("%d failed\n", g_fail); return 1; }
    printf("all packet tests passed\n");
    return 0;
}
