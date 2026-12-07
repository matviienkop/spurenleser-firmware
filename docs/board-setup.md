# Board setup and testing

## Hardware

Use a LILYGO T-SIM7000G PCB 20200415 with an ESP32-WROVER-E and 16 MiB flash.
Connect the cellular and GNSS antennas and use a SIM with supported packet data service. Firmware 0.10.3 enables
GSM between exchanges and prefers LTE-M or NB-IoT for server data, with GSM fallback.
LTE access depends on the SIM and operator.
LilyGO lists SMS support as GSM-only. Disable the SIM PIN in a phone first. The firmware does not enter a
SIM PIN. Check coverage, roaming and the carrier APN before field use.

| Function | Connection |
| --- | --- |
| Modem UART1 | ESP32 TX GPIO27, RX GPIO26 |
| Modem control | DTR GPIO25, PWRKEY GPIO4 |
| GNSS antenna enable | SIM7000G GPIO48 |
| microSD over SPI | MOSI GPIO15, MISO GPIO2, CLK GPIO14, CS GPIO13 |
| Battery divider | GPIO35, ADC1 channel 7 |
| USB console | UART0, 115200 baud |

GPIO5 is unavailable as a modem reset control. An inserted microSD card has
interfered with downloader boot on GPIO2. Remove it before USB flashing.

## Build and host tests

Install ESP-IDF v6.1.1 for ESP32 and activate it in your shell.

```sh
. /path/to/esp-idf/export.sh
idf.py --version
idf.py build
bash tests/run.sh
```

Build from the firmware repository root. ESP-IDF reads the board configuration
from `sdkconfig.defaults` and the flash layout from `partitions.csv`. The app
image is `build/spurtrak_tsim7000g_20200415.bin`.

Host tests need a C compiler, OpenSSL development files and the cJSON source
fetched by the ESP-IDF build. On Debian-based hosts install `libssl-dev`.
The suite covers authorization, settings persistence, SMS
PDUs, mocked modem and BLE traffic, power and motion policy, journal failures,
upload acknowledgements, retry scheduling and OTA manifest and signature
validation. Tests use ASan/UBSan and host crypto adapters. The ESP-IDF build
checks the target PSA implementation and reports whether the image fits.

## USB installation and factory provisioning

On a clean board, use `idf.py -p PORT flash` to install the bootloader,
partition table, factory application and initial OTA selection data. For an
existing board, back up flash privately and follow the
[OTA bootstrap instructions](signed-ota.md#usb-bootstrap-and-rollback) for
its installed version. An ordinary update preserves owner settings, factory
credentials and the telemetry partition.

The backend registers each tracker by the ESP32 Wi-Fi station MAC rendered as
12 lowercase hex digits. Obtain the device's private JSON through the backend
`tracker-admin` workflow. Keep the JSON outside this workspace with mode 0600.
See the [backend provisioning instructions](https://github.com/matviienkop/spurenleser-backend).

```sh
python3 tools/prepare_cloud_nvs.py /path/outside/workspace/tracker.json
```

The script generates private `.nvs.csv` and `.nvs.bin` files beside the input.
The image seeds the `cloud` NVS namespace with a device token and claim key.
Write the image at `0x9000` only when provisioning a clean tracker. This write
replaces that tracker's NVS partition, including any settings it contains.
Run this command only after confirming the board is clean.

```sh
python3 -m esptool --chip esp32 --port PORT write-flash 0x9000 /path/outside/workspace/tracker.nvs.bin
```

Keep these files and full flash backups out of Git.

With the tracker nearby, use the Android app to complete Bluetooth setup,
save owner and network settings and claim the device in the backend. The app
can read the SIM's subscriber number when the modem provides it through
`AT+CNUM`. Enter it manually if the SIM has no stored number. See the
[BLE onboarding exchange](ble-protocol.md) and [SMS setup](commands.md).

## Hardware checks

1. Monitor the USB console with `idf.py -p PORT monitor`. Check modem
   detection, SIM readiness, serving radio and packet registration, BLE advertising and storage.
2. Commission over BLE, reconnect and verify owner settings after a restart.
   Check authorized `STATUS` and `LOC` over SMS plus owner control of Bluetooth.
3. Acquire an outdoor GNSS fix and confirm that the backend receives the
   corresponding position. Test the carrier APN and HTTPS origin on the SIM
   the tracker will use.
4. Check storage with and without microSD. Verify power transitions, sleep
   and timer wake on the exact hardware. Measure battery draw and check
   tracking during real movement.
5. On a test unit, check signed OTA acceptance, power gating and rollback.
   Verify the running release and the retained settings after reboot.

Host tests cannot establish carrier delivery, antenna performance, real-world
motion thresholds or SD behavior after sudden power loss.
