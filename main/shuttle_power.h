// Battery voltage + charge state for the ZECTRIX NOTE4/NOTE4C board.
// Ported from note4-bus (bus_power).
#pragma once

#include <cstdint>

struct ShuttlePowerState {
    bool valid = false;      // ADC read succeeded
    bool charging = false;   // charger detect pin active
    bool full = false;       // charge-full pin active
    uint16_t mv = 0;         // battery voltage, millivolts
    uint8_t percent = 0;     // estimated charge 0-100
};

// Configure the battery ADC (ADC1_CH3, GPIO4, voltage divided by 2 on board)
// and the charge status inputs (GPIO2 detect active-low, GPIO1 full).
void ShuttlePowerInit();

// NOTE4C battery power latch: GPIO17 drives the pack rail (held high via
// gpio_hold so the level survives sleep), GPIO18 reads the rail back on the
// reference board. Call once, as early as possible — without the latch the
// board may not stay powered once USB is removed.
void ShuttlePowerLatchOn();

// Read battery state. Returns false when the ADC is unavailable or reads 0.
bool ShuttlePowerRead(ShuttlePowerState* out);