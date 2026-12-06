# BLE protocol v1

Service: `7d710000-9332-4aa9-9946-91c0327c0001`.
Command characteristic: `7d710001-9332-4aa9-9946-91c0327c0001`, encrypted write with response.
Reply characteristic: `7d710002-9332-4aa9-9946-91c0327c0001`, encrypted read.

One connection and one outstanding request. UTF-8/ASCII command language; current commands are ASCII. Writes may be fragmented to `MTU-3`; `\n` terminates the frame. Frame maximum is 511 bytes including newline. Replies fit 511 bytes. Android requests MTU 517 and also handles the default MTU by chunking writes and long characteristic reads.

```
<request-id> CHALLENGE\n
<request-id> HELLO setup=0 salt=<32hex> nonce=<32hex> auth=key
```

The request ID correlates the polling read with the last completed request. It is not an authorization credential. When `setup=1`, ordinary commands are allowed without an application signature. This intentionally open commissioning mode ends when OWNER is saved. The salt is retained for configuration compatibility and is not used to derive the BLE key.

For authenticated commands, use the independent 32-byte BLE key. The 30-minute challenge nonce is connection-specific. Sequence starts at 1, strictly increases, and resets only after a new CHALLENGE. HMAC-SHA256 hex is lower-case.

```
C\n<nonce>\n<sequence>\n<command>
R\n<nonce>\n<sequence>\n<response-body>
```

Wire request and response:

```
<request-id> SEC <sequence> <request-hmac> <command>\n
<request-id> SEC <sequence> <response-hmac> <response-body>
```

After owner provisioning, commands without valid signatures are rejected. The phone verifies signatures before treating a response as confirmed. Five failed MAC attempts block BLE authentication for 30 minutes across reconnects; SMS ownership remains available. The block resets on device reboot.

`OWNER SET <phone> PIN <pin> KEY <64hex>` provisions ownership and the app key in one persisted change. SMS commissioning may omit KEY; the firmware-generated key can later be retrieved by the owner using `GET BLEKEY`. Key rotation uses `SET BLE_KEY <64hex>`; its response is authenticated with the old key, subsequent requests require the new one. Rotation takes effect before the response, so a lost response may require owner SMS recovery. No sensitive operation should be blindly retried.

LE Secure Connections/Just Works bonding encrypts the radio channel, but commissioning has no MITM authentication. It must occur in a trusted physical setting. The separate random application key supplies command/reply authentication after commissioning. The SMS guest PIN does not authorize BLE, and a BLE bond alone is insufficient. Physical flash protection and per-phone key revocation are not yet implemented.


## Spurtrak cloud onboarding (firmware 0.3.0)

`IDENTIFY` returns `OK id=<12hex> cloud=<0|1> sim_phone=<number|-> upload=1`.
The ID uses the Wi-Fi station MAC, not the Bluetooth address. The SIM number is
best effort from AT+CNUM, and must be confirmed by the user. It may be unavailable.

`CLAIM <64-lowercase-hex-server-challenge>` returns `OK proof=<64hex>`.
Both commands require the existing signed BLE envelope after local commissioning.
Before commissioning they are allowed over the encrypted setup connection.
The proof is HMAC-SHA256 with factory `cloud/claim_key`, over the ASCII bytes
`spurtrak-claim` + newline + the challenge. The per-device key is SHA256 of the
opaque device token issued by tracker-admin. This is separate from the BLE key;
no command exports the factory key or token. Do not expose token hashes from MongoDB.

The authenticated app obtains a five-minute challenge from the backend, applies
and rereads local settings, then relays the proof to claim the device. Challenges
are bound to account and device. An already claimed device cannot be taken by a
second account. Same-owner retries succeed without modifying existing metadata.
A lost setup response requires reconnecting; the phone saves its generated BLE
key before writing ownership, so it can recover the connection.

## Firmware 0.6.0 power policy

GET CONFIG and GET SETTINGS retain record/send for old readers, now both reflecting
the automatic cycle. They also return power=auto, cycle, battery_mv and
battery_percent (-1 if unavailable), and external_power (1 for inferred USB power).
STATUS adds the same fields. External power keeps the tracker awake with a
120-second cycle. Battery power uses 300/900-second deep-sleep cycles. Interval SET
commands are rejected atomically; clients must remove manual interval controls.
Deep sleep disconnects BLE. Reset opens a two-minute configuration window when
Bluetooth is enabled; timer wakes run one measurement/upload cycle.
