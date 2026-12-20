/*
 * picoruby-midi_transport - the BTstack host shared by the BLE-MIDI gems.
 * See ble_midi_btstack.h.
 *
 * Built where the board has a CYW43 and the build defines
 * BLE_MIDI_RP2_BTSTACK=1 (picoruby-r2p2's CMakeLists.txt, with USE_WIFI);
 * empty otherwise.
 */

#if defined(BLE_MIDI_RP2_BTSTACK) && BLE_MIDI_RP2_BTSTACK

#include <stdio.h>
#include <string.h>

#include "btstack.h"
#include "pico/cyw43_arch.h"
#include "pico/time.h"
#include "hardware/sync.h"
#include "cyw43.h"

#include "ble_midi_btstack.h"

static ble_midi_bt_client_t *s_clients;
static bool s_stack_inited;
static bool s_powered;
static bool s_ready;

static const uint8_t *s_db;
static att_read_callback_t s_read_cb;
static att_write_callback_t s_write_cb;

static btstack_packet_callback_registration_t s_hci_reg;
static btstack_packet_callback_registration_t s_sm_reg;

static async_when_pending_worker_t s_worker;
static bool s_worker_added;

int64_t ble_midi_bt_now_us(void)
{
    return (int64_t)time_us_64();
}

bool ble_midi_bt_cyw43_up(void)
{
    return cyw43_is_initialized(&cyw43_state);
}

bool ble_midi_bt_ready(void)
{
    return s_ready;
}

static void dispatch(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size)
{
    if (packet_type == HCI_EVENT_PACKET) {
        switch (hci_event_packet_get_type(packet)) {
        case BTSTACK_EVENT_STATE: {
            bool working = btstack_event_state_get_state(packet) == HCI_STATE_WORKING;
            if (working && !s_ready) {
                s_ready = true;
                for (ble_midi_bt_client_t *c = s_clients; c; c = c->next) {
                    if (c->on_ready) c->on_ready();
                }
            } else if (!working && s_ready) {
                s_ready = false;
                for (ble_midi_bt_client_t *c = s_clients; c; c = c->next) {
                    if (c->on_down) c->on_down();
                }
            }
            break;
        }
        case SM_EVENT_JUST_WORKS_REQUEST:
            /* No input, no output: confirm Just Works pairing */
            sm_just_works_confirm(sm_event_just_works_request_get_handle(packet));
            break;
        default:
            break;
        }
    }
    for (ble_midi_bt_client_t *c = s_clients; c; c = c->next) {
        if (c->on_event) c->on_event(packet_type, channel, packet, size);
    }
}

static void do_work(async_context_t *ctx, async_when_pending_worker_t *w)
{
    (void)ctx; (void)w;
    for (ble_midi_bt_client_t *c = s_clients; c; c = c->next) {
        if (c->work) {
            c->work = false;
            if (c->on_work) c->on_work();
        }
    }
}

static void att_server_setup(void)
{
    att_server_init(s_db, s_read_cb, s_write_cb);
    att_server_register_packet_handler(dispatch);
}

static void stack_init(void)
{
    if (s_stack_inited) return;
    l2cap_init();
    sm_init();
    /* Just Works, bonded, Secure Connections when the peer has them */
    sm_set_io_capabilities(IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION | SM_AUTHREQ_BONDING);
    sm_set_secure_connections_only_mode(false);
    att_server_setup();
    gatt_client_init();

    s_hci_reg.callback = dispatch;
    hci_add_event_handler(&s_hci_reg);
    s_sm_reg.callback = dispatch;
    sm_add_event_handler(&s_sm_reg);
    s_stack_inited = true;
}

void ble_midi_bt_set_att_db(const uint8_t *db, att_read_callback_t read_cb,
                            att_write_callback_t write_cb)
{
    s_db = db;
    s_read_cb = read_cb;
    s_write_cb = write_cb;
    /* Re-registering is harmless: BTstack's lists keep an entry once */
    if (s_stack_inited) att_server_setup();
}

int ble_midi_bt_acquire(ble_midi_bt_client_t *c)
{
    if (c->held) return 0;
    if (!ble_midi_bt_cyw43_up()) {
        printf("BLE-MIDI: CYW43 is not up (call CYW43.init first)\n");
        return -1;
    }
    if (!s_worker_added) {
        s_worker.do_work = do_work;
        async_context_add_when_pending_worker(cyw43_arch_async_context(), &s_worker);
        s_worker_added = true;
    }
    stack_init();
    c->held = true;
    c->work = false;
    c->next = s_clients;
    s_clients = c;
    if (!s_powered) {
        s_powered = true;
        hci_power_control(HCI_POWER_ON);
    } else if (s_ready && c->on_ready) {
        c->on_ready();
    }
    return 0;
}

void ble_midi_bt_release(ble_midi_bt_client_t *c)
{
    if (!c->held) return;
    c->held = false;
    c->work = false;
    for (ble_midi_bt_client_t **p = &s_clients; *p; p = &(*p)->next) {
        if (*p == c) {
            *p = c->next;
            break;
        }
    }
    c->next = NULL;
    if (s_clients == NULL && s_powered) {
        s_powered = false;
        s_ready = false;
        hci_power_control(HCI_POWER_OFF);
    }
}

void ble_midi_bt_request(ble_midi_bt_client_t *c)
{
    if (!c->held || !s_worker_added) return;
    c->work = true;
    async_context_set_work_pending(cyw43_arch_async_context(), &s_worker);
}

#endif /* BLE_MIDI_RP2_BTSTACK */
