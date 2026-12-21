#ifndef CAPTAIN_TEST_UNIQUE_ID_H
#define CAPTAIN_TEST_UNIQUE_ID_H

#define PICO_UNIQUE_BOARD_ID_SIZE_BYTES 8
void pico_get_unique_board_id_string(char *text, unsigned size);

#endif
