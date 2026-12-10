#include "captain/track.h"

#include <string.h>

void mc_track_clear(McTrack *track) {
    track->length = track->pool_used = 0;
}

bool mc_track_append(McTrack *track, uint32_t at, const uint8_t *bytes, unsigned size) {
    if (track->length >= MC_TRACK_ROWS || size > MC_MIDI_MAX) return false;
    const bool pooled = size > MC_TRACK_INLINE;
    if (pooled && size > MC_TRACK_POOL - track->pool_used) return false;
    McTrackRow *row = &track->rows[track->length++];
    row->at = at;
    row->size = (uint8_t)size;
    memset(row->data, 0, sizeof(row->data));
    if (pooled) {
        row->data[0] = (uint8_t)track->pool_used;
        row->data[1] = (uint8_t)(track->pool_used >> 8);
        memcpy(track->pool + track->pool_used, bytes, size);
        track->pool_used = (uint16_t)(track->pool_used + size);
    } else if (size) {
        memcpy(row->data, bytes, size);
    }
    return true;
}

const uint8_t *mc_track_bytes(const McTrack *track, unsigned row) {
    const McTrackRow *entry = &track->rows[row];
    if (entry->size <= MC_TRACK_INLINE) return entry->data;
    return track->pool + (entry->data[0] | (unsigned)entry->data[1] << 8);
}
