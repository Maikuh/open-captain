#ifndef CAPTAIN_BOARD_PROFILE_H
#define CAPTAIN_BOARD_PROFILE_H

#if defined(CAPTAIN_BOARD_MINI6) || defined(CAPTAIN_BOARD_NANO4)
#define MC_BOARD_COMPACT 1
#else
#define MC_BOARD_COMPACT 0
#endif

#if defined(CAPTAIN_BOARD_MINI6)
enum { MC_BOARD_SWITCH_COUNT = 6, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2 | MC_KEY_3 |
                                                       MC_KEY_A | MC_KEY_B | MC_KEY_C };
#elif defined(CAPTAIN_BOARD_NANO4)
enum { MC_BOARD_SWITCH_COUNT = 4, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2 | MC_KEY_A | MC_KEY_B };
#else
enum { MC_BOARD_SWITCH_COUNT = 10, MC_BOARD_ACTIVE_KEYS = MC_ALL_KEYS };
#endif

#endif
