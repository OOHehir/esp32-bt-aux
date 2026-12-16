# ESP32 Bluetooth Audio → Roberts Radio Aux — Plan

Goal: stream audio from a phone over Bluetooth to an ESP32, convert it to analogue with an
I2S DAC, and feed the Roberts radio's aux input.

## Signal chain

```
Phone ──(Bluetooth Classic A2DP)──▶ ESP32 ──(I2S)──▶ PCM5102A DAC ──(3.5 mm line out)──▶ Roberts aux in
```

## Hardware

| Part | Notes |
|---|---|
| ESP32 (original, e.g. WROOM-32 / WROVER) | Must be the original ESP32: only it supports Bluetooth Classic A2DP. S3/C3/C6 are BLE-only and won't work as a phone "speaker". |
| PCM5102A DAC module (purple GY-PCM5102) | ~£3–6, onboard 3.5 mm jack, ~2.1 Vrms line-level out, 112 dB SNR, internal PLL (no MCLK). |
| 3.5 mm stereo cable | DAC jack → radio aux. |
| Power supply | Ideally shared with the radio to avoid ground loops. |
| Optional: ground-loop isolator | If hum appears. |
| Optional: resistor divider | If 2.1 Vrms overdrives the aux input. |

Alternative DAC: UDA1334A (Adafruit), ~0.9 Vrms out. Avoid MAX98357A: it's a class-D
speaker amp, not line level.

## Wiring (ESP32 → PCM5102A)

| PCM5102A | ESP32 | Notes |
|---|---|---|
| VIN | 3.3 V or 5 V | |
| GND | GND | |
| BCK | GPIO 26 | I2S bit clock (library default, configurable) |
| LRCK / WS | GPIO 25 | I2S word select |
| DIN | GPIO 22 | I2S data |
| SCK | GND | Use internal PLL; often a solder bridge on the back |
| XSMT | High (3.3 V) | Soft mute; if low, output is silent. Check first if no sound. |
| FMT | Low | I2S format |
| FLT, DEMP | Low | Filter / de-emphasis defaults |

## Firmware

1. Set up toolchain (Arduino IDE or PlatformIO) for ESP32.
2. Install the `ESP32-A2DP` library (pschatzmann) and its dependency `arduino-audio-tools`.
3. Minimal sketch: `BluetoothA2DPSink` + I2S output, with a device name such as "Roberts Radio".
4. Set I2S pins to match the wiring above.
5. Add software volume control, capped if the radio's aux input distorts.
6. Optional: auto-reconnect to the last paired phone; status LED for connection state.

## Test steps

1. Power the ESP32 + DAC and confirm the device appears in the phone's Bluetooth list.
2. Pair and play: test with headphones on the DAC jack first.
3. Connect to the Roberts aux input and check for level and distortion.
4. Check for hum on USB power compared with a shared supply; fix with a common supply or an isolator.
5. Soak test: long playback, reconnect after going out of range, power cycling.

## Open questions

- Which ESP32 board is on hand? It must be the original ESP32 for A2DP.
- Power source: radio's internal supply, a separate USB supply or a battery?
- Enclosure and mounting: inside the radio or external?
