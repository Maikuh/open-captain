#ifndef CAPTAIN_STATE_LOG_H
#define CAPTAIN_STATE_LOG_H

#include <stdbool.h>
#include <stdint.h>

/* Page history lives in one erased flash sector as appended records, so a page
   change programs a few bytes instead of rewriting FAT metadata. */
#define MC_STATE_LOG_SIZE 4096u
#define MC_STATE_RECORD 4u

void mc_state_log_record(uint8_t record[MC_STATE_RECORD], uint8_t page);
/* The last valid page, or -1 when the log holds none. */
int mc_state_log_last(const uint8_t log[MC_STATE_LOG_SIZE]);
/* Offset of the next erased record, or MC_STATE_LOG_SIZE when the sector is full. */
unsigned mc_state_log_free(const uint8_t log[MC_STATE_LOG_SIZE]);

#endif
