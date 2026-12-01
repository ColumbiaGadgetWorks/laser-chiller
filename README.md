# Laser Chiller

Temperature controller for the laser cutter's cooling water bucket. It runs on a Seeed XIAO ESP32-C3 and has its own web page for temperature, history, settings and updates.

> **This is not a safety interlock.** It can't stop the laser. The laser needs its own hardwired water-flow switch.

## Parts

- Seeed XIAO ESP32-C3 **with its WiFi antenna attached**
- Waterproof DS18B20 and a 4.7k resistor
- Dual D4184 MOSFET board, plus a second one for the Peltier's fans (recommended)
- Optional radiator: a 240 mm radiator with fans, a second DS18B20, and another MOSFET board. See [Radiator fans](#radiator-fans-optional)
- 9 V supply for the Peltier and fans, with a fuse on its + wire
- 5 V for the XIAO: a USB charger, or a 9 V to 5 V buck converter and a Schottky diode (such as 1N5819)
- Recommended: a normally closed thermal switch for the Peltier's hot side (about 60-70 C, rated for the Peltier's current)

## Pins

| XIAO pin | GPIO | Connects to |
|---|---|---|
| 3V3 | | DS18B20 power (usually red), and one end of the 4.7k resistor |
| **D10** | 10 | DS18B20 data (usually yellow), and the other end of the 4.7k resistor |
| GND | | DS18B20 ground (usually black), **and** the signal GND on each MOSFET board |
| **D1** | 3 | Peltier MOSFET board: signal (PWM/TRIG) |
| **D2** | 4 | Peltier fan MOSFET board: signal (optional) |
| **D3** | 5 | Radiator fan MOSFET board: signal (optional) |

A second DS18B20 (the room sensor) connects to the same three places: 3V3, D10 and GND. The sensors share the one 4.7k resistor, so don't add another.

3V3 and D10 are next to each other, so the resistor can go straight across them. Sensor wire colors vary, so check the seller's listing.

Don't move these to D0, D8 or D9, which affect how the board starts up. Don't use D6 for a MOSFET either, because it sends out data during startup.

## Power wiring

```
 9V + --[fuse]--+--> Peltier board VIN+      OUT+ --[thermal switch]--> Peltier +
                |                            OUT- <-------------------- Peltier -
                +--> Fan board VIN+          OUT+ --------------------> fans +
                |                            OUT- <-------------------- fans -
                +--> Radiator board VIN+     OUT+ --------------------> radiator fans +
                                             OUT- <-------------------- radiator fans -
 9V - ----------+--> Peltier board VIN-
                +--> Fan board VIN-
                +--> Radiator board VIN-

 XIAO GND ------+--> Peltier board signal GND
                +--> Fan board signal GND
                +--> Radiator board signal GND
```

