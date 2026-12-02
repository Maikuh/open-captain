#ifndef CAPTAIN_MIDI_H
#define CAPTAIN_MIDI_H

#include "captain/config.h"

typedef enum { MC_USB, MC_DIN, MC_RADIO, MC_PORTS } McPort;
typedef void (*McMidiMessage)(void *context, const uint8_t *bytes, unsigned length);
typedef struct {
    unsigned used, expected;
    uint8_t running_status;
    bool exclusive, overflow;
    uint8_t data[MC_MIDI_MAX];
} McMidiParser;

void mc_midi_byte(McMidiParser *parser, uint8_t byte, McMidiMessage message, void *context);
unsigned mc_midi_size(uint8_t status);
void mc_midi_summary(char *text, size_t size, const uint8_t *bytes, unsigned length);
/* One complete MIDI message per call, on USB cable zero. */
#define MC_USB_PACKET_MAX ((MC_MIDI_MAX + 2u) / 3u)
unsigned mc_midi_usb_packets(const uint8_t *bytes, unsigned length, uint8_t packets[][4]);

#endif
