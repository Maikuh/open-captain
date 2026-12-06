#include "captain/state_log.h"

enum { MAGIC = 0x5a };

void mc_state_log_record(uint8_t record[MC_STATE_RECORD], uint8_t page) {
    record[0] = MAGIC;
    record[1] = page;
    record[2] = (uint8_t)~page;
    record[3] = (uint8_t)(MAGIC ^ page);
}

static bool erased(const uint8_t *record) {
    for (unsigned i = 0; i < MC_STATE_RECORD; ++i) if (record[i] != 0xff) return false;
    return true;
}

int mc_state_log_last(const uint8_t log[MC_STATE_LOG_SIZE]) {
    int page = -1;
    for (unsigned at = 0; at < MC_STATE_LOG_SIZE && !erased(log + at); at += MC_STATE_RECORD) {
        uint8_t expected[MC_STATE_RECORD];
        mc_state_log_record(expected, log[at + 1]);
        /* A record torn by power loss fails the check and is skipped. */
        bool valid = true;
        for (unsigned i = 0; i < MC_STATE_RECORD; ++i) valid = valid && log[at + i] == expected[i];
        if (valid) page = log[at + 1];
    }
    return page;
}

unsigned mc_state_log_free(const uint8_t log[MC_STATE_LOG_SIZE]) {
    unsigned at = 0;
    while (at < MC_STATE_LOG_SIZE && !erased(log + at)) at += MC_STATE_RECORD;
    return at;
}
