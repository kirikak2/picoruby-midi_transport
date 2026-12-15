/*
 * picoruby-midi_transport - MIDI messages <-> USB-MIDI packets
 * (see include/midi_packet.h)
 */

#include <string.h>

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

static void put(uint8_t pkt[4], uint8_t cin, uint8_t b1, uint8_t b2, uint8_t b3)
{
    pkt[0] = cin;
    pkt[1] = b1;
    pkt[2] = b2;
    pkt[3] = b3;
}

/* The SysEx end packet for the `n` bytes in buf (F7 last): CIN 5 / 6 / 7 */
static void sysex_end(midi_packet_parser_t *p, uint8_t pkt[4])
{
    uint8_t n = p->pos;
    put(pkt, (uint8_t)(0x4 + n), p->buf[0], n > 1 ? p->buf[1] : 0, n > 2 ? p->buf[2] : 0);
    p->pos = 0;
    p->sysex = 0;
}

int midi_packet_parse_byte(midi_packet_parser_t *p, uint8_t byte, uint8_t out[2][4])
{
    /* Realtime: at once, nothing else disturbed */
    if (byte >= 0xF8) {
        if (byte == 0xF9 || byte == 0xFD) return 0;
        put(out[0], 0xF, byte, 0, 0);
        return 1;
    }

    if (p->sysex) {
        if (byte < 0x80) {
            p->buf[p->pos++] = byte;
            if (p->pos < 3) return 0;
            put(out[0], 0x4, p->buf[0], p->buf[1], p->buf[2]);
            p->pos = 0;
            return 1;
        }
        /* The end, or another status cutting it short: close it with F7
         * (buf holds at most 2 bytes here, so the F7 fits) */
        p->buf[p->pos++] = 0xF7;
        sysex_end(p, out[0]);
        if (byte == 0xF7) return 1;
        uint8_t next[2][4];
        int n = midi_packet_parse_byte(p, byte, next);   /* At most 1: no SysEx now */
        if (n > 0) memcpy(out[1], next[0], 4);
        return 1 + (n > 0);
    }

    if (byte == 0xF0) {
        p->sysex = 1;
        p->status = 0;   /* SysEx cancels running status */
        p->buf[0] = 0xF0;
        p->pos = 1;
        return 0;
    }

    if (byte >= 0x80) {
        switch (byte) {
        case 0xF1: case 0xF3: p->need = 1; break;
        case 0xF2:            p->need = 2; break;
        case 0xF6:
            p->status = 0;
            put(out[0], 0x5, 0xF6, 0, 0);
            return 1;
        case 0xF4: case 0xF5: case 0xF7:
            p->status = 0;   /* undefined, or an F7 with no SysEx */
            return 0;
        default:   /* a channel voice message */
            p->need = ((byte & 0xF0) == 0xC0 || (byte & 0xF0) == 0xD0) ? 1 : 2;
            break;
        }
        p->status = byte;
        p->buf[0] = byte;
        p->pos = 1;
        return 0;
    }

    /* A data byte */
    if (p->status == 0) return 0;
    if (p->pos == 0) {
        p->buf[0] = p->status;   /* running status */
        p->pos = 1;
    }
    p->buf[p->pos++] = byte;
    if (p->pos < 1 + p->need) return 0;

    uint8_t status = p->buf[0];
    uint8_t cin;
    if (status < 0xF0) {
        cin = status >> 4;
    } else {
        cin = p->need == 1 ? 0x2 : 0x3;   /* System Common: no running status */
        p->status = 0;
    }
    put(out[0], cin, status, p->buf[1], p->need > 1 ? p->buf[2] : 0);
    p->pos = 0;
    return 1;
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
