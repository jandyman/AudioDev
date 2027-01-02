// analog_in.h — the two control pots and the battery sense divider, on ADC1
//
// Never waits after start: call analog_in_poll() from the background loop. Each call
// collects a conversion if one has finished and starts the next.
//
// Pins: PB0 = control pot 1 (ADC1_INP9), PC5 = control pot 2 (INP8),
// PC4 = battery sense (INP4).

#pragma once

#include <stdint.h>

enum analog_input : uint8_t { analog_pot_1, analog_pot_2, analog_battery, analog_count };

bool analog_in_start();   // blocks for up to 100 ms (calibration); false = ADC not ready
void analog_in_poll();
bool analog_in_ready();   // true once every input has been read

// 0–1. The board wires the pots so their voltage falls clockwise; that is undone here,
// so a pot always reads 0 fully anticlockwise and 1 fully clockwise. Battery: sense
// voltage as a fraction of the analog rail.
float analog_in_read(analog_input input);
