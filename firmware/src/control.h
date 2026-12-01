// Temperature control rules. No Arduino code in here, so test/test_control.cpp
// can run the same file on a PC. All temperatures are in Celsius.
#pragma once
#include <math.h>
#include <stdint.h>

struct Settings {
  float setpoint = 20.0f;     // target water temperature
  float band = 0.5f;          // on at setpoint+band, off at setpoint-band
  float offset = 0.0f;        // added to the sensor reading
  float lowCutoff = 16.0f;    // never cool at or below this (condensation)
  float alarmHigh = 25.0f;    // warn on the page at or above this
  uint32_t minOn = 120;       // seconds
  uint32_t minOff = 180;      // seconds
  uint32_t fanOverrun = 120;  // seconds the optional fan output stays on afterwards
  uint32_t logEvery = 60;     // seconds between history points
  bool enabled = true;
};

// Saved separately from Settings, so adding these didn't reset anyone's settings.
struct RadiatorSettings {
  float roomOffset = 0.0f;  // added to the room sensor's reading
  float startDiff = 1.0f;   // fans start when the water is this much warmer than the room
  float stopDiff = 0.5f;    // and stop when it's this much warmer, or less
};

// Returns nullptr when the settings are OK, otherwise what's wrong with them.
inline const char* validateSettings(const Settings& s) {
  auto in = [](float v, float lo, float hi) { return isfinite(v) && v >= lo && v <= hi; };
  if (!in(s.setpoint, 10, 30)) return "Target must be 10 to 30 C (50 to 86 F).";
  if (!in(s.band, 0.2f, 3)) return "Tolerance must be 0.2 to 3 C (0.36 to 5.4 F).";
  if (!in(s.offset, -5, 5)) return "Sensor offset must be -5 to 5 C (-9 to 9 F).";
  if (!in(s.lowCutoff, 5, 28)) return "Low cutoff must be 5 to 28 C (41 to 82.4 F).";
  if (!in(s.alarmHigh, 12, 45)) return "High warning must be 12 to 45 C (53.6 to 113 F).";
  if (s.lowCutoff >= s.setpoint - s.band) return "Low cutoff must be below target minus tolerance.";
  if (s.alarmHigh <= s.setpoint + s.band) return "High warning must be above target plus tolerance.";
  if (s.minOn > 1800) return "Minimum on time must be 0 to 1800 seconds.";
  if (s.minOff < 10 || s.minOff > 1800) return "Minimum off time must be 10 to 1800 seconds.";
  if (s.fanOverrun > 1800) return "Fan run-on must be 0 to 1800 seconds.";
  if (s.logEvery < 10 || s.logEvery > 600) return "History interval must be 10 to 600 seconds.";
  return nullptr;
}

inline const char* validateRadiator(const RadiatorSettings& r) {
  auto in = [](float v, float lo, float hi) { return isfinite(v) && v >= lo && v <= hi; };
  if (!in(r.roomOffset, -5, 5)) return "Room sensor offset must be -5 to 5 C (-9 to 9 F).";
  if (!in(r.startDiff, 0.3f, 5)) return "Fan start must be 0.3 to 5 C (0.54 to 9 F) above the room.";
  if (!in(r.stopDiff, 0, 4.8f)) return "Fan stop must be 0 to 4.8 C (0 to 8.64 F) above the room.";
  if (r.startDiff - r.stopDiff < 0.199f) return "Fan start must be at least 0.2 C (0.36 F) above fan stop.";
  return nullptr;
}

// A DS18B20 reports exactly 85 before its first real conversion and -127 when
// it's missing. Neither is possible in this bucket, nor is anything outside -5..60.
inline bool plausibleReading(float c) { return isfinite(c) && c > -5.0f && c < 60.0f; }

// One sensor's latest good reading. Rides through a few bad readings, then gives up.
class Reading {
 public:
  static const uint32_t FAULT_AFTER_MS = 10000;
  void reset() { ok_ = false; }
  void update(uint32_t now, float c) {  // c = NAN if there's no reading
    if (plausibleReading(c)) {
      ok_ = true;
      raw_ = c;
      lastGood_ = now;
    } else if (ok_ && now - lastGood_ > FAULT_AFTER_MS) {
      ok_ = false;
    }
  }
  bool ok() const { return ok_; }
  float raw() const { return ok_ ? raw_ : NAN; }

 private:
  bool ok_ = false;
  float raw_ = NAN;
  uint32_t lastGood_ = 0;
};

enum class State : uint8_t { Off, SensorFault, LowCutoff, Idle, Waiting, Cooling, Testing, Updating };

inline const char* stateName(State s) {
  switch (s) {
    case State::Off: return "off";
    case State::SensorFault: return "fault";
    case State::LowCutoff: return "low";
    case State::Idle: return "idle";
    case State::Waiting: return "waiting";
    case State::Cooling: return "cooling";
    case State::Testing: return "testing";
    case State::Updating: return "updating";
  }
  return "?";
}

