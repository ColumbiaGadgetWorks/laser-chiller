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
  {  // a sensor is trusted through short dropouts, but not long ones
    Reading r;
    CHECK(!r.ok() && isnan(r.raw()));
    r.update(1 * S, 85);
    CHECK(!r.ok());
    r.update(2 * S, 21);
    CHECK(r.ok() && r.raw() == 21);
    r.update(12 * S, NAN);
    CHECK(r.ok() && r.raw() == 21);
    r.update(12 * S + 1, NAN);
    CHECK(!r.ok() && isnan(r.raw()));
    r.update(13 * S, 22);
    CHECK(r.ok() && r.raw() == 22);
    r.reset();  // a different sensor was chosen
    CHECK(!r.ok() && isnan(r.raw()));
    r.update(14 * S, NAN);  // the old sensor's reading doesn't come back
    CHECK(!r.ok());

    Reading w;  // clock wrap
    const uint32_t t = 0xFFFFFFFFu - 5 * S;
    w.update(t, 20);
    w.update(t + 10 * S, NAN);
    CHECK(w.ok());
    w.update(t + 10 * S + 1, NAN);
    CHECK(!w.ok());
  }

  const RadiatorSettings rad;  // start 1.0 above the room, stop 0.5 above
  CHECK(validateRadiator(rad) == nullptr);
  {  // fans follow the water-to-room difference
    RadiatorFans f;
    f.update(0, true, true, 22.9f, true, 22, def, rad);
    CHECK(!f.on() && f.state() == FanState::Off);
    f.update(1, true, true, 23, true, 22, def, rad);
    CHECK(f.on() && f.state() == FanState::On);
    f.update(2, true, true, 22.6f, true, 22, def, rad);  // in between: keep going
    CHECK(f.on());
    f.update(3, true, true, 22.5f, true, 22, def, rad);
    CHECK(!f.on());
    f.update(4, true, true, 22.9f, true, 22, def, rad);  // in between: stay off
    CHECK(!f.on());
    f.update(5, true, true, 20, true, 25, def, rad);  // colder than the room
    CHECK(!f.on());
  }
  {  // a cold shop can't chill the water below the target range
    RadiatorFans f;
    f.update(0, true, true, 19.9f, true, 5, def, rad);
    CHECK(!f.on());
    f.update(1, true, true, 20, true, 5, def, rad);
    CHECK(f.on());
    f.update(2, true, true, 19.6f, true, 5, def, rad);
    CHECK(f.on());
    f.update(3, true, true, 19.5f, true, 5, def, rad);
    CHECK(!f.on());
    f.update(4, true, true, 19.9f, true, 5, def, rad);
    CHECK(!f.on());
  }
  {  // anything wrong turns the fans off, and they need a fresh start afterwards
    Settings off = def;
    off.enabled = false;
    for (int i = 0; i < 5; i++) {
      RadiatorFans f;
      f.update(0, true, true, 25, true, 22, def, rad);
      CHECK(f.on());
      if (i == 0) { f.update(1, true, false, NAN, true, 22, def, rad); CHECK(f.state() == FanState::SensorFault); }
      if (i == 1) { f.update(1, true, true, 25, false, NAN, def, rad); CHECK(f.state() == FanState::SensorFault); }
      if (i == 2) { f.update(1, true, true, 25, true, 22, off, rad); CHECK(f.state() == FanState::Stopped); }
      if (i == 3) { f.update(1, true, true, 25, true, 22, def, rad, true); CHECK(f.state() == FanState::Stopped); }
      if (i == 4) { f.update(1, false, true, 25, false, NAN, def, rad); CHECK(f.state() == FanState::NotSetUp); }
      CHECK(!f.on());
      f.update(2, true, true, 22.8f, true, 22, def, rad);
      CHECK(!f.on());
    }
  }
  {  // fan test: 30 seconds, works before the room sensor is set up, stops for updates
    RadiatorFans f;
    f.startTest(5 * S);
    f.update(5 * S, false, false, NAN, false, NAN, def, rad);
    CHECK(f.on() && f.state() == FanState::Testing);
    f.update(34 * S, false, false, NAN, false, NAN, def, rad);
    CHECK(f.on());
    f.update(35 * S, false, false, NAN, false, NAN, def, rad);
    CHECK(!f.on() && f.state() == FanState::NotSetUp);

    f.startTest(40 * S);
    f.update(40 * S, true, true, 20, true, 22, def, rad, true);
    CHECK(!f.on());
    f.update(41 * S, true, true, 20, true, 22, def, rad);  // a cancelled test doesn't come back
    CHECK(!f.on());

    f.startTest(50 * S);  // the fans were needed when the test ended: keep going
    f.update(50 * S, true, true, 25, true, 22, def, rad);
    f.update(80 * S, true, true, 25, true, 22, def, rad);
    CHECK(f.on() && f.state() == FanState::On);
  }
  {  // bad fan settings are refused
    RadiatorSettings r = rad;
    r.roomOffset = NAN;
    CHECK(validateRadiator(r));
    r = rad; r.startDiff = 0.6f;  // too close to fan stop
    CHECK(validateRadiator(r));
    r = rad; r.startDiff = 0.7f;
    CHECK(!validateRadiator(r));
    r = rad; r.stopDiff = -0.1f;
    CHECK(validateRadiator(r));
    r = rad; r.startDiff = 6;
    CHECK(validateRadiator(r));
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
