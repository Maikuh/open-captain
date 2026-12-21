#include "captain/midi.h"

#include <stdio.h>
#include <string.h>

bool mc_midi_is_release(const uint8_t *bytes, unsigned length) {
    /* The end of a SysEx message that is already on its way. */
    if (bytes[0] != 0xf0 && bytes[length - 1u] == 0xf7) return true;
    if (length != 3) return false;
    const unsigned type = bytes[0] & 0xf0u;
    return type == 0x80u || (type == 0x90u && !bytes[2]) ||
           (type == 0xb0u && ((bytes[1] == 64 && bytes[2] < 64) || bytes[1] == 120 || bytes[1] == 123));
}

void mc_midi_panic_message(unsigned index, uint8_t bytes[3]) {
    bytes[0] = (uint8_t)(0xb0u | (index / 2u));
    bytes[1] = index % 2u ? 123 : 64;
    bytes[2] = 0;
}

void mc_midi_queue_clear(McMidiQueue *queue) {
    queue->read = queue->write = 0;
    queue->panic_pending = false;
}

static unsigned queue_room(const McMidiQueue *queue) {
    return (queue->read + queue->capacity - queue->write - 1u) % queue->capacity;
}

static bool queue_push(McMidiQueue *queue, const void *data, unsigned units, unsigned reserve) {
    if (units + reserve > queue_room(queue)) return false;
    const uint8_t *bytes = data;
    for (unsigned i = 0; i < units; ++i) {
        memcpy(queue->data + queue->write * queue->stride, bytes + i * queue->stride, queue->stride);
        queue->write = (queue->write + 1u) % queue->capacity;
    }
    return true;
}

static unsigned queue_reserve(const McMidiQueue *queue, bool release) {
    const unsigned per_message = queue->stride == 1 ? 3 : 1;
    return (MC_PANIC_MESSAGES + (release ? 0 : MC_RELEASE_RESERVE)) * per_message;
}

void mc_midi_queue_send(McMidiQueue *queue, const void *data, unsigned units, bool release) {
    if (queue->panic_pending || !queue_push(queue, data, units, queue_reserve(queue, release))) ++queue->dropped;
}

bool mc_midi_queue_fits(const McMidiQueue *queue, unsigned units) {
    return !queue->panic_pending && units + queue_reserve(queue, false) <= queue_room(queue);
}

void mc_midi_queue_panic(McMidiQueue *queue) {
    const bool usb = queue->stride == 4;
    const unsigned units = MC_PANIC_MESSAGES * (usb ? 1u : 3u);
    queue->panic_pending = units > queue_room(queue);
    if (queue->panic_pending) return;
    uint8_t batch[MC_PANIC_MESSAGES * 4];
    const unsigned message_size = usb ? 4 : 3;
    for (unsigned i = 0; i < MC_PANIC_MESSAGES; ++i) {
        uint8_t *message = batch + i * message_size;
        if (usb) *message++ = 0x0b; /* USB MIDI control change packet on cable zero. */
        mc_midi_panic_message(i, message);
    }
    queue_push(queue, batch, units, 0);
}

const uint8_t *mc_midi_queue_front(const McMidiQueue *queue) {
    return queue->read == queue->write ? NULL : queue->data + queue->read * queue->stride;
}

void mc_midi_queue_pop(McMidiQueue *queue) {
    queue->read = (queue->read + 1u) % queue->capacity;
}

unsigned mc_midi_size(uint8_t status) {
    if (status < 0x80 || status == 0xf0) return 0;
    if (status < 0xf0) return (status & 0xe0u) == 0xc0u ? 2 : 3;
    if (status == 0xf1 || status == 0xf3) return 2;
    if (status == 0xf2) return 3;
    return 1;
}

