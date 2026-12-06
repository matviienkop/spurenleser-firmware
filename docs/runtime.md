# Tracking, storage and diagnostics

## Power and motion

The battery estimate comes from the GPIO35 divider and an approximate Li-ion
voltage curve. The board's Q7 circuit disconnects this divider from the cell
under USB power. Two low readings 100 ms apart infer external power. ADC
failure or an implausible voltage leaves the source unknown. Check the
estimate on battery power and verify the voltage with a multimeter.

| Power and motion state | Position interval | Upload schedule | Deep sleep |
| --- | --- | --- | --- |
| External power, any motion state | 30 seconds | 120 seconds | No |
| Battery 50–100%, moving | 30 seconds | 120 seconds | No |
| Battery 50–100%, stationary or unknown motion | 300 seconds | Each cycle | Between cycles |
| Battery below 50%, or unknown power or charge | 900 seconds | Each cycle | Between cycles |

These are target intervals. A single modem task owns GNSS, SMS and data
sessions. A blocking radio operation can delay the next sample. The tracker
skips missed samples. Boot and the end of commissioning provide a two-minute
setup window when Bluetooth is enabled. During deep sleep the tracker cannot
receive commands or detect motion or a power connection. A timer or manual
reset wakes it.

The tracker uses GNSS to classify motion. Two successive segments need
at least 1.5 km/h reported speed and 8 m displacement to confirm movement.
Initial stationary detection needs three quiet fixes over at least 60 seconds
within a 20 m area. After movement, the stationary threshold is 180 seconds.
Invalid data or gaps over 90 seconds clear evidence. After 120 seconds
without a valid fix, the motion state returns to unknown. A trip that starts
during timer sleep may lose its first segment. Field walks and drives are
needed to validate the thresholds.

Each cycle tries to get an initial fix for up to 120 seconds, subject to modem
timeouts. It records valid positions and battery readings. It rejects repeated
GNSS timestamps and fixes with HDOP above 5. The automatic policy controls
recording and sending intervals. Older persisted interval fields remain for
compatibility.

Before sleep the firmware stops BLE, drains in-flight configuration access,
requests modem shutdown, closes the journal and sets a timer. It subtracts
elapsed work from the cycle and sleeps for at least one second. A power
connection detected during shutdown triggers a restart. Connecting external
power after the tracker falls asleep takes effect at the next wake.

## Local event journal

The tracker prefers FAT microSD mounted over SPI. At boot it opens a new
exclusive JSONL file and flushes each write to disk. A missing, full or failed
card causes the tracker to switch to the internal flash ring for the rest of
the boot. Reboot after inserting a card. The firmware does not format cards,
configure exFAT, delete archived SD files or move records between media.
A successful filesystem flush cannot guarantee FAT or SD controller recovery
after sudden power loss.

The 2 MiB `telemetry` partition begins at `0x310000`. Each 4096-byte sector
has a 512-byte header and seven 512-byte slots. CRC32 and a commit marker let
a scan skip torn writes. Each event can hold up to 496 bytes including the
JSONL line ending. The ring holds 3,578–3,584 records depending on rotation.
It overwrites the oldest sector when full, even while the device is offline.
Boot, settings, SMS and diagnostics events use the same space as positions.

Events carry device, boot and sequence IDs. The uploader reads both media.
A failed SD write can leave a copy on each medium, and a lost acknowledgement
can result in a replay. The backend deduplicates by event identity. The
firmware saves flash progress in NVS and SD progress in per-server offsets
after the backend acknowledges all event IDs in a batch.

## Cellular exchange and settings

An exchange requires an owner, device token, configured APN and HTTPS server,
and a valid clock from GNSS. The SIM7000G connects to GSM packet data through
PPP. The ESP32 validates TLS against its certificate bundle and refuses
redirects. GNSS and SMS polling pause while PPP owns the UART.

The tracker polls the next backend command before sending up to eight
16-event telemetry batches, subject to the time budget. A pending command
result survives restart and is retried against the original server. If
execution was interrupted before the result could be saved, the tracker
reports `ERR EXECUTION_INTERRUPTED` and avoids executing it twice. The remote
command whitelist allows settings and device status operations and excludes
BLE key access.

Every saved configuration revision places a `GET SETTINGS` snapshot in a
two-entry NVS outbox. The tracker moves its chunks into the event journal
for delivery to the backend. The snapshot reports PIN and APN password
presence, and excludes PIN values, BLE keys and APN passwords. A successful
local settings write can prompt an early send. The initial boot snapshot
follows the upload schedule. Settings visibility still depends on available
journal space and a successful cellular exchange.

Non-command SMS messages use separate bounded journal fragments. The
tracker retains the SIM slot if journaling fails. The backend reconstructs
and deduplicates the fragments.

## Retry and recovery

Failed uploads increase the retry delay up to 30 minutes. Position recording
continues during backoff, and RTC memory preserves the remaining retry delay
across timer sleep. Consecutive cellular link failures trigger a network
reattach attempt, then a modem power cycle. HTTP failures leave the modem
running.

The USB console reports the active storage medium, modem state, power source,
OTA progress and failure reasons. The backend also receives boot and reset
information, power transitions, upload outcomes, and modem recovery events.
Upload diagnostics include GNSS search time, last-fix age, AT error counts,
signal readings and a bounded queue estimate. These diagnostics use the same
delivery path as telemetry and may arrive once service comes back.

The target firmware supports GNSS, SMS, BLE and cellular upload. CAN control,
motion-triggered wake, SD hot insertion and automatic SD retention are
outside the current implementation.
