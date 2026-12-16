# esp-ota

An ESP-IDF project template with over-the-air firmware updates served from a machine you
own. Fork it as the starting point for an Espressif project that must be updatable in the
field without a cable & without a cloud account.

A device polls a static HTTPS server for a manifest, verifies four independent things
about the image it names, installs it, boots it on probation & puts the previous image
back if the new one cannot prove itself.

**Status:** phases 0–8 complete & verified on hardware. Design, rationale & the full test
record are in [PLAN.md](PLAN.md); this file is how to run the thing.

## Requirements

- ESP-IDF v6.0.2 (v6.0.x). Earlier branches will not build: several APIs moved in v6
- An Espressif target with Wi-Fi. Built & tested here on 'esp32s3', 'esp32c6' & 'esp32'
- A host serving static files over HTTPS. A Synology NAS running 'nginx' in a container is
  what [`nas/README.md`](nas/README.md) documents; anything that serves a file will do
- Linux or macOS. Windows via WSL2, untested here
- 4 MB of flash minimum; 8 MB is comfortable. Two application slots are mandatory

## Install & first run

```bash
./tools/gen_signing_key.sh
./tools/gen_certs.sh nas.lan 192.168.1.10
source "$HOME/.espressif/tools/activate_idf_v6.0.2.sh"
idf.py set-target esp32s3
idf.py build flash monitor
```

Where:

- `gen_signing_key.sh` writes the keys that sign every image, into 'keys/'
- `gen_certs.sh` takes every hostname & IP address a device might dial; each becomes a
  Subject Alternative Name in the server certificate, & a device rejects any name absent
  from that list
- `activate_idf_v6.0.2.sh` is written by EIM (the Espressif IDF Installation Manager). On
  this machine it lands under `$HOME/.espressif/tools`; yours may differ
- `set-target` accepts any Espressif target. Nothing in the firmware names a chip

Neither generated secret is in git, so a fresh clone will not build until both commands
have run. The build stops at configure time & names the command that fixes it:

```
CMake Error: The OTA server's CA certificate is missing:
    server_certs/ca_cert.pem
Generate your own CA and server certificate ...
    ./tools/gen_certs.sh <hostname> <ip>
```

On first boot the device has no credentials, so it raises a WPA2-protected setup network
& prints the passphrase:

```
W (1234) app_net: provisioning AP up: SSID "esp-ota-84a084"  pass "K7MPQ2XR9WTF"  http://192.168.4.1/
```

Join it from a phone & follow the captive portal. Full walk-through:
[docs/setup.md](docs/setup.md).

## What a device does with an update

Four checks, at four different moments, because each is cheap where it happens &
expensive anywhere later:

| Check | When | Catches |
|---|---|---|
| Manifest policy | before a byte is downloaded | wrong project or chip, a non-`https` URL, a version already known to fail here |
| Image header | after the transfer starts, before anything is committed | a manifest that disagrees with the image it names |
| sha256 of the written slot | after the last byte, before the slot is bootable | a truncated or corrupted upload |
| Signature | in `esp_https_ota_finish()` | an image that did not come from the holder of the signing key |

It then boots on probation & confirms itself only after proving it still has a network &
can still reach the update server. An image that cannot be updated is reverted, because a
device that cannot be updated needs a cable.

Measured on the reference board: 1 052 672 bytes fetched in 14.5 s, hashed in 160 ms,
signature verified in 90 ms.

## What it does not do

- **No cloud, & no phone application.** Re-evaluate ESP RainMaker Neo if a project needs
  user accounts — it replaces this design rather than complementing it (PLAN §5)
- **No authentication on the device's own web interface.** Anyone who can reach the board
  can restart it. Compile it out with `CONFIG_APP_HTTPD_ENABLE=n` before shipping anywhere
  the network is not yours
- **No hardware secure boot, flash encryption or anti-rollback.** All three burn eFuses
  irreversibly & are left off deliberately; image signing gives most of the benefit &
  can be undone
- **No delta updates.** Every update transfers the whole image
- **Not a migration path from ESP-IDF v5.** Several v5 APIs are gone in v6 (PLAN §7a)

## Documentation

[Set up a board](docs/setup.md) ·
[Publish an update](docs/publish-an-update.md) ·
[Diagnose a crash](docs/diagnose-a-crash.md) ·
[Command a fleet](docs/fleet-commands.md) ·
[Start a new project](docs/start-a-new-project.md)

[The server side](nas/README.md) · [Design & test record](PLAN.md)

## Components

`main/` holds project-specific code only. `app_main()` is one line; everything a project
might reorder or replace sits behind a component interface.

| Component | Responsibility |
|---|---|
| `app_core` | Bring-up order, & the glue between components |
| `app_cfg` | Device identity & NVS-backed configuration, plus factory reset; a `persist` partition for data a reset must not touch |
| `app_diag` | Version, slot, boot count, reset reason, rollback state, crash dumps |
| `app_trust` | The single answer to which certificate authority the device believes |
| `app_led` | Sole owner of the status LED: patterns & manual override |
| `app_net` | Wi-Fi state machine, SoftAP fallback, SNTP, mDNS |
| `app_httpd` | Status page, JSON control surface, provisioning portal, captive DNS |
| `app_ota` | Manifest fetch, version policy, TLS download, rollback self-test with a project hook |
| `app_mqtt` | Optional broker link: fleet-wide commands & telemetry |

## Tests

```bash
./tools/run_tests.sh
# → 185 checks, 0 failed
# → all tests passed
```

Host-only, no toolchain & no hardware. It covers the units whose bugs are silent on a
device: JSON escaping, DNS reply packing, update policy, rollback accounting, digest
comparison, MQTT command parsing, & the three build-time guards.

```bash
./tools/build_matrix.sh
```

Builds every target in the matrix. CI runs the same set, plus the configurations that
switch features off, because those are the code paths that rot unseen.

## Getting help & contributing

Open an issue with the board, the ESP-IDF version & the serial log from boot. Run
`./tools/run_tests.sh` & `./tools/build_matrix.sh` before proposing a change.

## Licence

Not yet chosen. Until a licence file is added, nobody else may legally use this.