- **Never connect 9 V to the XIAO.** Its 5V pin is for 5 V only.
- **The grounds must be connected.** These boards have no isolation (there's no optocoupler). Run the Peltier and fan current through the VIN- wires, never through the thin signal GND wire.
- **They switch the negative side.** Don't connect OUT- to ground, or the load will stay on all the time.
- **To power the XIAO,** either:
  - plug a USB charger into it (simplest), or
  - set a buck converter to 5.0 V *before* connecting it. Wire buck + to the diode, and the diode's striped end to the XIAO's 5V pin. Wire buck - to GND. Seeed requires the diode.

### Peltier fans: use the second MOSFET board

With one MOSFET, the fans stop when the Peltier does. The hot heatsink then sends its heat back through the Peltier into the water. Choose one:

1. **Best:** put the fans on a second board on D2. They keep running for 2 minutes afterwards, and you can change that time.
2. **Also good:** wire the fans straight to the fused 9 V supply so they're always on.
3. **Works, but less efficient:** put the fans and Peltier on the same board. Fan run-on won't do anything.

Don't put these on the radiator fan board (D3). That board is often off while the Peltier is running.

## Check before connecting the load

Labels vary between sellers, and the photo doesn't show the back of the board. With **all power off**, use a multimeter's continuity mode:

1. The signal GND hole beeps to VIN-.
2. VIN+ beeps to OUT+.
3. VIN- does **not** beep to OUT-.
4. Signal to signal GND reads about 10k. That resistor keeps the MOSFET off while the XIAO starts. If it isn't there, add a 10k resistor between them.

### MOSFET check (important)

The AOD4184A's on-resistance is only specified for gate voltages of **4.5 V and up**. The XIAO supplies 3.3 V. Sellers list 3.3 V as enough to trigger these boards, but that doesn't guarantee it at your Peltier's current. Clones vary too, so measure yours:

1. Get the sensor working, put it in water above the low cutoff, and make sure the fans run.
2. Click **Test cooler for 30 seconds**.
3. Measure DC voltage between **VIN-** and **OUT-** on the Peltier board.

| Reading at full load | What to do |
|---|---|
| Under 0.10 V | Good |
| 0.10 to 0.20 V | Run it for 10 minutes while you watch it, then check the MOSFETs' temperature |
| Over 0.20 V, or too hot to touch | Don't use it. Use a MOSFET rated for a 3.3 V gate or lower, or add a gate driver |

To check the radiator fan board, click **Test radiator fans for 30 seconds** (under **Settings > Radiator fans**) and take the same reading on that board. This test works without any sensors.

Heat in the MOSFETs = that voltage x the current. 0.10 V at 5 A is 0.5 W. Repeat the check after the first hour of use.

## Install

Flasher site:
<https://columbiagadgetworks.github.io/laser-chiller/>

1. Turn off the 9 V supply. Open the site in Chrome or Edge on a computer.
2. Plug in the XIAO, click **Connect**, then **Install**. For a new board, say yes to erasing it.
3. Enter your WiFi details when asked. It only works with 2.4 GHz networks that use a normal password. It can't use networks with a sign-in page or a separate username.
4. Open <http://laser-chiller.local>. If that doesn't load, use the IP address shown by the installer.
5. Open **PIN and WiFi** and **set a PIN**. Until you do, anyone on the network can change settings or set the PIN first.

Guest networks often stop devices from talking to each other. If the page won't load, try another network. A DHCP reservation on the router keeps the IP address from changing.

**If it can't join WiFi:** after about a minute it starts a network called `Laser-Chiller-Setup` (password `lasercooler`). Join it and open <http://192.168.4.1>. Temperature control works with or without WiFi.

**If you forget the PIN:** install over USB again and choose to erase the board. That also erases the WiFi details, settings and possibly the history.

## Sensors

Each DS18B20 has its own ID, and the controller saves which one is in the water. If the water sensor stops answering, the cooler turns off. It **never** uses the room sensor instead.

- **One sensor:** on a new board, or after updating from 1.0.1, it's chosen as the water sensor automatically. Start with only the water sensor connected.
- **Two sensors and none chosen yet:** the cooler stays off until you choose the water sensor under **Sensors**.
- **Replacing the water sensor:** choose the new one under **Sensors**. The cooler stays off until you do.

Changing which sensor is used clears the offsets that no longer apply. Turn the power off before wiring a sensor.

## Radiator fans (optional)

The radiator stays in the cooling loop, and its fans only run when they help:

- **Start:** the water is at least 1 C warmer than the room, **and** at or above target.
- **Stop:** the water is 0.5 C warmer than the room or less, **or** at the bottom of the target range. This keeps a cold shop from chilling the water too much.
- **Always off:** no room sensor is chosen, either sensor has had no good readings for 10 seconds, cooling is turned off, or an update is running. The fan test is the one exception: it ignores everything except updates.

To set it up:

1. Put the radiator right after the laser tube, before the bucket.
2. With the power off, wire the fans' MOSFET board to D3 and the second DS18B20 to the same places as the first.
3. Under **Sensors**, choose the water and room sensors. Hold one in your hand to see which is which.
4. Put both sensors in the same moving water, wait 5 minutes, then click **Match room sensor to water sensor**. Two DS18B20s can disagree by up to about 1 C. Match them again if you change the water sensor's offset.
5. Put the room sensor where air **enters** the radiator, out of the Peltier's hot exhaust. If it reads too warm, the fans may stay off when they should be on.
6. Run the fan test. Check that every fan starts by itself, because some 12 V fans won't start on 9 V. Include the fans in the power supply and fuse calculations.

**Metals:** many cheap radiators and Peltier cold blocks are aluminum, so check both. Don't mix aluminum with copper or brass in the loop, because that can cause corrosion.

**With the fans off, the radiator still lets some room heat into the water.** Two Peltiers can handle that, but one may not. See the estimates below.

## Updates

On the controller's page, under **Firmware update**:

- **Check for updates** looks for a newer version on the GitHub site. Your phone or computer downloads it and sends it to the board, so it needs both internet access and a connection to the board.
- **Upload a firmware file** installs a `laser-chiller-VERSION.bin` file.

Every push to `main` that changes the firmware, flasher, tests or workflow creates a new version. Nothing installs by itself.

Don't update while the laser is running:

- Updates need a PIN. Files that aren't Laser Chiller firmware are rejected.
- The cooler and radiator fans turn off during the update. After the restart, it waits out the minimum off time.
- New firmware is accepted once temperature control, the web server, and either WiFi or the setup network have run for about 45 seconds. If it crashes or restarts before then, the board goes back to the old version. **Losing power during that time also does this.**
- The file check catches mistakes. It isn't a digital signature, so anyone with the PIN can install modified firmware. The page uses plain HTTP, so someone monitoring the network could see the PIN. Don't reuse a PIN from anything else, and never make this page reachable from the internet.

## Settings

| Setting | Default | What it does |
|---|---|---|
| Target | 20 C | Water temperature to aim for |
| Tolerance | +/-0.5 C | This is the hysteresis: on at 20.5, off at 19.5 |
| High warning | 25 C | Shows a warning on the page. It doesn't stop the laser |
| Low cutoff | 16 C | Never cools at or below this |
| Sensor offset | 0 | Corrects the reading. A DS18B20 can be off by 0.5 C |
| Minimum off time | 180 s | Rest time before the Peltier can start again, including after power-up |
| Minimum on time | 120 s | Safety stops ignore this |
| Peltier fan run-on | 120 s | Only for fans on D2 |
| Start above room by | 1 C | Radiator fans start at this difference, if the water is also at or above target |
| Stop above room by | 0.5 C | Radiator fans stop at this difference or less. Must be at least 0.2 C below the start setting |
| Room sensor offset | 0 | Matching the sensors sets this for you |
| History interval | 60 s | 60 keeps about 3.5 days; 120 keeps about 7 |

The tube manufacturer's temperature limits override these defaults.

**Why not PID?** A bucket of water changes temperature slowly, so on/off control with hysteresis is enough. PID would need to pulse the Peltier's power. Slow pulsing repeatedly heats and cools the Peltier, which wears it out. Fast pulsing needs filtering to work well, and would also pulse fans on the same MOSFET.

**The cooler turns off** if the water sensor has no good readings for 10 seconds, at the low cutoff, when cooling is turned off, during updates, and whenever the board restarts. A stuck control task or web loop restarts the board. A MOSFET that fails *on* can't be turned off by software, so keep the fuse and thermal switch.

**History** is kept in memory and saved to flash every 30 minutes, so a power cut can lose up to the last 30 minutes. It holds 5,000 points (60 KB), including the room temperature and radiator fans. History from 1.0.1 is kept when you update. Flash wear isn't a concern because the saves are spread across 1.4 MB. Points recorded before the board gets the time from the internet are only saved after it does.

## Other things to consider

**One Peltier and 5 gallons of water aren't enough for regular use of CGW's 80 W laser.** The 80 W is the light coming out. While firing at full power, the tube also puts roughly **380 W of heat** into the water (likely 290-470 W, based on 18-22 kV at about 20-25 mA).

These are model estimates, not measurements. They assume an insulated bucket with a lid, a 22 C room, a 15 W pump and TEC1-12706 Peltiers at 9 V, each with a good fan heatsink. "Use" is the average at full power, counting pauses: 80% power half the time is 40%. In these two tables, the radiator is bypassed with a valve whenever it would warm the water.

Laser time before 18 C water reaches 25 C:

| Setup | 20% use | 40% use | 70% use |
|---|---|---|---|
| 5 gal, 1 Peltier | 2 h 27 min | 1 h 06 min | 36 min |
| 5 gal, 1 Peltier, 240 mm radiator | over 12 h | 1 h 20 min | 40 min |
| 5 gal, 2 Peltiers, 240 mm radiator | over 12 h | 1 h 50 min | 47 min |
| 10 gal, 1 Peltier, 240 mm radiator | over 12 h | 2 h 40 min | 1 h 21 min |
| 15 gal, 1 Peltier, 240 mm radiator | over 12 h | about 4 h | 2 h 02 min |

Time to cool from 25 C back to 18 C with the laser off and the pump on:

| Water | 1 Peltier | 2 Peltiers |
|---|---|---|
| 5 gal | 15 h | 4 h |
| 10 gal | 30 h | 8 h |
| 15 gal | about 45 h | about 12 h |

With **switched fans and no valve**, the result depends mostly on how much heat leaks in while the fans are off. These estimates use 2 W per C of difference; the real figure is likely 1-4 W. Laser time before 25 C, in a 22 C room with a 240 mm radiator:

| Setup | Starts at | 20% use | 40% use | 70% use |
|---|---|---|---|---|
| 5 gal, 1 Peltier | 18.9 C, the coldest it can get | over 12 h, but only just | 1 h 09 min | 35 min |
| 5 gal, 2 Peltiers | 18 C | over 12 h | 1 h 46 min | 45 min |
| 15 gal, 2 Peltiers | 18 C | over 12 h | 5 h 19 min | 2 h 16 min |

- **With switched fans, use two Peltiers.** With one, the leak can keep the water from reaching 18 C in a 22 C room.
- **The radiator helps most in a cool shop.** In a 27 C room its fans never start before the water reaches 25 C, and the leak makes things worse. With 5 gallons and one Peltier at 40% use, it cuts 36 minutes to 11.
- **Why cooling back down is slow:** with 20 C water, one Peltier removes about 28 W. The pump and room add about 19 W, leaving only about 9 W to cool the water.
- **Insulation is essential.** With a bare bucket in a 22 C room, one Peltier can't get the water below about 19 C.
- **Each extra Peltier needs its own heatsink, cold block and MOSFET board.** The MOSFET boards can share the D1 signal. Two Peltiers draw about 8 A plus the fans, so resize the supply, wiring and fuses.
- **A radiator only cools when the water going into it is warmer than the room.** It can't keep the water below 25 C in a hotter room. A 3-way bypass valve stops the fans-off heat leak, but this firmware only controls the fans.
- **Sealed frozen bottles help.** 2 kg of ice absorbs about 250 Wh, or about 1.7 hours of laser heat at 40% use if it melts fast enough. The controller can't stop ice from overcooling the water, so add a little at a time and stay above the dew point.
- **For frequent or long jobs, use a compressor chiller.** TEYU suggests its CW-5000 for 80 W tubes, and the CW-5200 has more capacity. Check the exact model's specs. A CW-3000 is only a radiator and fan, so it can't cool below room temperature.

**Change per hour** on the page shows how well your setup is keeping up. Never run the laser with the pump off.

**To measure the real heat load,** turn off the Peltier and bypass any radiator. Start a few degrees below room temperature, but above the dew point. Run a typical job with the pump on, and stop before 25 C. Then calculate: average watts = 1.16 x liters x C of warming / hours. That includes heat from the pump and room. Run just the pump from the same starting temperature, and subtract that result to get the laser's average heat.

**Condensation can damage the tube or cause high-voltage arcing.** Keep the water above the room's dew point. At 30 C and 80% humidity, the dew point is about 26 C, so even 20 C water would be too cold. The controller doesn't measure humidity, so raise **both** the target and low cutoff on humid days. If needed, raise the high warning too, but stay within the tube's limits.

**Hot side:** a Peltier can overheat quickly if its fan stops, and this controller doesn't measure the hot side. Wire the thermal switch in series with the Peltier. 12 V fans also run slower on 9 V, so check that the heatsink stays cool enough.

**Power supply:** measure the real current, then choose a supply with at least 25% to spare. A typical 1-2 A wall adapter won't be enough. The fuse should be above the normal current but below what the wire, connectors and MOSFET board can handle. For one TEC1-12706 plus small fans, 7.5 A with 16-18 AWG wire is a reasonable start. Check the numbers for other Peltiers. "15 A" is the seller's claim for these boards, so stay well below it.

**Water sensor:** attach the probe so it can't fall out, and put it near the pump intake with moving water around it. If it falls out of the water, it still gives normal-looking readings of the *air*, and the controller can't tell.

**Water and high voltage:** mount the electronics above and away from the bucket. Leave a low loop in each cable so water drips off before reaching the electronics. Keep all of this wiring well away from the laser tube's high-voltage wire, and never work near that wire with the laser powered. Use the coolant the tube manufacturer recommends, usually distilled water.

## Development

| Folder | Contents |
|---|---|
| `firmware/` | PlatformIO project. The control rules are in `src/control.h`, pins are in `src/config.h`, and the page is `web/index.html` |
| `flasher/` | Flasher page and the script that builds the site |
| `test/` | Tests for the control rules, and a fake controller for testing the page |

```
cd firmware && pio run                  # build
node test/fake-controller.mjs           # try the page at http://localhost:8095
test\run-windows.bat                    # run the control tests on Windows
```

To publish: create a **public** GitHub repo, set **Settings > Pages > Source** to **GitHub Actions**, then push to `main`. The GitHub build sets the version and update address. Builds made on your own PC have no update address, so **Check for updates** is turned off, but file uploads still work.

If you rename or move the repo, boards will keep checking the old address. Install the new build once by uploading its file.
