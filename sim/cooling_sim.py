"""Water temperature model for the laser bucket. Run: python sim/cooling_sim.py

One well-mixed bucket. Heat in: laser tube, pump, room. Heat out: Peltier, radiator.
All numbers marked ASSUMED should be replaced with measurements when we have them.
"""
import math

# ---- Laser: 80 W glass tube. Listings: 18-22 kV at about 20-25 mA. ----
TUBE_HEAT = 380.0        # W into the water while firing (range about 290-470)

# ---- Water and surroundings (ASSUMED) ----
LITERS = 19.0            # 5 gallons
PUMP_W = 15.0            # a submersible pump's power all ends up as heat in the water
UA_BARE = 4.5            # W/C, plain bucket with a lid, plus hoses
UA_INSULATED = 1.8       # W/C, 25 mm foam on every side and the lid, insulated hoses
FLOW_LPM = 3.0

# ---- Radiators (ASSUMED): W per C of water-to-air difference, fans on ----
# EK: thick 240 mm, 1800 rpm fans = about 500 W at 15 C = 33 W/C.
# These are lower because thin radiators and 12 V fans on 9 V do worse.
RAD_120, RAD_240, RAD_360 = 9.0, 18.0, 27.0

# ---- TEC1-12706, from datasheet: Th=25C, Qmax 50 W, dTmax 66 C, Imax 6.4 A,
#      Vmax 14.4 V, R 1.98 ohm ----
S = 14.4 / 298.15        # V/K
R = 1.98                 # ohm
IMAX, DTMAX = 6.4, 66.0
I_BEST = S * (298.15 - DTMAX) / R
K = (S * (298.15 - DTMAX) * I_BEST - 0.5 * I_BEST ** 2 * R) / DTMAX  # W/K
R_HOT = 0.30             # C/W, fan heatsink (ASSUMED)
R_COLD = 0.15            # C/W, water block (ASSUMED)


def peltier(t_water, t_air, volts=9.0, r_hot=R_HOT):
    """Returns (heat removed from the water W, electrical W, amps) for one module."""
    q_c, p = 20.0, 35.0
    for _ in range(200):
        tc = t_water + 273.15 - q_c * R_COLD
        th = t_air + 273.15 + (q_c + p) * r_hot
        i = max(0.0, (volts - S * (th - tc)) / R)
        q_new = S * tc * i - 0.5 * i * i * R - K * (th - tc)
        p_new = volts * i
        q_c += 0.3 * (q_new - q_c)
        p += 0.3 * (p_new - p)
    return q_c, p, i


def radiator(t_bucket, t_air, ua, laser_w):
    """Heat removed by a radiator on the tube's outlet, where the water is warmest."""
    if ua <= 0:
        return 0.0
    mcp = FLOW_LPM / 60 * 4186
    t_in = t_bucket + laser_w / mcp
    return mcp * (1 - math.exp(-ua / mcp)) * (t_in - t_air)


def simulate(t0, t_air, duty, hours, n_tec=1, volts=9.0, ua_rad=0.0, bypass=True,
             liters=LITERS, ua_room=UA_INSULATED, limit=25.0, target=None,
             tube=TUBE_HEAT, pump=PUMP_W, dt=10.0, trace=None):
    """Returns (minutes until the limit or None, final temperature).

    bypass=True: the radiator is valved out whenever it would warm the water.
    target: the Peltier turns off at or below this (None = always on).
    """
    c = liters * 4186 * 0.998
    t, hit = t0, None
    q_laser = tube * duty
    steps = int(hours * 3600 / dt)
    for n in range(steps):
        q_tec = 0.0
        if n_tec and (target is None or t > target):
            q_tec = n_tec * peltier_fast(t, t_air, volts)
        q_rad = radiator(t, t_air, ua_rad, q_laser)
        if bypass:
            q_rad = max(0.0, q_rad)
        t += (q_laser + pump + ua_room * (t_air - t) - q_tec - q_rad) * dt / c
        if hit is None and t >= limit:
            hit = (n + 1) * dt / 60
        if trace is not None and n % 30 == 0:
            trace.append((n * dt / 3600, t))
    return hit, t


