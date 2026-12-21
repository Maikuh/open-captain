#ifndef CAPTAIN_BOARD_PROFILE_H
#define CAPTAIN_BOARD_PROFILE_H

#if defined(CAPTAIN_BOARD_DUO) || defined(CAPTAIN_BOARD_ONE)
#define MC_BOARD_SEGMENTED 1
#else
#define MC_BOARD_SEGMENTED 0
#endif

#if defined(CAPTAIN_BOARD_EXPSW)
#define MC_BOARD_JACKS 1
#else
#define MC_BOARD_JACKS 0
#endif

#if MC_BOARD_SEGMENTED || defined(CAPTAIN_BOARD_MINI6) || defined(CAPTAIN_BOARD_NANO4)
#define MC_BOARD_COMPACT 1
#else
#define MC_BOARD_COMPACT 0
#endif

/* The 10s power, radio and charger pins. */
#define MC_BOARD_POWER (!MC_BOARD_COMPACT && !MC_BOARD_JACKS)
/* Calibration is driven with footswitches A, B and the back switch, or with the encoder on EXP/SW. */
#define MC_BOARD_CALIBRATION (!MC_BOARD_COMPACT)

/* The Lite 8 has no E switch, so its bottom-right D takes over. */
#if defined(CAPTAIN_BOARD_LITE8)
#define MC_BOARD_BACK_LABEL "D"
enum { MC_BOARD_BACK_KEY = MC_KEY_D };
#else
#define MC_BOARD_BACK_LABEL "E"
enum { MC_BOARD_BACK_KEY = MC_KEY_E };
#endif

#if MC_BOARD_SEGMENTED
#define MC_BOARD_MENU_CONTROLS MC_MENU_TAP_HOLD
enum { MC_BOARD_RESUME_KEY = MC_KEY_1 };
#elif MC_BOARD_JACKS
#define MC_BOARD_MENU_CONTROLS MC_MENU_ENCODER_ONLY
enum { MC_BOARD_RESUME_KEY = 0 }; /* The encoder resumes play. */
#elif MC_BOARD_COMPACT
#define MC_BOARD_MENU_CONTROLS MC_MENU_FOUR_SWITCH
enum { MC_BOARD_RESUME_KEY = MC_KEY_B };
#else
#define MC_BOARD_MENU_CONTROLS MC_MENU_ENCODER
enum { MC_BOARD_RESUME_KEY = MC_BOARD_BACK_KEY };
#endif

#if defined(CAPTAIN_BOARD_MINI6)
enum { MC_BOARD_SWITCH_COUNT = 6, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2 | MC_KEY_3 |
                                                       MC_KEY_A | MC_KEY_B | MC_KEY_C };
#elif defined(CAPTAIN_BOARD_NANO4)
enum { MC_BOARD_SWITCH_COUNT = 4, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2 | MC_KEY_A | MC_KEY_B };
#elif defined(CAPTAIN_BOARD_DUO)
enum { MC_BOARD_SWITCH_COUNT = 2, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2, MC_BOARD_MENU_DIP = 0 };
#elif defined(CAPTAIN_BOARD_EXPSW)
/* Keys 1–2 are the CH1 tip and ring, keys 3–4 the CH2 tip and ring. */
enum { MC_BOARD_SWITCH_COUNT = 4, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2 | MC_KEY_3 | MC_KEY_4 };
#elif defined(CAPTAIN_BOARD_LITE8)
enum { MC_BOARD_SWITCH_COUNT = 8, MC_BOARD_ACTIVE_KEYS = MC_KEY_1 | MC_KEY_2 | MC_KEY_3 | MC_KEY_4 |
                                                       MC_KEY_A | MC_KEY_B | MC_KEY_C | MC_KEY_D };
#elif defined(CAPTAIN_BOARD_ONE)
enum { MC_BOARD_SWITCH_COUNT = 1, MC_BOARD_ACTIVE_KEYS = MC_KEY_1, MC_BOARD_MENU_DIP = 2 };
#else
enum { MC_BOARD_SWITCH_COUNT = 10, MC_BOARD_ACTIVE_KEYS = MC_ALL_KEYS };
#endif

#endif
