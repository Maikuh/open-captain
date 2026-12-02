#include "captain/midi.h"

unsigned mc_midi_size(uint8_t status) {
    if (status < 0x80 || status == 0xf0) return 0;
    if (status < 0xf0) return (status & 0xe0u) == 0xc0u ? 2 : 3;
    if (status == 0xf1 || status == 0xf3) return 2;
    if (status == 0xf2) return 3;
    return 1;
}

void mc_midi_byte(McMidiParser *p, uint8_t byte, McMidiMessage message, void *context) {
    if (byte >= 0xf8) {
        message(context, &byte, 1);
        return;
    }
    if (p->exclusive && byte == 0xf7) {
        if (!p->overflow && p->used < sizeof(p->data)) {
            p->data[p->used++] = byte;
            message(context, p->data, p->used);
        }
        p->exclusive = false;
        p->used = 0;
        return;
    }
    if (byte & 0x80u) {
        p->used = 0;
        p->exclusive = byte == 0xf0;
        p->overflow = false;
        p->running_status = byte < 0xf0 ? byte : 0;
        p->expected = mc_midi_size(byte);
        if (p->exclusive || p->expected > 1) p->data[p->used++] = byte;
        else if (p->expected) message(context, &byte, 1);
        return;
    }
    if (p->exclusive) {
        if (p->used < sizeof(p->data)) p->data[p->used++] = byte;
        else p->overflow = true;
        return;
    }
    if (!p->used) {
        if (!p->running_status) return;
        p->data[p->used++] = p->running_status;
        p->expected = mc_midi_size(p->running_status);
    }
    p->data[p->used++] = byte;
    if (p->used == p->expected) {
        message(context, p->data, p->used);
        p->used = 0;
    }
}

unsigned mc_midi_usb_packets(const uint8_t *bytes, unsigned length, uint8_t packets[][4]) {
    if (!length || length > MC_MIDI_MAX || bytes[0] < 0x80) return 0;
    if (bytes[0] == 0xf0) {
        if (length < 2 || bytes[length - 1] != 0xf7) return 0;
        unsigned count = 0;
        for (unsigned offset = 0; offset < length; offset += 3) {
            const unsigned remaining = length - offset;
            const unsigned size = remaining > 3 ? 3 : remaining;
            uint8_t *packet = packets[count++];
            packet[0] = (uint8_t)(remaining > 3 ? 0x04u : 0x04u + size);
            for (unsigned i = 0; i < 3; ++i) packet[i + 1] = i < size ? bytes[offset + i] : 0;
        }
        return count;
    }
    if (mc_midi_size(bytes[0]) != length) return 0;
    uint8_t *packet = packets[0];
    if (bytes[0] < 0xf0) packet[0] = bytes[0] >> 4;
    else if (bytes[0] >= 0xf8) packet[0] = 0x0f;
    else packet[0] = length == 1 ? 0x05 : (uint8_t)length;
    for (unsigned i = 0; i < 3; ++i) packet[i + 1] = i < length ? bytes[i] : 0;
    return 1;
}
