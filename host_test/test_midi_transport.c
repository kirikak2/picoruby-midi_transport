/*
 * Host tests: transport registry, flags and events
 *   make -C host_test
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../include/midi_transport.h"

static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static int sent_a, sent_b;
static int send_a(void *ctx, uint8_t cable, uint8_t cin, uint8_t b1, uint8_t b2, uint8_t b3)
{ (void)ctx; (void)cable; (void)cin; (void)b1; (void)b2; (void)b3; sent_a++; return 0; }
static int send_b(void *ctx, uint8_t cable, uint8_t cin, uint8_t b1, uint8_t b2, uint8_t b3)
{ (void)ctx; (void)cable; (void)cin; (void)b1; (void)b2; (void)b3; sent_b++; return 0; }
static bool conn(void *ctx) { (void)ctx; return true; }

static const midi_transport_ops_t ops_a = { .send_packet = send_a, .is_connected = conn };
static const midi_transport_ops_t ops_b = { .send_packet = send_b, .is_connected = conn };
static const midi_transport_t ta = { &ops_a, NULL }, tb = { &ops_b, NULL }, tc = { &ops_b, (void *)1 };

#define LOG_MAX 64
static struct { midi_tmask_t bit; midi_transport_event_t ev; } g_log[LOG_MAX];
static int g_nlog;
static void listener(midi_tmask_t bit, midi_transport_event_t ev, void *arg)
{
    CHECK(arg == (void *)&g_nlog);
    if (g_nlog < LOG_MAX) { g_log[g_nlog].bit = bit; g_log[g_nlog].ev = ev; g_nlog++; }
}

int main(void)
{
    /* Before a listener: registering and reporting work, nobody hears */
    midi_tmask_t a = MIDI_transport_register_with(&ta, MIDI_TRANSPORT_F_PACKET_SOURCE);
    CHECK(a == 0x01);                                                             /* no bit is reserved */
    CHECK(MIDI_transport_register(&ta) == a);                                     /* the same again: its bit */
    MIDI_transport_notify(a, MIDI_TRANSPORT_EV_CONNECTED);
    CHECK(MIDI_transport_flags(a) == MIDI_TRANSPORT_F_PACKET_SOURCE);

    /* A listener hears what is registered already */
    MIDI_transport_set_listener(listener, &g_nlog);
    CHECK(g_nlog == 1);
    CHECK(g_log[0].bit == a && g_log[0].ev == MIDI_TRANSPORT_EV_REGISTERED);

    /* The next free bits, with flags */
    midi_tmask_t b = MIDI_transport_register_with(&tb, MIDI_TRANSPORT_F_BYTE_SOURCE | MIDI_TRANSPORT_F_TRACK_CLOCK);
    CHECK(b == 0x02);
    midi_tmask_t c = MIDI_transport_register(&tc);
    CHECK(c == 0x04);
    CHECK(g_nlog == 3);
    CHECK(g_log[1].bit == b && g_log[1].ev == MIDI_TRANSPORT_EV_REGISTERED);
    CHECK(g_log[2].bit == c && g_log[2].ev == MIDI_TRANSPORT_EV_REGISTERED);
    CHECK(MIDI_transport_flags(c) == 0);
    CHECK(MIDI_transport_with_flags(MIDI_TRANSPORT_F_PACKET_SOURCE) == a);
    CHECK(MIDI_transport_with_flags(MIDI_TRANSPORT_F_BYTE_SOURCE | MIDI_TRANSPORT_F_TRACK_CLOCK) == b);
    CHECK(MIDI_transport_with_flags(0) == (a | b | c));

    /* Events */
    MIDI_transport_notify(b, MIDI_TRANSPORT_EV_CONNECTED);
    MIDI_transport_notify(b, MIDI_TRANSPORT_EV_DATA_READY);
    MIDI_transport_notify(0, MIDI_TRANSPORT_EV_DATA_READY);                       /* no bit: dropped */
    CHECK(g_nlog == 5);
    CHECK(g_log[3].bit == b && g_log[3].ev == MIDI_TRANSPORT_EV_CONNECTED);
    CHECK(g_log[4].bit == b && g_log[4].ev == MIDI_TRANSPORT_EV_DATA_READY);

    /* Send */
    MIDI_transport_send(a | b | c | 0x4000, 0, 9, 0x90, 60, 100);
    CHECK(sent_a == 1 && sent_b == 2);

    /* Unregister: the bit is free for the next one */
    MIDI_transport_unregister(b);
    CHECK(MIDI_transport_get(b) == NULL && MIDI_transport_flags(b) == 0);
    CHECK(g_nlog == 6 && g_log[5].bit == b && g_log[5].ev == MIDI_TRANSPORT_EV_UNREGISTERED);
    MIDI_transport_unregister(b);                                                 /* nothing there: silent */
    CHECK(g_nlog == 6);
    CHECK(MIDI_transport_register(&tb) == b);                                     /* the lowest free bit */
    CHECK(g_nlog == 7);

    /* Full: 16 bits, then 0 */
    static midi_transport_t more[16];
    int got = 0;
    for (int i = 0; i < 16; i++) {
        more[i].ops = &ops_a;
        more[i].ctx = (void *)(intptr_t)(100 + i);
        if (MIDI_transport_register(&more[i]) != 0) got++;
    }
    CHECK(got == MIDI_TRANSPORT_REGISTRY_SIZE - 3);

    /* Without the listener nothing is heard */
    int before = g_nlog;
    MIDI_transport_set_listener(NULL, NULL);
    MIDI_transport_notify(a, MIDI_TRANSPORT_EV_DISCONNECTED);
    CHECK(g_nlog == before);

    if (g_fail) { printf("%d failed\n", g_fail); return 1; }
    printf("all transport registry tests passed\n");
    return 0;
}
