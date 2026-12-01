// Runs the real control rules (firmware/src/control.h) on a PC.
#include "../firmware/src/control.h"

#include <stdio.h>

static int failures = 0, checks = 0;
#define CHECK(cond)                                         \
  do {                                                      \
    checks++;                                               \
    if (!(cond)) {                                          \
      failures++;                                           \
      printf("FAILED line %d: %s\n", __LINE__, #cond);      \
    }                                                       \
  } while (0)

static const uint32_t S = 1000;

int main() {
  const Settings def;  // target 20 +/-0.5, low cutoff 16, min on 120 s, min off 180 s
  CHECK(validateSettings(def) == nullptr);

  {  // normal cycle
    Controller c;
    c.begin(0);
    c.update(1 * S, true, 22, def);
    CHECK(!c.cooler() && c.state() == State::Waiting && c.waitSeconds() == 179);
    c.update(179 * S, true, 22, def);
    CHECK(!c.cooler());
    c.update(180 * S, true, 22, def);
    CHECK(c.cooler() && c.fan() && c.state() == State::Cooling);
    c.update(400 * S, true, 20.0f, def);  // inside the band: keep going
    CHECK(c.cooler());
    c.update(500 * S, true, 19.5f, def);
    CHECK(!c.cooler() && c.state() == State::Idle);
    CHECK(c.fan());  // fan run-on
    c.update(619 * S, true, 19.5f, def);
    CHECK(c.fan());
    c.update(620 * S, true, 19.5f, def);
    CHECK(!c.fan());
    c.update(900 * S, true, 20.4f, def);  // inside the band: stay off
    CHECK(!c.cooler());
    c.update(901 * S, true, 20.5f, def);
    CHECK(c.cooler());
  }
  {  // minimum on time
    Controller c;
    c.begin(0);
    c.update(200 * S, true, 21, def);
    c.update(210 * S, true, 19, def);
    CHECK(c.cooler());
    c.update(320 * S, true, 19, def);
    CHECK(!c.cooler());
  }
  {  // safety stops ignore the minimum on time, and recovery still waits
    Settings off = def;
    off.enabled = false;
    for (int i = 0; i < 4; i++) {
      Controller c;
      c.begin(0);
      c.update(200 * S, true, 22, def);
      CHECK(c.cooler());
      if (i == 0) { c.update(201 * S, false, NAN, def); CHECK(c.state() == State::SensorFault); }
      if (i == 1) { c.update(201 * S, true, 16, def); CHECK(c.state() == State::LowCutoff); }
      if (i == 2) { c.update(201 * S, true, 22, off); CHECK(c.state() == State::Off); }
      if (i == 3) { c.update(201 * S, true, 22, def, true); CHECK(c.state() == State::Updating); }
      CHECK(!c.cooler() && c.fan());
      c.update(202 * S, true, 22, def);
      CHECK(!c.cooler() && c.state() == State::Waiting);
      c.update(381 * S, true, 22, def);
      CHECK(c.cooler());
    }
  }
  {  // test button: 30 seconds, ignores the timers but not the safety stops
    Controller c;
    c.begin(0);
    c.startTest(5 * S);
    c.update(5 * S, true, 19, def);
    CHECK(c.cooler() && c.state() == State::Testing);
    c.update(34 * S, true, 19, def);
    CHECK(c.cooler());
    c.update(35 * S, true, 19, def);
    CHECK(!c.cooler() && c.state() == State::Idle);

    c.startTest(40 * S);
    c.update(40 * S, false, NAN, def);
    CHECK(!c.cooler());
    c.update(41 * S, true, 19, def);  // a cancelled test doesn't come back
    CHECK(!c.cooler());

    c.startTest(50 * S);
    c.update(50 * S, true, 15, def);
    CHECK(!c.cooler());
  }
  {  // the millisecond clock wraps to 0 every 49.7 days
    Controller c;
    const uint32_t t = 0xFFFFFFFFu - 100 * S;
    c.begin(t);
    c.update(t + 179 * S, true, 22, def);
    CHECK(!c.cooler() && c.state() == State::Waiting);
    c.update(t + 180 * S, true, 22, def);
    CHECK(c.cooler());
  }
  {  // readings
    CHECK(plausibleReading(20));
    CHECK(!plausibleReading(85));    // sensor just powered up
    CHECK(!plausibleReading(-127));  // sensor missing
    CHECK(!plausibleReading(NAN));
  }
  {  // bad settings are refused
    Settings s = def;
    s.setpoint = NAN;
    CHECK(validateSettings(s));
    s = def; s.setpoint = 5;
    CHECK(validateSettings(s));
    s = def; s.band = 0;
    CHECK(validateSettings(s));
    s = def; s.lowCutoff = 19.5f;
    CHECK(validateSettings(s));
    s = def; s.alarmHigh = 20.5f;
    CHECK(validateSettings(s));
    s = def; s.minOff = 0;
    CHECK(validateSettings(s));
    s = def; s.logEvery = 0;
    CHECK(validateSettings(s));
  }

  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
