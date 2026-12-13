/*
 * picoruby-midi_transport - MIDI messages <-> USB-MIDI packets
 * (see include/midi_packet.h)
 */

#include "../include/midi_packet.h"

static const uint8_t k_cin_length[16] = {
    0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1
};

uint8_t midi_packet_length(uint8_t cin)
{
    return k_cin_length[cin & 0x0F];
}

static int send3(midi_packet_send_fn send, void *arg, uint8_t cin, const uint8_t *b, size_t n)
{
    return send(arg, cin, b[0], n > 1 ? b[1] : 0, n > 2 ? b[2] : 0);
}

int midi_packet_send_message(const uint8_t *b, size_t n, midi_packet_send_fn send, void *arg)
{
    if (n == 0) return 0;
    uint8_t status = b[0];
    int ret = 0;
    if (status == 0xF0) {
        /* SysEx: three bytes a packet, the last one says how many end it */
        size_t i = 0;
        while (ret == 0 && i < n) {
            size_t left = n - i;
            if (left > 3) {
                ret = send3(send, arg, 0x4, b + i, 3);
                i += 3;
            } else {
                ret = send3(send, arg, (uint8_t)(0x4 + left), b + i, left);   /* 5 / 6 / 7 */
                i = n;
            }
        }
    } else if (0x80 <= status && status < 0xF0) {
        ret = send3(send, arg, status >> 4, b, n);
    } else {
        switch (status) {
        case 0xF1: case 0xF3: ret = send3(send, arg, 0x2, b, n); break;   /* 2-byte System Common */
        case 0xF2:            ret = send3(send, arg, 0x3, b, n); break;   /* Song Position */
        case 0xF6:            ret = send3(send, arg, 0x5, b, n); break;   /* Tune Request */
        default:   /* realtime, or anything else: a byte a packet */
            for (size_t i = 0; ret == 0 && i < n; i++) ret = send3(send, arg, 0xF, b + i, 1);
            break;
        }
    }
    return ret;
}

int midi_packet_reader_next(midi_packet_reader_t *r, midi_packet_read_fn read, void *arg)
{
    while (r->pos >= r->len) {
        uint8_t pkt[4];
        if (read(arg, pkt) < 4) return -1;
        r->len = midi_packet_length(pkt[0]);
        r->pos = 0;
        r->bytes[0] = pkt[1];
        r->bytes[1] = pkt[2];
        r->bytes[2] = pkt[3];
    }
    return r->bytes[r->pos++];
}
