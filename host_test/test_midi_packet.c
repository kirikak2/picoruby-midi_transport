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

    if (g_fail) { printf("%d failed\n", g_fail); return 1; }
    printf("all packet tests passed\n");
    return 0;
}
