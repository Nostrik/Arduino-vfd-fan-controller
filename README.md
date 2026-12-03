# Arduino VFD Fan Controller

Temperature-driven fan speed controller built on an **Arduino Nano**, a **DS18B20** sensor and a **variable frequency drive (VFD)**. The Nano reads the temperature of the medium, converts it to a speed command through a tunable curve, and sends it to the VFD as a 0–10 V analog signal.

The interesting part: the VFD generates strong electromagnetic noise that corrupts the digital sensor bus. Instead of ignoring the problem, the controller **measures only while the drive is briefly switched off**, then ramps the fan back up smoothly.

<p align="center">
  <img src="images/enclosure.jpg" alt="Finished controller in its enclosure" width="45%">
  <img src="images/inside.jpg" alt="Inside the enclosure" width="45%">
</p>

## Features

- Temperature sensing with **DS18B20** (1-Wire) and CRC validation of every reading
- **Piecewise-linear speed curve** defined by a 10-point lookup table (easy to tune without touching the logic)
- **EMI workaround:** periodic short pause of the VFD for clean measurements
- Isolated **PWM → 0–10 V** converter between the Arduino and the VFD analog input
- Run/stop command output (relay) for the VFD
- 8×2 character LCD with status and temperature
- Home-made PCB, mains power supply module and a sealed enclosure with cable glands

## How it works

```
 DS18B20 ──► Arduino Nano ──► PWM (D10) ──► PWM→0–10 V converter ──► VFD ──► Fan motor
 (1-Wire)        │                (isolated)
                 ├──► Relay (D12): run / stop command to the VFD
                 └──► LCD 8x2: status + temperature
```

The firmware runs a simple five-step pipeline in `loop()`:

1. **Cycle** – switch between *work* (5 min) and *pause* (8 s).
2. **Sense** – once per second read the DS18B20; corrupted packets (bad CRC) are discarded.
3. **Choose temperature** – in the pause use the real reading and remember it; during work use the remembered value, because the sensor is unreliable while the VFD is running.
4. **Convert** – map temperature to a PWM value using the lookup table and linear interpolation.
5. **Output & display** – write PWM, set the run relay, update the LCD.

### The EMI problem and the workaround

With the VFD running, the 1-Wire line picks up so much noise that readings become unreliable. The controller therefore:

1. switches the VFD off for 8 seconds every 5 minutes (the fan coasts down and does not have time to stop);
2. takes a clean temperature reading during the pause;
3. lets the VFD ramp smoothly up to the new speed.

This is a pragmatic workaround. The proper long-term fix is an analog sensor (NTC, PT100 or LM35) with shielded cable and input filtering, see [Limitations & ideas](#limitations--ideas).

### Speed curve

The temperature is multiplied by a scale factor (`SCALE = 1.6`) and mapped through a lookup table. Between table points the value is linearly interpolated, which gives a smooth, non-linear curve that is easy to tune.

| Temp × 1.6 | 0 | 10 | 20 | 40 | 60 | 70 | 80 | 100 | 120 | 130 |
|---|---|---|---|---|---|---|---|---|---|---|
| PWM (0–255) | 50 | 60 | 70 | 90 | 130 | 150 | 200 | 250 | 254 | 254 |

Examples: 25 °C → PWM 90 (~35 %), 30 °C → 106 (~42 %), 50 °C → 200 (~78 %), 75 °C and above → 254 (full speed).

## Hardware

| Part | Purpose |
|---|---|
| Arduino Nano | Controller |
| DS18B20 probe | Temperature sensor (1-Wire) |
| LCD 8×2 (HD44780) | Status display |
| PWM → 0–10 V converter module (with optocoupler) | Galvanically isolated analog output to the VFD |
| Relay | Run / stop command to the VFD |
| AC-DC power supply module | Powers the electronics from mains |
| Variable frequency drive | Drives the fan motor (analog 0–10 V speed input) |
| Home-made PCB, enclosure with cable glands | Assembly |

### Pinout

| Arduino pin | Function |
|---|---|
| D8 | DS18B20 data (1-Wire) |
| D10 | PWM speed signal → converter → VFD |
| D12 | Run / stop output (relay) |
| D2, D3, D7, D4, D6, D5 | LCD: RS, E, D4, D5, D6, D7 |

> **Warning:** the enclosure contains mains voltage. Keep mains and low-voltage parts separated and disconnect power before opening the box.

## Build & upload

1. Install the Arduino IDE and the **OneWire** library (LiquidCrystal is included).
2. Open `fan_controller.ino`.
3. Replace `SENSOR_ADDR` with the address of your own DS18B20 (every sensor has a unique one; use the OneWire *address finder* example).
4. Select *Arduino Nano* and the correct processor, then upload.
5. Calibrate the converter's trimmer so that PWM 254 gives the maximum speed your VFD should reach.

### Settings (top of the sketch)

| Constant | Meaning | Default |
|---|---|---|
| `WORK_MS` | VFD on-time per cycle | 300000 (5 min) |
| `PAUSE_MS` | VFD off-time for measurement | 8000 (8 s) |
| `READ_MS` | Sensor polling period | 1000 |
| `TEMP_MIN` / `TEMP_MAX` | Valid temperature range, °C | −10 / 110 |
| `SCALE` | Temperature scale factor | 1.6 |
| `TABLE_X` / `TABLE_Y` | Speed curve points | see above |

## Repository layout

```
.
├── fan_controller.ino     # readable C++ version of the firmware
├── original/              # original FLProg project (.flp) the first version was built in
├── images/                # photos of the device
└── README.md
```

## History

The first version was drawn as a block diagram in **FLProg** (a visual programming environment that generates Arduino code). The current sketch is a cleaned-up C++ rewrite of the same logic: same pins, timings and speed curve, but structured as small helper functions plus a short main pipeline so it can be read and maintained. The rewrite was prepared with the help of an AI assistant and reviewed by the author.

## Limitations & ideas

- **No sensor-failure handling:** if the sensor stops responding, the last value is kept. A fallback speed and an error indication would be safer.
- **Slow reaction:** because the temperature is sampled once every 5 minutes, sudden changes are noticed with a delay. This is acceptable for a thermally slow medium but not for fast processes.
- **Digital sensor near a VFD:** replace the DS18B20 with an analog sensor, shielded twisted pair, input filtering and ferrites; then the pause workaround can be removed.
- Add logging over serial / to a PC and a simple proportional or PID regulator with feedback from the drive.

## Author

Maksim Falev — [github.com/Nostrik](https://github.com/Nostrik) · Telegram: [@falevmaksim](https://t.me/falevmaksim)

## License

MIT (add a `LICENSE` file before publishing).
