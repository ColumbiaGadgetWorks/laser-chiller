# Laser Chiller

Temperature controller for the laser cutter's cooling water bucket. It runs on a Seeed XIAO ESP32-C3 and has its own web page for temperature, history, settings and updates.

> **This is not a safety interlock.** It can't stop the laser. The laser needs its own hardwired water-flow switch.

## Parts

- Seeed XIAO ESP32-C3 **with its WiFi antenna attached**
- Waterproof DS18B20 and a 4.7k resistor
- Dual D4184 MOSFET board, plus a second one for the fans (recommended)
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
| **D2** | 4 | Fan MOSFET board: signal (optional) |

3V3 and D10 are next to each other, so the resistor can go straight across them. Sensor wire colors vary, so check the seller's listing.

Don't move these to D0, D8 or D9, which affect how the board starts up. Don't use D6 for a MOSFET either, because it sends out data during startup.

## Power wiring

```
 9V + --[fuse]--+--> Peltier board VIN+      OUT+ --[thermal switch]--> Peltier +
                |                            OUT- <-------------------- Peltier -
                +--> Fan board VIN+          OUT+ --------------------> fans +
                                             OUT- <-------------------- fans -
 9V - ----------+--> Peltier board VIN-
                +--> Fan board VIN-

 XIAO GND ------+--> Peltier board signal GND
                +--> Fan board signal GND
```

- **Never connect 9 V to the XIAO.** Its 5V pin is for 5 V only.
- **The grounds must be connected.** These boards have no isolation (there's no optocoupler). Run the Peltier and fan current through the VIN- wires, never through the thin signal GND wire.
- **They switch the negative side.** Don't connect OUT- to ground, or the load will stay on all the time.
- **To power the XIAO,** either:
  - plug a USB charger into it (simplest), or
  - set a buck converter to 5.0 V *before* connecting it. Wire buck + to the diode, and the diode's striped end to the XIAO's 5V pin. Wire buck - to GND. Seeed requires the diode.

### Fans: use the second MOSFET board

With one MOSFET, the fans stop when the Peltier does. The hot heatsink then sends its heat back through the Peltier into the water. Choose one:

1. **Best:** put the fans on a second board on D2. They keep running for 2 minutes afterwards, and you can change that time.
2. **Also good:** wire the fans straight to the fused 9 V supply so they're always on.
3. **Works, but less efficient:** put the fans and Peltier on the same board. Fan run-on won't do anything.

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

## Updates

On the controller's page, under **Firmware update**:

- **Check for updates** looks for a newer version on the GitHub site. Your phone or computer downloads it and sends it to the board, so it needs both internet access and a connection to the board.
- **Upload a firmware file** installs a `laser-chiller-VERSION.bin` file.

Every push to `main` that changes the firmware, flasher, tests or workflow creates a new version. Nothing installs by itself.

Don't update while the laser is running:

- Updates need a PIN. Files that aren't Laser Chiller firmware are rejected.
- The cooler turns off during the update. After the restart, it waits out the minimum off time.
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
| Fan run-on | 120 s | Only for fans on D2 |
| History interval | 60 s | 60 keeps about 3.5 days; 120 keeps about 7 |

The tube manufacturer's temperature limits override these defaults.

**Why not PID?** A bucket of water changes temperature slowly, so on/off control with hysteresis is enough. PID would need to pulse the Peltier's power. Slow pulsing repeatedly heats and cools the Peltier, which wears it out. Fast pulsing needs filtering to work well, and would also pulse fans on the same MOSFET.

**The cooler turns off** if there are no good readings for 10 seconds, at the low cutoff, when cooling is turned off, during updates, and whenever the board restarts. A stuck control task or web loop restarts the board. A MOSFET that fails *on* can't be turned off by software, so keep the fuse and thermal switch.

**History** is kept in memory and saved to flash every 30 minutes, so a power cut can lose up to the last 30 minutes. It holds 5,000 points (40 KB). Flash wear isn't a concern because the saves are spread across 1.4 MB. Points recorded before the board gets the time from the internet are only saved after it does.

## Other things to consider

**One Peltier probably can't keep up with the laser.** These are rough estimates, not measurements:

- A 5-gallon bucket (19 L) needs about 22 Wh of cooling to drop 1 C.
- A TEC1-12706 is about 2 ohms, so at 9 V it draws up to about 4.5 A (40 W). It might remove 15-30 W of heat from the water.
- At 20 W with the laser off, that's about 0.9 C per hour, before counting heat from the room and pump.
- A "40 W" CO2 tube firing continuously can put roughly 250 W into the water, which warms the bucket about 11 C per hour. At 25% firing with 20 W of cooling, it still warms about 2 C per hour.

It can still be useful for cooling the water beforehand and for short jobs. **Change per hour** on the page shows how well it's keeping up. For longer jobs, use more water, swap in sealed frozen bottles, or get a compressor chiller. A CW-3000 is only a radiator and fan, so it can't cool below room temperature.

**Condensation can damage the tube or cause high-voltage arcing.** Keep the water above the room's dew point. At 30 C and 80% humidity, the dew point is about 26 C, so even 20 C water would be too cold. The controller doesn't measure humidity, so raise **both** the target and low cutoff on humid days. If needed, raise the high warning too, but stay within the tube's limits.

**Hot side:** a Peltier can overheat quickly if its fan stops, and this controller doesn't measure the hot side. Wire the thermal switch in series with the Peltier. 12 V fans also run slower on 9 V, so check that the heatsink stays cool enough.

**Power supply:** measure the real current, then choose a supply with at least 25% to spare. A typical 1-2 A wall adapter won't be enough. The fuse should be above the normal current but below what the wire, connectors and MOSFET board can handle. For one TEC1-12706 plus small fans, 7.5 A with 16-18 AWG wire is a reasonable start. Check the numbers for other Peltiers. "15 A" is the seller's claim for these boards, so stay well below it.

**Sensor:** attach the probe so it can't fall out, and put it near the pump intake with moving water around it. If it falls out of the water, it still gives normal-looking readings of the *air*, and the controller can't tell.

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
