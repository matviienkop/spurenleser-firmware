# Spurtrak tracker firmware

Spurtrak records GNSS positions, battery readings and modem diagnostics on a
LILYGO T-SIM7000G. The tracker writes events to microSD or internal flash and
uploads them to the Spurtrak backend over cellular HTTPS. The Android app
commissions the tracker over Bluetooth. Authorized users can also query and
configure it by SMS.

The supported board is PCB revision 20200415 with an ESP32-WROVER-E and 16 MiB
flash. Firmware 0.9.0 uses ESP-IDF v6.1.1 and requires signed OTA images.

## Build and test

Install and activate the ESP-IDF version in [`.idf-version`](.idf-version).
Run these commands from the repository root.

```sh
. /path/to/esp-idf/export.sh
idf.py build
bash tests/run.sh
```

The host tests require a C compiler, OpenSSL development files and the cJSON
source fetched by the ESP-IDF build.
The [board setup guide](docs/board-setup.md) covers provisioning, USB flashing
and hardware checks. Confirm the board revision and the device's existing
firmware before writing flash.

## Documentation

| Guide | What it covers |
| --- | --- |
| [Board setup and testing](docs/board-setup.md) | Pin assignments, SDK setup, private factory credentials, USB flashing and hardware checks |
| [Commands and SMS](docs/commands.md) | Owner setup, permissions, atomic configuration changes, message limits and USB logs |
| [BLE protocol](docs/ble-protocol.md) | GATT identifiers, message framing, authentication and cloud onboarding |
| [Tracking, storage and diagnostics](docs/runtime.md) | Power and motion policy, journal limits, cellular exchange, retries and recovery |
| [Signed OTA updates](docs/signed-ota.md) | Board identity, manifest signatures, partition layout, trust bootstrap and rollback |

## Related repositories

- [Spurtrak project](https://github.com/matviienkop/spurtrak) covers the system and board hardware.
- [Spurtrak Android client](https://github.com/matviienkop/spurtrak-android-client) handles setup and device management.
- [Spurtrak backend](https://github.com/matviienkop/spurtrak-backend) handles device accounts, telemetry, remote commands and firmware releases.
- [Project board](https://github.com/users/matviienkop/projects/2) tracks work across repositories.
