#ifndef CAPTAIN_TEST_GPIO_H
#define CAPTAIN_TEST_GPIO_H

enum gpio_function { GPIO_FUNC_UART = 2 };

void gpio_set_function(unsigned pin, enum gpio_function function);
void gpio_pull_down(unsigned pin);
void gpio_pull_up(unsigned pin);
void gpio_disable_pulls(unsigned pin);

#endif
