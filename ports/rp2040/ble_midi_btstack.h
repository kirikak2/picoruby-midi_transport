/*
 * picoruby-midi_transport - the BTstack host shared by the BLE-MIDI gems
 * (RP2040 / RP2350 with a CYW43439: Pico W / Pico 2 W)
 *
 * picoruby-ble_midi_device and picoruby-ble_midi_host both use BTstack,
 * which has one of everything (L2CAP, SM, ATT server, GATT client, HCI
 * power). This sets it up once and powers it while either holds it; each
 * gem is a client that gets the HCI / SM / ATT server events. What the
 * ESP32 ports get from picoruby-ble's shared NimBLE owner, in small.
 *
 * Not shared with the Ruby BLE class (picoruby-ble): BLE.new sets the same
 * BTstack singletons up for itself. Use one or the other in a script.
 *
 * Threading: R2P2 runs the CYW43 in poll mode (pico_cyw43_arch_*_poll).
 * BTstack, its callbacks and its timers run only where the async_context
 * is polled, in thread context: picoruby-machine's scheduler hook and idle.
 * Everything here and in the clients is called from there or from the VM,
 * never from an interrupt handler -- except ble_midi_bt_request(), which
 * only marks a worker pending.
 *
 * CYW43 must be up first: CYW43.init in Ruby (picoruby-cyw43 keeps its own
 * flag of that, so it is not done from here).
 */

#ifndef BLE_MIDI_BTSTACK_DEFINED_H_
#define BLE_MIDI_BTSTACK_DEFINED_H_

#include <stdint.h>
#include <stdbool.h>

#include "btstack.h"
#include "pico/async_context.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ble_midi_bt_client {
    const char *name;
    /* HCI is working (also called at once by acquire when it already is) */
    void (*on_ready)(void);
    /* HCI powered off / reset: every link is gone */
    void (*on_down)(void);
    /* HCI, SM and ATT server events */
    btstack_packet_handler_t on_event;
    /* Runs (in the polled context) after ble_midi_bt_request() */
    void (*on_work)(void);

    /* owner's */
    struct ble_midi_bt_client *next;
    bool held;
    volatile bool work;
} ble_midi_bt_client_t;

/* 0, or -1 when the CYW43 is not up (CYW43.init) */
int  ble_midi_bt_acquire(ble_midi_bt_client_t *c);
void ble_midi_bt_release(ble_midi_bt_client_t *c);
/* HCI working */
bool ble_midi_bt_ready(void);
/* Whether the CYW43 is up */
bool ble_midi_bt_cyw43_up(void);

/* The ATT server's database (picoruby-ble_midi_device's). Set before or
 * after acquire. NULL: none. */
void ble_midi_bt_set_att_db(const uint8_t *db, att_read_callback_t read_cb,
                            att_write_callback_t write_cb);

/* Have c->on_work run on the next poll. Safe from an interrupt handler and
 * from the VM. Does nothing while c does not hold the host. */
void ble_midi_bt_request(ble_midi_bt_client_t *c);

/* Local clock, microseconds (time_us_64) */
int64_t ble_midi_bt_now_us(void);

#ifdef __cplusplus
}
#endif

#endif /* BLE_MIDI_BTSTACK_DEFINED_H_ */
