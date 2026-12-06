# Spurtrak tracker firmware 0.8.0

[Project board](https://github.com/users/matviienkop/projects/2)

Part of [Spurtrak](https://github.com/matviienkop/spurtrak). See the project repository for architecture, hardware and links to the other components.

Standalone ESP-IDF **v6.1.1** project for LILYGO T-SIM7000G PCB 20200415, ESP32-WROVER-E, 16 MiB flash. Versions 0.2.2/0.2.3 were flashed on 2026-12-03; USB logs confirmed BLE advertising, Flash fallback, SIM READY, GSM registration and SMS initialization. A real v0.2.2 STATUS exchange was confirmed on the user's phone. Version 0.2.4 adds atomic batch settings to the readable SMS replies introduced in 0.2.3. Current host tests cover both; Russian multipart display and batch commands still need an end-to-end phone check.

## What runs

- Startup probes UART rates 9600/115200/57600/38400/19200 (two attempts each), then applies PWRKEY only if all probes fail. Normal AT transactions retain late-response protection.
- One modem task owns UART1, polls GNSS and processes incoming SIM-stored SMS. It parses complete AT response lines and unsolicited messages without flushing unread UART data.
- Incoming single-part GSM7 and UCS2 SMS containing ASCII commands are decoded in PDU mode, including their numeric international sender. Multipart/UDH, binary, alphanumeric sender and unsupported character encodings are rejected, not partially executed. Use English command keywords.
- SMS polling every five seconds when the modem is responsive, up to 16 received messages per pass. SIM slot zero is valid and is processed/deleted like other slots. Processed commands and persisted non-command messages are deleted from the SIM store; unrelated stored outgoing messages are left alone. Non-command messages are durably journaled for server delivery before their SIM slots are deleted. A failed deletion is retried before another execution in the same boot. A reboot between execution and deletion can cause replay; vehicle/CAN commands are not implemented.
- Replies use `AT+CMGS` PDU mode and require both a message reference and final OK. No blind resend after an ambiguous timeout. Wrong PINs are silent. Outgoing traffic is limited to 30 SMS segments/hour per boot. GSM7 replies up to 160 characters use one segment; Unicode BMP replies use UCS2 (70 characters single-part, 67 per concatenated part, at most four parts/268 characters). All parts share a concatenation reference and are submitted sequentially; failure stops the remaining parts without automatic retry. Incoming multipart commands remain unsupported.
- Current startup selects **GSM/2G only** with `AT+CNMP=13` because the board documentation limits SIM7000G SMS to GSM. This is a persistent modem setting. LTE and cellular IP are not configured in this version. SIM registration, SMS service and 2G roaming still depend on the operator. SIM PIN must be disabled using a phone for these first tests; no automatic PIN attempts are made.
- Real encrypted NimBLE GATT service and Android pairing. Bluetooth defaults ON and can be disabled or re-enabled by owner SMS. OFF stops advertising, disconnects and deinitializes the BLE stack after a two-second reply window.
- Open commissioning until the first owner is saved. First owner and PIN are one NVS update. Up to five permanent numbers, including owner. Unknown SMS numbers can authenticate for 30 minutes. Five incorrect PINs block that number for 30 minutes; twenty global attempts/30 minutes bound PIN work. Sessions reset on reboot, normal commands do not prolong them.
- Independent random BLE application key. A temporary SMS guest cannot retrieve it or become a BLE administrator. The Android app creates/saves its key during BLE commissioning; when commissioning by SMS, the owner can retrieve the firmware-generated key with `GET BLEKEY`. Key rotation revokes all clients sharing the old key.
- HMAC-authenticated BLE commands and replies bound to a random connection challenge and monotonic sequence. Replays, tampering, old connections and expired challenges are rejected. Radio pairing by itself never grants post-commissioning command rights.
- NVS schema 3 with revision, salted PBKDF2-HMAC-SHA256 SMS PIN verifier and independent BLE key. Schemas 1/2 migrate without erasing ownership. Corrupt/incompatible NVS stops startup rather than silently reopening access.
- Valid GNSS fixes populate `LOC` and append to an SD JSONL journal or the internal Flash ring when SD is unavailable. Records carry schema/device/boot/sequence/uptime/UTC/source/type/data. No valid fix yields `ERR NO_FIX`; an old fix includes its age instead of pretending to be current.

## USB SMS diagnostics

UART0 console at 115200 baud logs `sms: RX` (SIM slot, sender, size), `TX submit`, `TX network_accepted` (modem message reference), and `TX unconfirmed`/prompt/encoding/rate-limit failures. `network_accepted` is confirmation from the modem/network, not proof of handset delivery. Unsupported PDUs, silent command handling and pending SIM deletion are visible. SIM PIN state, GSM registration, SMS storage usage and signal quality are logged every 30 seconds; modem errors retain numeric CMS/CME codes. This does not send unsolicited diagnostic SMS.

Only `STATUS`, `LOC`, `HELP` (case-insensitive) and their replies are logged in full. Other command/reply bodies are replaced with `<redacted>` so PINs, BLE keys and APN credentials do not enter the console log. Sender/destination phone numbers and `LOC` coordinates remain private data: local captures and backups belong in ignored `results/`. USB logs are live diagnostics, not a persistent SMS archive on the device.

## Readable SMS replies

`STATUS` reports SIM/network, Bluetooth, active storage and whether the owner is configured, in Russian. When a position exists it includes its age in seconds and a Google Maps point link; an old fix is explicitly aged, not presented as live. `LOC` returns the last position's age and map link or a readable no-fix message. BLE/server STATUS/LOC keep their machine-readable format for Android compatibility. These SMS replies can use several charged segments depending on tariff; the phone normally reassembles them into one message.

## Atomic SET batches

Use one `SET` followed by one or more whitespace-separated name/value pairs:

```text
SET OWNER +12025550123 PIN 24681357 RECORD_INTERVAL 10 SEND_INTERVAL 60 BT ON
SET RECORD_INTERVAL 30
SET APN virgin-internet ROAMING ON
SET PHONE2 +12025550124 PHONE3 -
```

Phone/PIN values above are placeholders. Supported names: `OWNER`, `PIN`, `BT`, `BLE_KEY`, `RECORD_INTERVAL`, `SEND_INTERVAL`, `APN`, `APN_USER`, `APN_PASS`, `SERVER`, `ROAMING`, `PHONE2` through `PHONE5`. Names and ON/OFF ignore case; values retain case. Values cannot contain whitespace; quoting is not supported. `-` clears APN_USER/APN_PASS and PHONE2–PHONE5. During initial setup OWNER must occur together with PIN in that batch, in either order. Afterwards the current owner or an authenticated BLE application can use `SET OWNER +...` to change the owner without changing PIN or BLE keys. The previous owner loses owner rights; guest sessions are revoked after a successful save. If the new owner was a trusted contact, its old trusted slot is cleared unless that slot is explicitly assigned in the same batch. Later `SET PIN ...` changes the PIN. Other settings can be configured individually before ownership. Trusted slots require an owner, cannot duplicate another slot and do not grant owner administration rights.

Every pair is validated in a copy before one NVS save and one revision increment. Unknown/repeated parameters, missing values, invalid values, hashing/storage errors reject the entire batch. Sessions are revoked only after a successful PIN/owner/trusted-number update. SMS replies identify the offending parameter without echoing values; success reports how many parameters were saved. BLE keeps `OK SAVED rev=...` and structured errors. Existing OWNER SET, PIN SET, BT ON/OFF and PHONE ADD/DEL remain supported. Batch settings require owner access after commissioning; guest PIN sessions remain read-only.

The input limit is 255 ASCII bytes, and SMS commands must fit one incoming GSM7 SMS (160 characters) or one UCS2 SMS containing ASCII commands (70 characters). Use several independent commands or BLE for larger configurations. Atomicity applies per command, not across several SMS.

## Commands

One ASCII command per SMS/GATT request. Keywords ignore case. Phone numbers must use `+` and 7–15 digits; do not compare only suffixes. The app supplies +48 for nine-digit Polish input. PINs are 6–8 digits.

| Command | Access / effect |
|---|---|
| `OWNER SET +48... PIN <PIN>` | Open commissioning only; owner and PIN saved together |
| `OWNER SET +48... PIN <PIN> KEY <64hex>` | BLE app commissioning with its random key |
| `AUTH <PIN>` | Unknown SMS number; grants 1,800 seconds, then resend original command |
| `LOGOUT` | End own temporary SMS session |
| `HELP`, `STATUS`, `LOC`, `GET CONFIG` | Authorized read access, or open commissioning |
| `GET NETWORK`, `GET PHONES` | Owner or commissioning; APN password is not returned |
| `PHONE ADD +48...`, `PHONE DEL +48...` | Owner; the owner cannot be deleted |
| `PIN SET <PIN>` | Owner; revokes temporary SMS sessions, not independent BLE keys |
| `SET OWNER <phone>` | Current owner / authenticated BLE app; replace owner and retain PIN/key |
| `GET BLEKEY`, `SET BLE_KEY <64hex>` | Owner; retrieve/rotate application access key |
| `BT ON`, `BT OFF` | Owner or commissioning; controls the radio |
| `SET RECORD_INTERVAL <seconds>` | Owner or commissioning, 1–86,400 |
| `SET SEND_INTERVAL <seconds>` | Sets the interval between mobile connections, 1–86,400 |
| `SET APN <value>` | Stores APN |
| `SET APN_USER <value>`, `SET APN_PASS <value>` | Stores credentials; `-` clears them |
| `SET SERVER https://...`, `SET ROAMING ON/OFF` | Sets internet configuration |
| `UPLOAD NOW` | `ERR NOT_IMPLEMENTED`: manual triggering is not implemented; scheduled HTTPS upload is active |

Additional trusted SMS numbers currently have read-only access. Administrative mutation is owner-only. CAN/raw transmission and factory reset commands do not exist.

## BLE wire format

See the self-contained [protocol document](docs/ble-protocol.md). The Android repository is a sibling project and has its own copy. One request at a time; fragmented write-with-response then correlated polling reads. Commands share the same authorization/configuration engine as SMS.

Initial BLE setup intentionally accepts nearby users. LE Secure Connections/Just Works encrypts radio traffic but does not authenticate initial pairing against MITM. Finish commissioning in a trusted setting. Afterwards the independent random key authenticates commands and replies. The firmware does not yet enable flash encryption or secure boot. Owner SMS retrieval sends a sensitive key by ordinary SMS; use local commissioning when possible. Keys/PINs are not logged.

## Local journal and remaining work

SD uses SPI, no automatic formatting or deletion. Each boot creates a new exclusive journal, each write is flushed/fsynced. Missing, full or faulty SD switches logging to the dedicated internal Flash ring. A failed SD write is retried in Flash with the same record identity; an ambiguous SD failure can leave a copy on both media, so uploads deduplicate by device/boot/sequence. exFAT is not configured; a factory-formatted 128 GB card may not mount. Card formatting requires a separate decision.

Flash uses the unencrypted `telemetry` data partition at `0x310000`, size 2 MiB. Existing NVS and application offsets are unchanged. The updated partition table must accompany a future authorized flash; an app-only update with the old table has no Flash fallback. No whole-chip erase is required. The partition occupies previously unallocated space; it must be reserved when planning OTA partitions.

Each 4096-byte sector holds one 512-byte generation header and seven 512-byte record slots. A slot contains little-endian magic/length, up to 496 bytes of JSONL, CRC32 over bytes 0–503, and a commit marker programmed last. Sector headers use versioned magic and a 64-bit generation at offset 8 with the same checksum/commit scheme. Startup scans headers and consumed slots without erasing. Partial records consume their slots and are skipped on read; a new sector is erased only when the ring advances to it. No per-record NVS cursor or erase-on-reboot is used. The uploader visits records after its durable cursor and advances it only after the backend acknowledges all event identities.

Capacity is 3578–3584 records as sectors rotate, about 9.9 hours at one event per 10 seconds, less with boot/other events. Filling the ring replaces the oldest sector, including records not yet uploaded. Records larger than 496 bytes are rejected without truncation on either backend; future CAN events must fit or be split. For continuous 10-second recording each sector sees about 2.4 erases/day, excluding faults. Actual endurance depends on the unidentified Flash chip and operating conditions; this is not a lifetime guarantee.

SD is preferred at boot and is never formatted automatically. Once SD writing fails, the current boot stays on Flash. Hot insertion/remount and migration between media are not implemented: reboot to select a newly inserted SD. Existing Flash history is retained when SD is selected; the uploader inspects both media. `STATUS` reports `sd=1 flash=0`, `sd=0 flash=1`, or both zero when unavailable. A Flash I/O failure disables that ring until reboot and is logged; it does not stop GNSS/SMS/BLE. Fault-injection tests cover torn record/header writes and interrupted sector erase, but physical brownout/card tests remain necessary.

Still pending: physical SD power-loss validation, SD retention policy, SD hot insertion and CAN. `fsync` alone is not a FAT/card power-loss guarantee. Archive files remain untouched. SMS transmission can block GNSS polling for up to 60 seconds; location age exposes this rather than hiding it. A future asynchronous modem scheduler can improve sampling during poor network conditions.

## Build and tests

```sh
. ~/.esp-idf/export.sh
idf.py build
bash tests/run.sh
```

Run `idf.py build` from the repository root. The SDK selected by the shell must match `.idf-version`. No flash command is part of the build/test scripts.

Host tests require a C compiler and OpenSSL headers. ASan/UBSan cover commissioning, persistence failure, PIN roles/expiry/reboot, GSM7/UCS2 PDU parsing, malformed messages, BLE HMAC/tamper/replay/expiry/reconnect and key rotation. Host crypto uses OpenSSL; the device uses the ESP-IDF PSA implementation. LeakSanitizer is disabled under the ptrace sandbox.

## Hardware and first test

UART1 TX27/RX26, DTR25, PWRKEY4. GPIO5 is not a modem reset. GNSS antenna is enabled via modem GPIO48. SD MOSI15/MISO2/CLK14/CS13. The inserted SD previously blocked downloader boot via GPIO2; remove it before a separately authorized USB flash.

Next hardware tests: commissioning, reconnect, BT OFF/ON via owner SMS, SMS from owner/unknown number, wrong/correct PIN, 30-minute expiry, GNSS map, settings across restart and absent SD. Use one test SIM with SMS service and verify network registration before relying on remote control. Firmware compilation and host tests do not establish radio interoperability or carrier SMS delivery.

Reference: [SIM7000 AT manual](https://simcom.ee/documents/SIM7000x/SIM7000%20Series_AT%20Command%20Manual_V1.04.pdf), sections CMGF/CMGL/CMGR/CMGS/CMGD and CNMP.

Firmware 0.2.5 adds `owner_set` and `pin_set` flags to `GET CONFIG` without returning the PIN/hash. The Android app uses `GET PHONES` to load the actual owner and all trusted slots.


## Spurtrak onboarding in 0.3.0

The BLE name is Spurtrak. Factory NVS namespace `cloud` stores a unique
`device_token` and `claim_key`; generate it outside source directories using
`tools/prepare_cloud_nvs.py` and private tracker-admin JSON. The app reads
`IDENTIFY`, writes/rechecks primary settings and uses `CLAIM` to prove possession
to the backend. See the BLE protocol document. No factory secret is in the image
or returned over BLE. Initial setup is still Just Works in a trusted physical
setting; a BLE bond alone is not authorization after commissioning.

AT+CNUM reads the SIM's optional subscriber number during modem status checks.
It is not logged and is returned only through BLE IDENTIFY. If unavailable, the
app offers manual entry; it does not send an SMS or run USSD to discover it.
The current Virgin SIM returned ERROR during the hardware check. Cellular
upload is implemented in 0.4.0 using the saved SERVER and send interval.

## Mobile exchange in 0.4.0

The modem switches UART to 115200 baud and dials PPP with the configured APN. ESP32 performs HTTPS with the ESP-IDF certificate bundle and refuses redirects; valid wall-clock time currently comes from GNSS. Without a valid clock, mobile exchange waits for a fix. PPP DNS uses 8.8.8.8/1.1.1.1. SIM7000 lacks CMUX support in this setup, so short data sessions pause SMS and GNSS polling; sample spacing can exceed RECORD_INTERVAL. SMS commands continue between data sessions.

Every connection polls one backend command even when telemetry is empty, then sends up to eight 16-event batches subject to a time budget (individual network timeouts can extend a session). NVS stores the last remote command identity and result before acknowledging. A reset during execution reports an uncertain outcome and does not blindly repeat the command. The first remote whitelist is read-only status/location/network/config and recording/sending intervals; it cannot expose BLE keys or PINs.

Non-command SMS PDUs are split into bounded journal records with a SHA-256 message identity. Failed local persistence keeps the SIM slot for retry. The backend reconstructs/de-duplicates fragments; radio multipart SMS are displayed as numbered parts. Flash ring capacity is finite and still overwrites its oldest sector when full, even offline. SD files are retained; acknowledged offsets are stored in server-specific sidecars. No SD formatting is performed.

Use app-only flashing at `0x10000` for updates to an already commissioned 0.3.0+ device. Do not erase NVS or the journal to install 0.4.0. Provisioning tokens remain in the private NVS image outside this source tree.

## Remote settings in 0.4.1

`GET SETTINGS` returns one locked snapshot of CONFIG, NETWORK and PHONES as `OK settings=1 ...`. Remote SET supports owner/PIN/trusted numbers, record/send intervals, Bluetooth/roaming, APN credentials and HTTPS server. The same validation and atomic NVS configuration save are used for BLE, SMS and server commands. A successful remote SET returns the actual resulting snapshot, not an optimistic acknowledgement. BLE_KEY and GET BLEKEY are not allowed remotely.

Remote replies allow up to 1024 bytes. PIN, BLE key and APN password are never included in the settings snapshot. The single NVS command-result blob now also tracks pending acknowledgement; results are retried against their original server, including after a server-address change. Legacy 0.4.0 result blobs migrate without executing the cached command again. A definitive rejected acknowledgement (401/404/409) releases the outbox; transport/server failures retain it. Interrupted execution is still reported as uncertain rather than repeated.

## Automatic power policy (0.6.0)

GPIO35/ADC1 channel 7 reads the battery through the board's 100k/100k divider.
The firmware averages 32 readings using ESP-IDF line-fitting calibration (1100 mV
reference fallback when eFuse calibration is absent). A generic single-cell
Li-ion voltage curve estimates charge, with 3850 mV mapped to 60%. This is not a
fuel gauge; USB charging, load, temperature and cell characteristics affect it.
Compare the reading with a multimeter before relying on its accuracy.

In 0.6.0, estimated charge 60–100% selected a 300-second wake cycle; below 60%, it was
900 seconds. An unavailable or implausible reading uses 900 seconds and reports
battery_percent=-1. Each cycle samples battery before radio startup, searches
for a GNSS fix for up to 120 seconds (blocking modem transactions can extend
this), journals a valid position when available and a battery event regardless
of fix, and attempts the existing HTTPS upload. No fix is fabricated. A cold
boot without a GNSS clock still cannot validate HTTPS; events remain queued.

Position and battery data carry battery_mv, battery_percent, cycle_seconds and
power_source (external, battery or unknown).
STATUS and GET CONFIG/GET SETTINGS expose the same estimate; SMS STATUS includes
voltage and approximate charge. SET RECORD_INTERVAL/SEND_INTERVAL is rejected
in the running automatic mode through SMS, BLE and server commands. Old NVS
interval fields remain for storage compatibility but do not schedule work.

Before deep sleep, BLE stops, in-flight configuration access is drained, GNSS
and antenna are disabled, and AT+CPOWD=1 requests modem shutdown. Its confirmation
is logged; failure is reported rather than claimed as successful power-off.
The journal is flushed/closed, UART TX becomes high impedance, PWRKEY/DTR are
held low, and the ESP32 timer wakes it for the next cycle. Sleep subtracts the
elapsed work from the 300/900-second cycle; an overrun sleeps at least one second.
Timer wake boots the application again; existing journal ACK cursors and device
credentials persist. No erase or reprovisioning is required.

Bluetooth, SMS handling and server commands are unavailable while asleep.
A physical reset provides at least a two-minute BLE setup window when Bluetooth
is enabled; an uncommissioned device stays awake and retains a two-minute grace
period after owner setup. Commands wait until the next successful connection.
Board-level current consumption and radio wake reliability require physical
validation; ESP32 deep sleep alone does not establish whole-board standby current.

Hardware observation on PCB20200415: GPIO35's divider is on VVBAT, downstream
of the VBUS-controlled Q7 switch, not directly on the battery holder. USB power
isolates this branch: the tested board reported 284 mV with a cell installed.
That is an unavailable battery measurement, not an empty cell. Verify percentage
on battery-only power. Two successful readings below 1000 mV, separated by
100 ms, infer external USB power on this board. ADC errors and intermediate
voltages remain unknown and use the 15-minute fallback.

External power selects a 120-second measurement/upload cycle without deep sleep.
The modem and BLE stay available between cycles. Source checks continue while
awake; unplugging USB restores the 5/15-minute battery policy. Connecting USB
during shutdown triggers an awake restart instead of deep sleep. Connecting USB
after deep sleep has already started takes effect on the next timer wake or RESET;
there is no dedicated VBUS wake pin. The inference depends on the unmodified Q7
circuit and is not a direct power-source measurement.
Reliable battery measurement while USB is connected needs a hardware sensing change.

RTC memory retains guest access deadlines, authentication counters and SMS reply
budget across timer sleep, subtracting time asleep. BLE session nonces are renewed.
Cold/manual resets retain the previous reset semantics; no NVS credential migration.


## Automatic board-specific OTA

After telemetry exchange, firmware checks for updates over the existing cellular
HTTPS connection. Updates require inferred external power or battery charge
strictly above 70%. At 70% or below, and when power is unknown, the update waits.
Power is checked again throughout the download. An update temporarily extends
the measurement cycle while it downloads and reboots.

This firmware identifies as board `lilygo_t_sim7000g_20200415`, chip `esp32`,
layout `tracker_ota_v1`, ESP-IDF project `spurtrak_tsim7000g_20200415`.
Version 0.8.0 has release number 800. Change both the CMake project version and
`main/firmware_identity.h` for a new release. Firmware for other boards needs its
own project identity and an explicit entry in [the backend board catalog](https://github.com/matviienkop/spurtrak-backend/blob/main/firmware/boards.json).
Unknown boards have no fallback release.

The server matches all compatibility fields. The device checks them again,
along with the same fields embedded in the binary's custom descriptor, before
writing. It also checks the ESP32 chip header, project/version descriptor, total
size and SHA-256. Downloads use validated HTTPS, the configured server origin
and the existing device token; redirects and arbitrary download URLs are rejected.
Artifacts use HTTPS and digest verification, not secure-boot signatures.

The partition layout preserves the existing NVS and journal addresses:

| Partition | Offset | Size |
| --- | --- | --- |
| NVS | 0x9000 | 24 KiB |
| PHY | 0xf000 | 4 KiB |
| Factory recovery application | 0x10000 | 3 MiB |
| Telemetry journal | 0x310000 | 2 MiB |
| OTA selection data | 0x510000 | 8 KiB |
| OTA slot 0 | 0x520000 | 3 MiB |
| OTA slot 1 | 0x820000 | 3 MiB |

Existing pre-OTA devices need one USB bootstrap update of the bootloader,
partition table, factory application and new OTA selection data. Back up the
existing flash first. Do not erase the chip or overwrite NVS/journal. After OTA
is active, use the publisher for normal updates; flashing only the factory slot
will not replace an application selected from an OTA slot. Do not reset OTA data
as part of ordinary firmware updates.

The updater writes the inactive slot and changes boot selection only after the
complete image passes validation. Failed transfers leave the active image intact.
Downloads have a ten-minute budget and retry on a later cycle. An independent
timer restarts the existing application if an HTTP operation stalls. UART
interrupts remain in IRAM during flash writes so PPP reception is not disabled.
The log reports each 64 KiB successfully written and explicit abort reasons. Bootloader rollback
is enabled. A new application must initialize storage and the modem, then confirm
itself within 180 seconds. A failed boot falls back to the prior application;
the failed release is remembered and is not automatically offered again to that
device. Network availability is not a startup health requirement. Before a successful OTA
restart, PPP is closed cleanly. Startup also pulses DTR to recover a modem left in
data mode by an unexpected ESP32 reset.

See [the backend firmware publishing guide](https://github.com/matviienkop/spurtrak-backend/blob/main/firmware/README.md) for validated, atomic release publication.


## Adaptive tracking (0.8.0)

| Power and state | Position recording | Upload attempt | Deep sleep |
| --- | --- | --- | --- |
| Battery 50–100%, moving | 30 seconds | 120 seconds, queued points | No |
| Battery 50–100%, stationary | 300 seconds | Each cycle | Between cycles |
| Battery below 50%, or unknown power/charge | 900 seconds | Each cycle | Between cycles |
| External power, moving | 30 seconds | 120 seconds, queued points | No |
| External power, stationary | 120 seconds | Each cycle | No |

The 50% boundary is inclusive (3800 mV on the approximate curve). Below it,
energy saving overrides motion. The existing OTA rule remains separate:
external power or a fresh battery estimate strictly above 70%.

Each eligible wake starts a bounded GNSS observation window after the first
fix. Movement needs two successive segments with reported speed at least
1.5 km/h and displacement at least 8 m. Startup stationary classification needs
three quiet fixes over at least 60 seconds within a 20 m area; after movement,
stationary classification needs 180 seconds of quiet valid fixes. Invalid data
and gaps over 90 seconds reset confirmation evidence. No fix is never proof of
standing still. An inconclusive startup window or loss of valid fixes for
120 seconds returns to periodic checks with state unknown. These initial
thresholds require validation on real walks.

Probe fixes are temporarily buffered: they are added to the journal if movement
is confirmed, otherwise only the initial periodic position is recorded. Confirmed
movement keeps GNSS and the antenna powered continuously. On a confirmed stop,
or entry into low-battery mode, queued events are sent before sleeping.
There is no accelerometer wake configured: movement beginning during deep sleep
is discovered at the next scheduled wake; the beginning of a trip can be absent.

Position/battery events include tracking_mode (moving, stationary, unknown or
energy_save), cycle_seconds and send_seconds. Position events also carry hdop
(-1 when absent). HDOP above 5 and repeated GNSS timestamps are excluded.
GET SETTINGS exposes separate effective record/send intervals, while manual
interval changes remain disabled. No configuration migration is needed.

One task still owns both GNSS AT commands and PPP on the modem UART. HTTPS,
SMS and OTA temporarily block position polling; missed sample deadlines are
skipped rather than filled with duplicate or invented points. Thirty seconds
is the target cadence, not a hard guarantee under poor connectivity. GNSS
remains powered through ordinary uploads. The CPU yields between tasks; forced
light sleep is not enabled without validating UART/BLE wake behaviour.

OTA executes synchronously before the sleep path. The device never enters deep
sleep while an OTA operation is running, and reboots only after verification.
Power eligibility continues to be checked by the OTA downloader itself.
