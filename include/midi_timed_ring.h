/*
 * picoruby-midi_transport - timed packet ring (ports/esp32)
 *
 * A ring of 4-byte USB-MIDI packets, each with the time it may be read. A
 * transport whose input arrives in bursts (BLE-MIDI: per connection event)
 * puts its packets in with the times they should be passed on
 * (ble_midi_sync_release) and reads them as its packet source; the ring
 * calls `wake` when the next one is due (the transport reports
 * MIDI_TRANSPORT_EV_DATA_READY there, which wakes picoruby-midi's input
 * task), so the spacing does not depend on the reader's polling period.
 *
 * Each packet also keeps the time it was sent (ble_midi_sync_sent_us). A
 * reader that wants every packet at once with that time instead
 * (picoruby-midibase) pops them with midi_timed_ring_pop_now.
 *
 *   one producer : midi_timed_ring_push ... midi_timed_ring_commit
 *   one consumer : midi_timed_ring_bytes_due / midi_timed_ring_read,
 *                  or midi_timed_ring_pop_now
 *
 * Times are esp_timer_get_time() microseconds and must not go backward.
 */

#ifndef MIDI_TIMED_RING_DEFINED_H_
#define MIDI_TIMED_RING_DEFINED_H_

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct midi_timed_ring midi_timed_ring_t;

/* Called (from the ring's timer, or the producer's commit) when packets
 * become due. Must be quick. */
typedef void (*midi_timed_ring_wake_fn)(void *arg);

/* `packets` is rounded up to a power of two. The buffers may be in PSRAM.
 * `wake` may be NULL. NULL when out of memory. */
midi_timed_ring_t *midi_timed_ring_new(uint32_t packets, const char *name,
                                       midi_timed_ring_wake_fn wake, void *arg);

/* Not while either side may still use it. NULL is fine. */
void midi_timed_ring_free(midi_timed_ring_t *r);

/* Producer: `at_us` is when it may be read, `sent_us` when it was sent.
 * false (dropped) when full. Visible after commit. */
bool midi_timed_ring_push(midi_timed_ring_t *r, const uint8_t pkt[4], int64_t at_us,
                          int64_t sent_us);
/* Producer: after a burst of pushes. Calls `wake` for what is due now and
 * sets the timer for the next one. */
void midi_timed_ring_commit(midi_timed_ring_t *r);
/* Drop everything (either side; e.g. on a disconnect) */
void midi_timed_ring_clear(midi_timed_ring_t *r);

/* Consumer: bytes (4 per packet) due now / read up to maxlen of them */
int midi_timed_ring_bytes_due(midi_timed_ring_t *r);
int midi_timed_ring_read(midi_timed_ring_t *r, uint8_t *buf, size_t maxlen);

/* Consumer: the oldest packet, due or not, and when it was sent. false when
 * the ring is empty. */
bool midi_timed_ring_pop_now(midi_timed_ring_t *r, uint8_t pkt[4], int64_t *sent_us);

/* Packets in the ring, due or not */
uint32_t midi_timed_ring_count(midi_timed_ring_t *r);

#ifdef __cplusplus
}
#endif

#endif /* MIDI_TIMED_RING_DEFINED_H_ */
