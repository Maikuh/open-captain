#ifndef CAPTAIN_TRACK_H
#define CAPTAIN_TRACK_H

#include "captain/config.h"

#ifndef CAPTAIN_TRACK_ROWS
#define CAPTAIN_TRACK_ROWS 512u
#endif
#define MC_TRACK_ROWS CAPTAIN_TRACK_ROWS
#define MC_TRACK_INLINE 3u
/* Messages longer than MC_TRACK_INLINE bytes, mostly SysEx, share this pool. */
#define MC_TRACK_POOL (MC_TRACK_ROWS * 8u)

typedef struct {
    uint32_t at;
    uint8_t size;
    uint8_t data[MC_TRACK_INLINE]; /* The message, or its pool offset when longer. */
} McTrackRow;

typedef struct {
    McTrackRow rows[MC_TRACK_ROWS];
    uint8_t pool[MC_TRACK_POOL];
    uint16_t length, pool_used;
} McTrack;

void mc_track_clear(McTrack *track);
/* False when the rows or the pool are full; the track is then unchanged. */
bool mc_track_append(McTrack *track, uint32_t at, const uint8_t *bytes, unsigned size);
const uint8_t *mc_track_bytes(const McTrack *track, unsigned row);

#endif
