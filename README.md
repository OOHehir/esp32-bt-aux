# bt-aux

ESP32 firmware that turns a radio's aux input into a Bluetooth speaker: a phone or
computer streams to the ESP32, which drives a PCM5102A DAC wired to the aux socket. Built
for an original ESP32 with PSRAM, & updatable over Wi-Fi from a server you own.

```
Phone ──(Bluetooth A2DP)──▶ ESP32 ──(I2S)──▶ PCM5102A ──(3.5 mm)──▶ aux in
```

## Hardware

| Part | Notes |
|---|---|
| ESP32-WROVER, 8 MB flash | Must be the original ESP32: the S3, C3 & C6 have no Bluetooth Classic, so cannot receive A2DP. PSRAM is strongly advised; without it the audio buffer drops from 128 KiB to 32 KiB |
| PCM5102A board (GY-PCM5102) | About 2.1 Vrms full-scale line out, own PLL, so no MCLK needed |
| 3.5 mm stereo cable | DAC jack to the aux input |

### Wiring

| PCM5102A | ESP32 |
|---|---|
| VIN | 5V |
| GND | GND |
| BCK | GPIO 26 |
| LCK | GPIO 25 |
| DIN | GPIO 22 |
| SCK | GND |

Pins are set under `menuconfig` → *Bluetooth audio sink*.

The solder pads on the back of the GY-PCM5102 set its mode & must not float. Bridge pads
1 & 2 to L, & pad 3 (XSMT) to H, or the output stays muted. Pad 4 (FMT) picks the I2S
framing & must match *I2S framing* in `menuconfig`: the default is left-justified, for
pad 4 at H.

## Install & first run

```bash
source "$HOME/.espressif/tools/activate_idf_v6.0.2.sh"
./tools/gen_signing_key.sh
./tools/gen_certs.sh nas.lan 192.168.1.10
cp wifi.example.yaml wifi.yaml          # then fill in your network
idf.py set-target esp32
idf.py build flash
./tools/provision_wifi.sh -p /dev/ttyUSB0 -o 0x9000
```

Where:

- `gen_signing_key.sh` writes the key that signs every image, into `keys/` (git-ignored).
  Back it up: a board signed with a lost key can only be updated by cable
- `gen_certs.sh` makes the CA the board trusts for its update server; pass every hostname
  & IP address the board may dial. To reuse an existing server's CA instead, copy its
  certificate to `server_certs/ca_cert.pem`
- `provision_wifi.sh` writes the credentials in `wifi.yaml` to the board's NVS. Without
  it, the board raises a setup access point & prints its passphrase on the serial console

On boot the serial log ends with:

```
I (2765) bt_sink: "Roberts Stream" up
```

Pair a phone with **Roberts Stream** & play. The name is `BT_SINK_DEVICE_NAME` in
`menuconfig`.

## How it behaves

- **Pairing** needs no PIN. The device is discoverable only while nothing is connected,
  & reconnects to the last source at power-up
- **Volume** follows the phone's slider (AVRCP absolute volume) under a ceiling,
  `BT_SINK_MAX_VOLUME_PCT`, default 100 %. Lower it if the aux input distorts
- **Buffering** is 128 KiB, about 0.75 s. Playback starts once half full; the delay is
  reported to the source so it can keep video in sync
- **Wi-Fi is off while audio plays.** After 15 minutes without audio it comes on, checks
  for an update, & goes off again: at most once a day while idle, & once after each
  listening session. A freshly updated image keeps Wi-Fi on until it has proved itself
  against the update server, or it is rolled back. Timings are under *Idle-time updates*

## Updates

Over-the-air updates come from a static HTTPS server, are signed, & roll back if the new
image cannot reach the server. Publishing & the server side are described in
[Publish an update](docs/publish-an-update.md) & [the server side](nas/README.md); the
design record is [PLAN.md](PLAN.md).

## Requirements

- ESP-IDF v6.0.2
- Linux or macOS. Windows via WSL2, untested
- For updates, a host serving static files over HTTPS on your network

## What it does not do

- **No codecs beyond SBC.** No AAC, aptX or LDAC
- **One source at a time.** A second device cannot connect while one is connected
- **No web interface or updates while streaming.** Wi-Fi is off then by design
- **No authentication on the device's web page**, reachable only during an update window.
  Compile it out with `CONFIG_APP_HTTPD_ENABLE=n` if that matters
- **No status LED.** The firmware drives GPIO 2, but no indicator is fitted on the
  reference board

## Tests

```bash
./tools/run_tests.sh       # host-only, no toolchain or hardware
./tools/build_matrix.sh    # firmware build
```

## Getting help & contributing

Open an issue with the board, the ESP-IDF version & the serial log from boot. Run both
commands above before proposing a change.

## Licence

[Apache-2.0](LICENSE)

## Support

Electronics Consult · Dublin, Ireland
[electronicconsult1@gmail.com](mailto:electronicconsult1@gmail.com) · [electronicsconsult.com](https://electronicsconsult.com)

© 2026 Electronics Consult
