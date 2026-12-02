#ifndef CAPTAIN_TEST_ADC_H
#define CAPTAIN_TEST_ADC_H

#include <stdint.h>

void adc_gpio_init(unsigned pin);
void adc_select_input(unsigned channel);
uint16_t adc_read(void);

#endif
