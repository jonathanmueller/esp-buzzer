#pragma once

#include <stdint.h>

extern uint32_t battery_voltage;        // [mV] as measured, drops under load
extern float battery_percent;           // [0-1]
extern uint8_t battery_percent_rounded; // [0-100]
extern bool low_battery;
extern bool has_external_power;

void battery_setup();
void battery_loop();

// Call from the LED task while no LED data is being sent: reading the ADC blocks interrupts, which corrupts the transfer
void battery_sample();

void shutdown(bool allowWakeupWithBuzzer);