_cache = {}


def peltier_fast(t_water, t_air, volts):
    """Same as peltier(), interpolated from a 1 C table so the simulation runs quickly."""
    lo = math.floor(t_water)
    for k in (lo, lo + 1):
        if (k, t_air, volts) not in _cache:
            _cache[(k, t_air, volts)] = peltier(k, t_air, volts)[0]
    a, b = _cache[(lo, t_air, volts)], _cache[(lo + 1, t_air, volts)]
    return a + (b - a) * (t_water - lo)


def floor_temp(t_air, ua_room, n_tec=1, volts=9.0, pump=PUMP_W):
    """Coldest temperature the Peltier can reach with the laser off."""
    lo, hi = -5.0, t_air + 15
    for _ in range(60):
        m = (lo + hi) / 2
        net = pump + ua_room * (t_air - m) - n_tec * peltier(m, t_air, volts)[0]
        lo, hi = (lo, m) if net < 0 else (m, hi)
    return (lo + hi) / 2


def dew_point(t, rh):
    g = math.log(rh / 100) + 17.62 * t / (243.12 + t)
    return 243.12 * g / (17.62 - g)


def mins(m, hours):
    return f">{hours:.0f} h" if m is None else f"{int(m // 60)}:{int(m % 60):02d}"


def main():
    print("== Checks ==")
    q0 = S * 298.15 * IMAX - 0.5 * IMAX ** 2 * R
    print(f"Peltier Qmax at dT=0: model {q0:.1f} W, datasheet 50 W")
    q66 = S * (298.15 - 66) * I_BEST - 0.5 * I_BEST ** 2 * R - K * 66
    print(f"Peltier at dT=66: model {q66:.2f} W, datasheet 0 W   (K={K:.3f} W/K)")
    # Energy check: no cooling, no losses; compare with hand math.
    _, t = simulate(18, 18, 1, 1, n_tec=0, ua_room=0, pump=0)
    print(f"Bare water, 380 W for 1 h: sim +{t - 18:.2f} C, hand +{380 * 3600 / (19 * 4186 * .998):.2f} C")
    # Steady radiator check: T - Tair must settle where heat in = heat out.
    _, t = simulate(22, 22, 1, 40, n_tec=0, ua_rad=18, ua_room=0, pump=0)
    print(f"Radiator steady state: heat out {radiator(t, 22, 18, 380):.1f} W for 380 W in, bucket {t - 22:.1f} C above air")
    _, a = simulate(18, 22, .4, 2, ua_rad=18)
    _, b = simulate(18, 22, .4, 2, ua_rad=18, dt=1.0)
    print(f"Time step: 10 s gives {a:.3f} C, 1 s gives {b:.3f} C")

    print("\n== One Peltier: W removed (room 22 C, 9 V) ==")
    for tw in (14, 16, 18, 20, 22, 25, 28):
        q, p, i = peltier(tw, 22)
        print(f"water {tw:2d} C: removes {q:5.1f} W, uses {p:4.1f} W ({i:.1f} A)")
    q12, p12, i12 = peltier(18, 22, 12.0)
    print(f"at 12 V, water 18 C: removes {q12:.1f} W, uses {p12:.1f} W ({i12:.1f} A)")

    print("\n== Coldest the water gets with the laser off ==")
    rooms = [("cool 18C/40%", 18, 40), ("typical 22C/50%", 22, 50), ("summer 27C/60%", 27, 60)]
    for name, ta, rh in rooms:
        print(f"{name}: dew point {dew_point(ta, rh):4.1f}"
              f" | bare {floor_temp(ta, UA_BARE):5.1f}"
              f" | insulated {floor_temp(ta, UA_INSULATED):5.1f}"
              f" | insulated, pump off {floor_temp(ta, UA_INSULATED, pump=0):5.1f}"
              f" | insulated, 2 Peltiers {floor_temp(ta, UA_INSULATED, 2):5.1f}")

    print("\n== Hours to cool 19 L back from 25 C to 18 C, room 22 C, laser off ==")
    for label, n, ua, rad in [("bare, 1 Peltier", 1, UA_BARE, 0), ("insulated, 1", 1, UA_INSULATED, 0),
                              ("insulated, 1 + 240 radiator", 1, UA_INSULATED, RAD_240),
                              ("insulated, 2", 2, UA_INSULATED, 0)]:
        tr = []
        simulate(25, 22, 0, 60, n_tec=n, ua_room=ua, ua_rad=rad, trace=tr)
        hit = next((h for h, t in tr if t <= 18), None)
        print(f"{label}: " + ("never" if hit is None else f"{hit:.1f} h"))

    duties = [("light 20%", .2), ("medium 40%", .4), ("heavy 70%", .7)]
    print("\n== Time until 25 C (h:mm). Insulated bucket. ==")
    for name, ta, rh in rooms:
        start = max(17.0, math.ceil((dew_point(ta, rh) + 2) * 2) / 2)
        print(f"\n{name}, starting at {start} C")
        print("setup".ljust(38) + "".join(d[0].rjust(12) for d in duties))
        for label, kw in [
            ("19 L, no cooling", dict(n_tec=0)),
            ("19 L, 1 Peltier", dict()),
            ("19 L, 1 Peltier + 120 radiator", dict(ua_rad=RAD_120)),
            ("19 L, 1 Peltier + 240 radiator", dict(ua_rad=RAD_240)),
            ("19 L, 1 Peltier + 240, NO bypass", dict(ua_rad=RAD_240, bypass=False)),
            ("19 L, 2 Peltiers", dict(n_tec=2)),
            ("38 L, 1 Peltier", dict(liters=38)),
            ("38 L, 1 Peltier + 240 radiator", dict(liters=38, ua_rad=RAD_240)),
            ("76 L, 1 Peltier", dict(liters=76)),
            ("76 L, 1 Peltier + 240 radiator", dict(liters=76, ua_rad=RAD_240)),
        ]:
            row = ""
            for _, d in duties:
                h, _ = simulate(start, ta, d, 12, **kw)
                row += mins(h, 12).rjust(12)
            print(label.ljust(38) + row)

    print("\n== Uncertainty: 19 L, 1 Peltier, room 22, start 17, medium 40% ==")
    for heat in (290, 380, 470):
        a, _ = simulate(17, 22, .4, 12, tube=heat)
        b, _ = simulate(17, 22, .4, 12, tube=heat, ua_rad=RAD_240)
        print(f"tube heat {heat} W: alone {mins(a, 12)}, with 240 radiator {mins(b, 12)}")

    print("\n== Where the water settles if the laser keeps going (room 22 C) ==")
    for label, ua in [("1 Peltier only", 0), ("+120", RAD_120), ("+240", RAD_240), ("+360", RAD_360)]:
        print(label.ljust(16) + "".join(f"{n}: {simulate(22, 22, d, 200, ua_rad=ua, dt=60)[1]:5.1f} C   " for n, d in duties))

    print("\n== Break-even average load held at 25 C (room 22 C, insulated) ==")
    for label, ua in [("1 Peltier", 0), ("+120", RAD_120), ("+240", RAD_240), ("+360", RAD_360)]:
        lo, hi = 0.0, 1.0
        for _ in range(40):
            m = (lo + hi) / 2
            net = (TUBE_HEAT * m + PUMP_W + UA_INSULATED * (22 - 25) - peltier(25, 22)[0]
                   - radiator(25, 22, ua, TUBE_HEAT * m))
            lo, hi = (m, hi) if net < 0 else (lo, m)
        print(f"{label}: firing {lo * 100:.0f}% of the time ({TUBE_HEAT * lo:.0f} W average)")


if __name__ == "__main__":
    main()
