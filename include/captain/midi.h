#ifndef CAPTAIN_MIDI_H
#define CAPTAIN_MIDI_H

#include "captain/config.h"

typedef enum { MC_USB, MC_DIN, MC_RADIO, MC_PORTS } McPort;
typedef void (*McMidiMessage)(void *context, const uint8_t *bytes, unsigned length);
typedef struct {
    unsigned used, expected;
    uint8_t running_status;
    bool exclusive, streaming;
    uint8_t data[MC_MIDI_MAX];
} McMidiParser;

/* Longer SysEx arrives as fragments of MC_SYSEX_CHUNK bytes. The first starts with F0, the last ends
 * with F7, and a message its sender breaks off is closed with a lone F7. */
#define MC_SYSEX_CHUNK (MC_MIDI_MAX - 1u)
/* Fits one display row: a direction mark, then a compact form of the message. */
typedef struct { char text[20]; } McMidiLogLine;
void mc_midi_log_line(McMidiLogLine *line, bool incoming, const uint8_t *bytes, unsigned length);
void mc_midi_byte(McMidiParser *parser, uint8_t byte, McMidiMessage message, void *context);
unsigned mc_midi_size(uint8_t status);
void mc_midi_summary(char *text, size_t size, const uint8_t *bytes, unsigned length);
/* One complete MIDI message or SysEx fragment per call, on USB cable zero. */
#define MC_USB_PACKET_MAX ((MC_MIDI_MAX + 2u) / 3u)
unsigned mc_midi_usb_packets(const uint8_t *bytes, unsigned length, uint8_t packets[][4]);

enum { MC_PANIC_MESSAGES = 32, MC_RELEASE_RESERVE = 32, MC_MIDI_PLATFORM_COUNTERS = 4,
       MC_MIDI_DIAGNOSTIC_COUNT = MC_MIDI_PLATFORM_COUNTERS + 2 };
bool mc_midi_is_release(const uint8_t *bytes, unsigned length);
void mc_midi_panic_message(unsigned index, uint8_t bytes[3]);

/* Queue units are bytes on the serial link and four-byte events on USB. */
typedef struct {
    uint8_t *data;
    unsigned capacity, stride, read, write;
    uint32_t dropped;
    bool panic_pending;
} McMidiQueue;

void mc_midi_queue_clear(McMidiQueue *queue);
void mc_midi_queue_send(McMidiQueue *queue, const void *data, unsigned units, bool release);
bool mc_midi_queue_fits(const McMidiQueue *queue, unsigned units);
void mc_midi_queue_panic(McMidiQueue *queue);
const uint8_t *mc_midi_queue_front(const McMidiQueue *queue);
void mc_midi_queue_pop(McMidiQueue *queue);

#endif
