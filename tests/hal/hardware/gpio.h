#ifndef CAPTAIN_TEST_GPIO_H
#define CAPTAIN_TEST_GPIO_H

enum gpio_function { GPIO_FUNC_SPI = 1, GPIO_FUNC_UART = 2, GPIO_FUNC_PWM = 4 };

void gpio_set_function(unsigned pin, enum gpio_function function);
void gpio_pull_down(unsigned pin);
void gpio_pull_up(unsigned pin);
void gpio_disable_pulls(unsigned pin);

#include <stdbool.h>
enum { GPIO_IN = 0, GPIO_OUT = 1 };
enum gpio_drive_strength { GPIO_DRIVE_STRENGTH_2MA = 0, GPIO_DRIVE_STRENGTH_4MA = 1 };
void gpio_init(unsigned pin);
void gpio_put(unsigned pin, bool value);
void gpio_set_dir(unsigned pin, bool out);
bool gpio_get(unsigned pin);
void gpio_set_drive_strength(unsigned pin, enum gpio_drive_strength strength);

#endif
