#ifndef CAPTAIN_TEST_ADDRESSMAP_H
#define CAPTAIN_TEST_ADDRESSMAP_H

#include <stdint.h>

/* The test's flash image starts where the firmware image ends. */
extern char __flash_binary_end[];
#define XIP_BASE ((uintptr_t)__flash_binary_end)

#endif
