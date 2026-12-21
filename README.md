# ZwiftFan: a heart-rate controlled fan for indoor cycling

A DIY smart fan in the spirit of the Wahoo KICKR Headwind, built on an ESP32. It reads your heart rate directly from a Bluetooth heart-rate strap and sets the fan speed to match: the harder you ride, the more wind you get.

It started out as a Zwift project and is now used with **Rouvy**. The fan talks to the strap itself, so it works with any training app (or none).

> **Status:** working prototype on a breadboard, driving a small DC motor. Converting a 230 V floor fan with a relay board is planned (see [Safety](#safety)).

## Features

- **Bluetooth heart rate** from any standard BLE heart-rate strap (tested with a Polar H9)
- **Strap pairing**: hold the button for 3 seconds and the fan pairs with the closest strap. It remembers that strap after a power cut and ignores all others.
- **AUTO mode**: three fan speeds chosen by heart rate, with
  - **hysteresis**, so a heart rate wobbling around a threshold doesn't make the fan flip back and forth,
  - a **5-second hold time**, so the speed doesn't change constantly,
  - the fan switching **off** if the strap disconnects.
- **MANUAL mode**: a potentiometer sets the speed directly
- **OLED display** showing the mode, strap status, heart rate and fan speed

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
| **Short press** | Switch between AUTO and MANUAL (on release) |
| **Hold 3 seconds** | Pair a new strap: listens for 5 s and picks the one with the strongest signal |
| **Potentiometer** (MANUAL) | Four zones: off, speed 1, 2, 3 |

On the very first start (no strap saved yet), the fan pairs automatically. The blue onboard LED is lit while a strap is connected.

## Hardware

- ESP32 DevKit V1 (30 pins, CP2102 USB chip)
- 0.96" OLED, SSD1306, 128 × 64, I2C (address `0x3C`)
- 10 kΩ potentiometer
- Push button
- Small 3–6 V DC motor with fan blade, 2N2222A NPN transistor, 220 Ω resistor, 1N4007 diode
- Breadboard power supply module (5 V) for the motor
- A Bluetooth heart-rate strap

## Wiring

| Part | Connection | ESP32 pin |
|---|---|---|
| OLED | SDA / SCL | D21 / D22 |
| OLED | VCC / GND | 3V3 / GND |
| Potentiometer | middle leg (outer legs to 3V3 and GND) | D34 |
| Button | one leg (diagonal leg to GND, internal pull-up used) | D4 |
| Motor transistor | base, through a 220 Ω resistor | D32 (PWM) |
| Speed outputs | for LEDs now, relays later | D25 / D26 / D27 |
| Status LED | onboard LED: strap connected | GPIO 2 |

**Motor circuit:** motor `+` goes to 5 V from the power module, motor `−` to the transistor's collector, and the emitter to GND. A 1N4007 sits across the motor, **striped end to `+`**, as a flyback diode. The power module's GND and the ESP32's GND must be connected. Never power the motor from the ESP32's 3V3 pin.

## Building and uploading

1. Install [VS Code](https://code.visualstudio.com/) with the [PlatformIO](https://platformio.org/) extension.
2. Open this folder. The libraries ([Adafruit SSD1306](https://github.com/adafruit/Adafruit_SSD1306) and [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino)) are installed automatically from `platformio.ini`.
3. Connect the board and click **Upload**. If it hangs at `Connecting...`, hold the **BOOT** button.
4. Open the Serial Monitor (115200 baud) to follow what the fan is doing.

## Using the fan and a training app at the same time

The fan connects to the strap over Bluetooth, and so does your training app. The strap must therefore allow **two Bluetooth connections at once** ("dual Bluetooth"), or the app must receive the heart rate over **ANT+** instead. Check your strap's specs before relying on this.

## Safety

The planned next step switches a **230 V** fan with relays. Mains voltage can kill. Unplug the fan before working on it, keep everything mains-side in a closed enclosure, use relays rated for the load, and make sure that **two speed windings are never powered at the same time**, both in the code and in the wiring. If you're not experienced with mains wiring, get help from someone who is.

## License

[MIT](LICENSE): use it, change it, build your own.