void mc_midi_summary(char *text, size_t size, const uint8_t *bytes, unsigned length) {
    if (!length || !size) return;
    const unsigned status = bytes[0], channel = (status & 15u) + 1u;
    if (status == 0xf0) {
        if (length <= 5) {
            int used = snprintf(text, size, "SysEx");
            for (unsigned i = 0; i < length && used >= 0 && (size_t)used < size; ++i)
                used += snprintf(text + used, size - (size_t)used, " %02X", (unsigned)bytes[i]);
        } else {
            snprintf(text, size, "SysEx %uB %02X %02X %02X...", length, status,
                     (unsigned)bytes[1], (unsigned)bytes[2]);
        }
    } else if (length == 3 && (status & 0xf0u) == 0xb0) {
        snprintf(text, size, "CC%u %u / Ch %u", (unsigned)bytes[1], (unsigned)bytes[2], channel);
    } else if (length == 2 && (status & 0xf0u) == 0xc0) {
        snprintf(text, size, "PC %u / Ch %u", (unsigned)bytes[1], channel);
    } else if (length == 3 && ((status & 0xf0u) == 0x80 || (status & 0xf0u) == 0x90)) {
        const bool on = (status & 0xf0u) == 0x90 && bytes[2] != 0;
        snprintf(text, size, "%s %u %u / Ch %u", on ? "Note" : "Off", (unsigned)bytes[1],
                 (unsigned)bytes[2], channel);
    } else if (length == 3) {
        snprintf(text, size, "MIDI %02X %02X %02X", status, (unsigned)bytes[1], (unsigned)bytes[2]);
    } else if (length == 2) {
        snprintf(text, size, "MIDI %02X %02X", status, (unsigned)bytes[1]);
    } else {
        snprintf(text, size, "MIDI %02X", status);
    }
}

void mc_midi_log_line(McMidiLogLine *line, bool incoming, const uint8_t *bytes, unsigned length) {
    char summary[40];
    mc_midi_summary(summary, sizeof(summary), bytes, length);
    snprintf(line->text, sizeof(line->text), "%c%.18s", incoming ? '<' : '>', summary);
}

void mc_midi_byte(McMidiParser *p, uint8_t byte, McMidiMessage message, void *context) {
    if (byte >= 0xf8) {
        message(context, &byte, 1);
        return;
    }
    if (p->exclusive && byte == 0xf7) {
        p->data[p->used++] = byte;
        message(context, p->data, p->used);
        p->exclusive = p->streaming = false;
        p->used = 0;
        return;
    }
    if (byte & 0x80u) {
        if (p->exclusive && p->streaming) message(context, (const uint8_t[]){0xf7}, 1);
        p->used = 0;
        p->exclusive = byte == 0xf0;
        p->streaming = false;
        p->running_status = byte < 0xf0 ? byte : 0;
        p->expected = mc_midi_size(byte);
        if (p->exclusive || p->expected > 1) p->data[p->used++] = byte;
        else if (byte == 0xf6) message(context, &byte, 1);
        return;
    }
    if (p->exclusive) {
        if (p->used == MC_SYSEX_CHUNK) {
            message(context, p->data, p->used);
            p->streaming = true;
            p->used = 0;
        }
        p->data[p->used++] = byte;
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
    if (!length || length > MC_MIDI_MAX) return 0;
    if (bytes[0] < 0x80 || bytes[0] == 0xf0 || bytes[0] == 0xf7) {
        const bool ends = bytes[length - 1] == 0xf7;
        /* USB packets carry three bytes, so a fragment before the last one has to fill them. */
        if (!ends && (length % 3u || (bytes[0] == 0xf0 && length < MC_SYSEX_CHUNK))) return 0;
        unsigned count = 0;
        for (unsigned offset = 0; offset < length; offset += 3) {
            const unsigned remaining = length - offset;
            const unsigned size = remaining > 3 ? 3 : remaining;
            uint8_t *packet = packets[count++];
            packet[0] = (uint8_t)(remaining > 3 || !ends ? 0x04u : 0x04u + size);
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
