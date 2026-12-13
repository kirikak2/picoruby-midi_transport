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

#define LOG_MAX 32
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
    CHECK(MIDI_transport_register_at_with(MIDI_TRANSPORT_BIT_USB_HOST, &ta, MIDI_TRANSPORT_F_PACKET_SOURCE) == 0);
    CHECK(MIDI_transport_register_at(MIDI_TRANSPORT_BIT_USB_HOST, &ta) == 0);     /* the same again: no-op */
    CHECK(MIDI_transport_register_at(MIDI_TRANSPORT_BIT_USB_HOST, &tb) == -1);    /* taken */
    CHECK(MIDI_transport_register_at(0x03, &tb) == -1);                           /* not one bit */
    MIDI_transport_notify(MIDI_TRANSPORT_BIT_USB_HOST, MIDI_TRANSPORT_EV_CONNECTED);
    CHECK(MIDI_transport_flags(MIDI_TRANSPORT_BIT_USB_HOST) == MIDI_TRANSPORT_F_PACKET_SOURCE);

    /* A listener hears what is registered already */
    MIDI_transport_set_listener(listener, &g_nlog);
    CHECK(g_nlog == 1);
    CHECK(g_log[0].bit == MIDI_TRANSPORT_BIT_USB_HOST && g_log[0].ev == MIDI_TRANSPORT_EV_REGISTERED);

    /* Dynamic bits, with flags */
    midi_tmask_t b = MIDI_transport_register_with(&tb, MIDI_TRANSPORT_F_PACKET_SOURCE | MIDI_TRANSPORT_F_TRACK_CLOCK);
    CHECK(b == MIDI_TRANSPORT_FIRST_DYNAMIC_BIT);
    CHECK(MIDI_transport_register(&tb) == b);                                     /* again: same bit */
    midi_tmask_t c = MIDI_transport_register(&tc);
    CHECK(c == (midi_tmask_t)(MIDI_TRANSPORT_FIRST_DYNAMIC_BIT << 1));
    CHECK(g_nlog == 3);
    CHECK(g_log[1].bit == b && g_log[1].ev == MIDI_TRANSPORT_EV_REGISTERED);
    CHECK(g_log[2].bit == c && g_log[2].ev == MIDI_TRANSPORT_EV_REGISTERED);
    CHECK(MIDI_transport_flags(c) == 0);
    CHECK(MIDI_transport_with_flags(MIDI_TRANSPORT_F_PACKET_SOURCE) == (MIDI_TRANSPORT_BIT_USB_HOST | b));
    CHECK(MIDI_transport_with_flags(MIDI_TRANSPORT_F_PACKET_SOURCE | MIDI_TRANSPORT_F_TRACK_CLOCK) == b);
    CHECK(MIDI_transport_with_flags(0) == (MIDI_TRANSPORT_BIT_USB_HOST | b | c));

    /* Events */
    MIDI_transport_notify(b, MIDI_TRANSPORT_EV_CONNECTED);
    MIDI_transport_notify(b, MIDI_TRANSPORT_EV_DATA_READY);
    MIDI_transport_notify(0, MIDI_TRANSPORT_EV_DATA_READY);                       /* no bit: dropped */
    CHECK(g_nlog == 5);
    CHECK(g_log[3].bit == b && g_log[3].ev == MIDI_TRANSPORT_EV_CONNECTED);
    CHECK(g_log[4].bit == b && g_log[4].ev == MIDI_TRANSPORT_EV_DATA_READY);

    /* Send */
    MIDI_transport_send(MIDI_TRANSPORT_BIT_USB_HOST | b | c | 0x4000, 0, 9, 0x90, 60, 100);
    CHECK(sent_a == 1 && sent_b == 2);

    /* Unregister */
    MIDI_transport_unregister(c);
    CHECK(MIDI_transport_get(c) == NULL && MIDI_transport_flags(c) == 0);
    CHECK(g_nlog == 6 && g_log[5].bit == c && g_log[5].ev == MIDI_TRANSPORT_EV_UNREGISTERED);
    MIDI_transport_unregister(c);                                                 /* nothing there: silent */
    CHECK(g_nlog == 6);

    /* Without the listener nothing is heard */
    MIDI_transport_set_listener(NULL, NULL);
    MIDI_transport_notify(b, MIDI_TRANSPORT_EV_DISCONNECTED);
    CHECK(g_nlog == 6);

    if (g_fail) { printf("%d failed\n", g_fail); return 1; }
    printf("all transport registry tests passed\n");
    return 0;
}