class Controller {
 public:
  static const uint32_t TEST_MS = 30000;

  // A reboot counts as "just switched off", so power blips can't rapid-cycle the Peltier.
  void begin(uint32_t now) {
    cooler_ = demand_ = testing_ = fanRunOn_ = false;
    changedAt_ = now;
    state_ = State::Idle;
  }

  void startTest(uint32_t now) {
    testing_ = true;
    testAt_ = now;
  }

  // inhibit = firmware update in progress
  void update(uint32_t now, bool sensorOk, float temp, const Settings& s, bool inhibit = false) {
    waitS_ = 0;
    if (inhibit) {
      stop(now, State::Updating);
    } else if (!s.enabled) {
      stop(now, State::Off);
    } else if (!sensorOk) {
      stop(now, State::SensorFault);
    } else if (temp <= s.lowCutoff) {
      stop(now, State::LowCutoff);
    } else {
      if (temp >= s.setpoint + s.band) demand_ = true;
      else if (temp <= s.setpoint - s.band) demand_ = false;

      if (testing_ && now - testAt_ >= TEST_MS) {
        testing_ = false;
        if (!demand_) set(false, now);
      }

      const uint32_t held = now - changedAt_;
      if (testing_) {
        set(true, now);
        state_ = State::Testing;
      } else if (cooler_) {
        if (!demand_ && held >= s.minOn * 1000UL) set(false, now);
        state_ = cooler_ ? State::Cooling : State::Idle;
      } else if (demand_) {
        if (held >= s.minOff * 1000UL) {
          set(true, now);
          state_ = State::Cooling;
        } else {
          waitS_ = (s.minOff * 1000UL - held + 999) / 1000;
          state_ = State::Waiting;
        }
      } else {
        state_ = State::Idle;
      }
    }
    if (fanRunOn_ && now - changedAt_ >= s.fanOverrun * 1000UL) fanRunOn_ = false;
  }

  bool cooler() const { return cooler_; }
  bool fan() const { return cooler_ || fanRunOn_; }
  State state() const { return state_; }
  uint32_t waitSeconds() const { return waitS_; }

 private:
  // Safety stops ignore the minimum on time.
  void stop(uint32_t now, State why) {
    demand_ = testing_ = false;
    set(false, now);
    state_ = why;
  }
  void set(bool on, uint32_t now) {
    if (on == cooler_) return;
    cooler_ = on;
    changedAt_ = now;
    fanRunOn_ = !on;  // cooler just stopped: keep the fans going for a while
  }

  bool cooler_ = false, demand_ = false, testing_ = false, fanRunOn_ = false;
  uint32_t changedAt_ = 0, testAt_ = 0, waitS_ = 0;
  State state_ = State::Idle;
};

enum class FanState : uint8_t { NotSetUp, Stopped, SensorFault, Off, On, Testing };

inline const char* fanStateName(FanState s) {
  switch (s) {
    case FanState::NotSetUp: return "none";
    case FanState::Stopped: return "stopped";
    case FanState::SensorFault: return "fault";
    case FanState::Off: return "off";
    case FanState::On: return "on";
    case FanState::Testing: return "testing";
  }
  return "?";
}

// The radiator fans only run when that cools the water and the water needs it:
// warmer than the room, and not already cold enough. Without the second rule,
// they would chill the water far below target in a cold shop.
// They start at the target, so they get a head start on the Peltier.
class RadiatorFans {
 public:
  static const uint32_t TEST_MS = 30000;

  void startTest(uint32_t now) {
    testing_ = true;
    testAt_ = now;
  }

  // inhibit = firmware update in progress. A test works without any sensors.
  void update(uint32_t now, bool setUp, bool waterOk, float water, bool roomOk, float room,
              const Settings& s, const RadiatorSettings& r, bool inhibit = false) {
    if (inhibit || (testing_ && now - testAt_ >= TEST_MS)) testing_ = false;

    if (!setUp) {
      stop(FanState::NotSetUp);
    } else if (inhibit || !s.enabled) {
      stop(FanState::Stopped);
    } else if (!waterOk || !roomOk) {
      stop(FanState::SensorFault);
    } else {
      const float diff = water - room;
      if (demand_) demand_ = diff > r.stopDiff && water > s.setpoint - s.band;
      else demand_ = diff >= r.startDiff && water >= s.setpoint;
      state_ = demand_ ? FanState::On : FanState::Off;
    }
    if (testing_) state_ = FanState::Testing;
  }

  bool on() const { return demand_ || testing_; }
  FanState state() const { return state_; }

 private:
  void stop(FanState why) {
    demand_ = false;
    state_ = why;
  }
  bool demand_ = false, testing_ = false;
  uint32_t testAt_ = 0;
  FanState state_ = FanState::NotSetUp;
};
