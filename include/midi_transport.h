/*
 * picoruby-midi_transport - Transport interface and registry
 *
 * Abstract MIDI transport. Each transport gem (USB-MIDI host, USB-MIDI
 * device, UART / DIN MIDI, BLE-MIDI, a synth, ...) implements this op-table
 * and registers itself as a midi_transport_t. Whoever uses the transports --
 * picoruby-midi's input task, routes and note scheduler -- finds them here
 * and listens to what they report (MIDI_transport_notify), so a transport
 * gem depends on this gem only and builds without picoruby-midi (e.g. with
 * picoruby-midibase instead, where nobody listens).
 *
 * The interface is OS-free: implementations may sit on top of FreeRTOS
 * queues, ESP-IDF drivers, TinyUSB, or pure ring buffers.
 */

#ifndef MIDI_TRANSPORT_DEFINED_H_
#define MIDI_TRANSPORT_DEFINED_H_

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Stable transport identifiers. The protocol layer uses these to route
 * by category without string-matching Ruby class names (replacing the
 * old _get_transport_mask logic). */
#define MIDI_TRANSPORT_ID_NONE      0
#define MIDI_TRANSPORT_ID_USB       1   /* USB-MIDI Host or Device */
#define MIDI_TRANSPORT_ID_SERIAL    2   /* UART / DIN MIDI */
#define MIDI_TRANSPORT_ID_BLE       3   /* BLE-MIDI */

typedef struct midi_transport_ops {
    /* Send one 4-byte USB-MIDI packet.
     * Returns 0 on success, negative on error. Required.
     */
    int  (*send_packet)(void *ctx, uint8_t cable, uint8_t cin,
                        uint8_t b1, uint8_t b2, uint8_t b3);

    /* Read raw bytes/packets from the transport's RX buffer into `buf`.
     * Returns the number of bytes read, 0 if none available, or
     * negative on error. NULL if the transport is send-only.
     */
    int  (*read_bytes)(void *ctx, uint8_t *buf, size_t maxlen);

    /* Bytes currently available to read. NULL if send-only. */
    int  (*bytes_available)(void *ctx);

    /* Whether the transport is currently usable (e.g. USB enumerated,
     * UART driver installed, BLE link up). Required.
     */
    bool (*is_connected)(void *ctx);

    /* Stable category identifier; one of MIDI_TRANSPORT_ID_*. */
    uint8_t transport_id;

    /* Someone wants to read this transport's input (a route, filter or
     * watch starts from it): start receiving if it has to be started, as a
     * UART's own receive task does. 0 on success. NULL if it always
     * receives. */
    int  (*start_input)(void *ctx);
} midi_transport_ops_t;

typedef struct midi_transport {
    const midi_transport_ops_t *ops;
    void *ctx;
} midi_transport_t;

/*
 * Transport registry
 *
 * Routing by transport_mask (the note scheduler, MIDI_Note_trigger(),
 * application cleanup) goes through this table instead of naming each
 * transport, so a new transport gem only has to register itself; the
 * protocol layer never includes its headers.
 *
 * One bit of the midi_tmask_t mask per transport, so at most
 * MIDI_TRANSPORT_REGISTRY_SIZE transports. Every transport gets the next
 * free bit when it registers: no bit is reserved, so a bit says nothing
 * about which transport holds it, and may differ from one start to the
 * next. Ask the transport for its bit (its gem's *_transport_bit() or
 * transport_id in Ruby); keep names, not bits, across starts.
 *
 * The table is written once at start-up and only read afterwards; entries
 * are never freed while a scheduled note may still reference their bit.
 */
#define MIDI_TRANSPORT_REGISTRY_SIZE      16

/* A set of transports, one bit each (a single bit names one). Widen it
 * together with MIDI_TRANSPORT_REGISTRY_SIZE. */
typedef uint16_t midi_tmask_t;
#define MIDI_TMASK_ALL ((midi_tmask_t)0xFFFFu)

/* Register `t` under the next free bit and return that bit, or 0 when the
 * table is full. Registering the same transport again returns the bit it
 * already has. */
midi_tmask_t MIDI_transport_register(const midi_transport_t *t);

/* Remove whatever is registered under `bit`. */
void MIDI_transport_unregister(midi_tmask_t bit);

/* The transport registered under `bit`, or NULL. */
const midi_transport_t *MIDI_transport_get(midi_tmask_t bit);

/* Send one USB-MIDI packet to every registered transport whose bit is set
 * in `mask`. Unregistered bits are ignored. */
void MIDI_transport_send(midi_tmask_t mask, uint8_t cable, uint8_t cin,
                         uint8_t b1, uint8_t b2, uint8_t b3);

/*
 * Flags: what a transport asks of whoever reads it
 *
 * Given when registering (MIDI_transport_register_with / _at_with). A
 * listener (picoruby-midi) sees them with the REGISTERED event.
 */
/* Read it for its input: its read_bytes() hands out whole 4-byte USB-MIDI
 * packets. picoruby-midi's input task reads it while a route, filter or
 * watch starts from it. */
#define MIDI_TRANSPORT_F_PACKET_SOURCE  0x01
/* Measure the tempo of a MIDI clock it receives (external BPM). */
#define MIDI_TRANSPORT_F_TRACK_CLOCK    0x02
/* Read it for its input like a packet source, but its read_bytes() hands
 * out the MIDI byte stream itself (a UART), which the reader parses. */
#define MIDI_TRANSPORT_F_BYTE_SOURCE    0x04

/* MIDI_transport_register with flags */
midi_tmask_t MIDI_transport_register_with(const midi_transport_t *t, uint8_t flags);

/* The flags `bit` was registered with (0 when nothing is there) */
uint8_t MIDI_transport_flags(midi_tmask_t bit);

/* The registered transports that have every flag in `flags` */
midi_tmask_t MIDI_transport_with_flags(uint8_t flags);

/*
 * Events: what a transport reports to whoever uses it
 *
 * There is one listener, picoruby-midi when it is in the build; without one
 * MIDI_transport_notify() does nothing, so a transport reports the same way
 * whether or not anybody listens.
 *
 * The listener may be called from any task or from a timer callback (the
 * transport's), with no lock held by this gem; it must be quick and must not
 * call back into the transport.
 */
typedef enum {
    /* `bit` was registered (MIDI_transport_flags tells its flags). Also
     * sent for every registered transport when a listener is set, so the
     * order of start-up does not matter. */
    MIDI_TRANSPORT_EV_REGISTERED = 1,
    /* `bit` was unregistered */
    MIDI_TRANSPORT_EV_UNREGISTERED,
    /* The device behind `bit` came (USB enumerated, BLE link up, ...) */
    MIDI_TRANSPORT_EV_CONNECTED,
    /* The device behind `bit` went */
    MIDI_TRANSPORT_EV_DISCONNECTED,
    /* Input is ready to read now (wake whoever polls it) */
    MIDI_TRANSPORT_EV_DATA_READY,
} midi_transport_event_t;

typedef void (*midi_transport_listener_t)(midi_tmask_t bit, midi_transport_event_t ev,
                                          void *arg);

/* Set (or with NULL remove) the listener. Replays REGISTERED for what is
 * registered already. */
void MIDI_transport_set_listener(midi_transport_listener_t fn, void *arg);

/* A transport reports `ev` about itself */
void MIDI_transport_notify(midi_tmask_t bit, midi_transport_event_t ev);

#ifdef __cplusplus
}
#endif

#endif /* MIDI_TRANSPORT_DEFINED_H_ */
