// WiFi setup over USB (Improv Serial), used by the web flasher.
// Same approach as divoom-gateway. https://www.improv-wifi.com/serial/
#pragma once
#include <Arduino.h>

namespace improv {
// save = called with the new WiFi name and password; it must start connecting.
void begin(void (*save)(const String& ssid, const String& pass));
void loop();
}  // namespace improv
