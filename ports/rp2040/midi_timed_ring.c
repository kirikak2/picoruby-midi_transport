/*
 * picoruby-midi_transport - timed packet ring (RP2040 / RP2350). See
 * include/midi_timed_ring.h.
 *
 * The same ring as the ESP32 port's, without its timer: on the pico-sdk the
 * readers poll (picoruby-midi's MIDI_task(), picoruby-midibase's getevent),
 * so a packet becomes readable when its time has come and nothing has to
 * wake anyone then. `wake` is still called from commit when something is
 * due already.
 *
 * head / tail are free-running counters (index = counter & mask). Producer
 * and consumer may be in thread context or an interrupt handler: every
 * access is under save_and_disable_interrupts (one core).
 *
 * Times are time_us_64() microseconds.
 */

#include <stdlib.h>
#include <string.h>

#include "pico/time.h"
#include "hardware/sync.h"

#include "midi_timed_ring.h"

/* Due within this of its time */
#define DUE_SLACK_US 200

struct midi_timed_ring {
    uint8_t (*pkt)[4];
    int64_t *at;
    int64_t *sent;
    midi_timed_ring_wake_fn wake;
    void *wake_arg;
    uint32_t mask;
    uint32_t head, tail;
};

static inline int64_t now_us(void)
{
    return (int64_t)time_us_64();
}

midi_timed_ring_t *midi_timed_ring_new(uint32_t packets, const char *name,
                                       midi_timed_ring_wake_fn wake, void *arg)
{
    (void)name;
    uint32_t n = 1;
    while (n < packets) n <<= 1;
    midi_timed_ring_t *r = calloc(1, sizeof(*r));
    if (r == NULL) return NULL;
    r->pkt = calloc(n, 4);
    r->at = calloc(n, sizeof(int64_t));
    r->sent = calloc(n, sizeof(int64_t));
    if (r->pkt == NULL || r->at == NULL || r->sent == NULL) {
        midi_timed_ring_free(r);
        return NULL;
    }
    r->mask = n - 1;
    r->wake = wake;
    r->wake_arg = arg;
    return r;
}

void midi_timed_ring_free(midi_timed_ring_t *r)
{
    if (r == NULL) return;
    free(r->pkt);
    free(r->at);
    free(r->sent);
    free(r);
}

bool midi_timed_ring_push(midi_timed_ring_t *r, const uint8_t pkt[4], int64_t at_us,
                          int64_t sent_us)
{
    bool ok;
    uint32_t irq = save_and_disable_interrupts();
    ok = r->head - r->tail <= r->mask;
    if (ok) {
        uint32_t i = r->head & r->mask;
        memcpy(r->pkt[i], pkt, 4);
        r->at[i] = at_us;
        r->sent[i] = sent_us;
        r->head++;
    }
    restore_interrupts(irq);
    return ok;
}

void midi_timed_ring_commit(midi_timed_ring_t *r)
{
    if (r->wake && midi_timed_ring_bytes_due(r) > 0) r->wake(r->wake_arg);
}

void midi_timed_ring_clear(midi_timed_ring_t *r)
{
    uint32_t irq = save_and_disable_interrupts();
    r->tail = r->head;
    restore_interrupts(irq);
}

int midi_timed_ring_bytes_due(midi_timed_ring_t *r)
{
    int64_t now = now_us();
    uint32_t n = 0;
    uint32_t irq = save_and_disable_interrupts();
    for (uint32_t c = r->tail; c != r->head && r->at[c & r->mask] <= now + DUE_SLACK_US; c++) {
        n++;
        if (n >= 64) break;         /* enough to say "read" */
    }
    restore_interrupts(irq);
    return (int)(n * 4);
}

int midi_timed_ring_read(midi_timed_ring_t *r, uint8_t *buf, size_t maxlen)
{
    int64_t now = now_us();
    size_t n = 0;
    uint32_t irq = save_and_disable_interrupts();
    while (n + 4 <= maxlen && r->tail != r->head
           && r->at[r->tail & r->mask] <= now + DUE_SLACK_US) {
        memcpy(buf + n, r->pkt[r->tail & r->mask], 4);
        r->tail++;
        n += 4;
    }
    restore_interrupts(irq);
    return (int)n;
}

bool midi_timed_ring_pop_now(midi_timed_ring_t *r, uint8_t pkt[4], int64_t *sent_us)
{
    bool ok;
    uint32_t irq = save_and_disable_interrupts();
    ok = r->tail != r->head;
    if (ok) {
        uint32_t i = r->tail & r->mask;
        memcpy(pkt, r->pkt[i], 4);
        if (sent_us) *sent_us = r->sent[i];
        r->tail++;
    }
    restore_interrupts(irq);
    return ok;
}

uint32_t midi_timed_ring_count(midi_timed_ring_t *r)
{
    uint32_t irq = save_and_disable_interrupts();
    uint32_t n = r->head - r->tail;
    restore_interrupts(irq);
    return n;
}
