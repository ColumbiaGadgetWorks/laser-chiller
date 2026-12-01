#pragma once
#include <stdint.h>

// ---- Pins (Seeed XIAO ESP32-C3) --------------------------------------------
// Avoided: D0/D8/D9 (boot-mode pins) and D6 (prints boot messages).
static const uint8_t PIN_SENSOR = 10;  // D10: DS18B20 data, 4.7k to the 3V3 pad next to it
static const uint8_t PIN_COOLER = 3;   // D1:  MOSFET board for the Peltier (+ fans)
static const uint8_t PIN_FAN = 4;      // D2:  optional 2nd MOSFET board, fans only

// ---- Network ----------------------------------------------------------------
#define DEVICE_NAME "Laser Chiller"
#define HOSTNAME "laser-chiller"             // http://laser-chiller.local
#define SETUP_AP_SSID "Laser-Chiller-Setup"  // only appears when WiFi isn't working
#define SETUP_AP_PASS "lasercooler"
