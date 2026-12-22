# ZwiftFan: a heart-rate controlled fan for indoor cycling

A DIY smart fan in the spirit of the Wahoo KICKR Headwind, built on an ESP32. It reads heart rate directly from a Bluetooth heart-rate strap and sets the fan speed to match.

It started out as a Zwift project and is now used with **Rouvy**. The fan talks to the strap itself, so it works with any training app.

> **Status:** working prototype on a breadboard: a relay switches a small DC motor on and off. Converting a 230 V floor fan with a 4-channel relay board (main power plus one relay per speed) is planned (see [Safety](#safety)).

## Features

- **Bluetooth heart rate** from any standard BLE heart-rate strap (tested with a Polar H9)
- **Strap pairing**: hold the button for 3 seconds and the fan pairs with the closest strap. It remembers that strap after a power cut and ignores all others.
- **AUTO mode**: three fan speeds chosen by heart rate, with
  - **hysteresis**, so a heart rate wobbling around a threshold doesn't make the fan flip back and forth,
  - a **5-second hold time**, so the speed doesn't change constantly,
  - the fan switching **off** if the strap disconnects.
- **MANUAL mode**: "+" and "−" buttons change the speed one step at a time (off, 1, 2, 3). Pressing either one takes over from AUTO.
- **OLED display** showing the mode, strap status, heart rate and fan speed
- **Main power relay**: on for speeds 1–3, off at speed 0. It always starts switched off, so the fan never comes on by itself after a power cut.

```
AUTO              CONNECTED
HEART
RATE            142 bpm
FAN       [##] [##] [  ]
```

## Fan speeds in AUTO mode

| Speed | Switches **up** at | Switches back **down** below |
|---|---|---|
| 1 | 100 bpm | 95 bpm |
| 2 | 130 bpm | 125 bpm |
| 3 | 160 bpm | 155 bpm |

The thresholds are in `updateFanSpeed()` in [`src/main.cpp`](src/main.cpp). Adjust them to your own training zones.

## Controls

| Action | What it does |
|---|---|
| **Mode button: short press** | Switch between AUTO and MANUAL (on release) |
| **Mode button: hold 3 seconds** | Pair a new strap: listens for 5 s and picks the one with the strongest signal |
| **"+" / "−" buttons** | One speed step up / down (off, 1, 2, 3). In AUTO, pressing either one switches to MANUAL, starting from the current speed. |

On the very first start (no strap saved yet), the fan pairs automatically. The blue onboard LED is lit while a strap is connected.

## Hardware

- ESP32 DevKit V1 (30 pins, CP2102 USB chip)
- 0.96" OLED, SSD1306, 128 × 64, I2C (address `0x3C`)
- 3 push buttons (mode, "+", "−")
- 1-channel 5 V relay module (Songle SRD-05VDC-SL-C)
- Small 3–6 V DC motor with fan blade, and a 1N4007 diode
- Breadboard power supply module (5 V) for the motor and the relay coil
- A Bluetooth heart-rate strap

## Wiring

| Part | Connection | ESP32 pin |
|---|---|---|
| OLED | SDA / SCL | D21 / D22 |
| OLED | VCC / GND | 3V3 / GND |
| Mode button | one leg (diagonal leg to GND, internal pull-up used) | D4 |
| "+" button | wired the same way | D18 |
| "−" button | wired the same way | D19 |
| Relay module | `S` / `IN` (signal). `+` goes to 5 V from the power module, `−` to GND | D33 |
| Speed outputs | reserved for one relay per speed (planned) | D25 / D26 / D27 |
| PWM output | left over from an earlier transistor version, not connected now | D32 |
| Status LED | onboard LED: strap connected | GPIO 2 |

**Motor circuit:** 5 V from the power module goes to the relay's **COM** terminal, the relay's **NO** terminal to motor `+`, and motor `−` to GND. A 1N4007 sits directly across the motor, **striped end to motor `+`**, as a flyback diode. The power module's GND and the ESP32's GND must be connected. Never power the motor or the relay coil from the ESP32's 3V3 pin.

**Route the motor's GND carefully.** Plug motor `−` and the diode's plain end in right next to the power module's `−` pins, so the motor current goes straight back to the supply. If it flows along the GND rail past the ESP32's GND connection, the spike when the motor starts can restart the ESP32. The Serial Monitor then shows `rst:0x1 (POWERON_RESET)` right after the relay switches on. Keep the motor and its wires away from the ESP32, and twist the two motor wires together.

If the relay's screw terminals aren't labelled: the middle one is usually **COM**. To find **NO**, press "−" until the speed is 0. The motor must stay **off**. If it runs, you're on **NC**, so use the other outer terminal.

## Building and uploading

1. Install [VS Code](https://code.visualstudio.com/) with the [PlatformIO](https://platformio.org/) extension.
2. Open this folder. The libraries ([Adafruit SSD1306](https://github.com/adafruit/Adafruit_SSD1306) and [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino)) are installed automatically from `platformio.ini`.
3. Connect the board and click **Upload**. If it hangs at `Connecting...`, hold the **BOOT** button.
4. Open the Serial Monitor (115200 baud) to follow what the fan is doing.

## Using the fan and a training app at the same time

The fan connects to the strap over Bluetooth, and so does the training app. The strap must therefore allow **two Bluetooth connections at once** ("dual Bluetooth"), or the app must receive the heart rate over **ANT+** instead. Check the strap's specs before relying on this.

## Safety

The planned next step switches a **230 V** fan with relays. Mains voltage can kill. Unplug the fan before working on it, keep everything mains-side in a closed enclosure, use relays rated for the load, and make sure that **two speed windings are never powered at the same time**, both in the code and in the wiring. If you're not experienced with mains wiring, get help from someone who is.

## License

[MIT](LICENSE): use it, change it, build your own.
