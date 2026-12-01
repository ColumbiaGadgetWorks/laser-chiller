#pragma once
#include <stdint.h>

// ---- Pins (Seeed XIAO ESP32-C3) --------------------------------------------
// Avoided: D0/D8/D9 (boot-mode pins) and D6 (prints boot messages).
static const uint8_t PIN_SENSOR = 10;  // D10: data for both DS18B20s, one 4.7k to the 3V3 pad next to it
static const uint8_t PIN_COOLER = 3;   // D1:  MOSFET board for the Peltier (+ fans)
static const uint8_t PIN_FAN = 4;      // D2:  optional MOSFET board for the Peltier's hot-side fans
static const uint8_t PIN_RADIATOR = 5; // D3:  optional MOSFET board for the radiator fans

// ---- Network ----------------------------------------------------------------
#define DEVICE_NAME "Laser Chiller"
#define HOSTNAME "laser-chiller"             // http://laser-chiller.local
#define SETUP_AP_SSID "Laser-Chiller-Setup"  // only appears when WiFi isn't working
#define SETUP_AP_PASS "lasercooler"
