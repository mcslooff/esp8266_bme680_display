# Home Monitor MQTT preparation (#20)

## Status and boundaries

This prepares the firmware side of
[Home Monitor's operator runbook](https://github.com/mcslooff/home-monitor/blob/main/docs/operations.md)
and its [firmware handoff](https://github.com/mcslooff/esp8266_bme680_display/issues/20).
**Physical cutover remains paused until the hardware checklist below is passed.**
The implementation has been built and host-tested, then flashed to the intended
device with firmware readback and startup checks. V3 migration in RAM was observed.
It has **not** been configured or verified against the intended Home Monitor
account; firmware startup alone does not establish cutover compatibility.

Use only the owner's explicitly trusted, isolated private LAN. MQTT and the
settings HTTP connection remain plaintext; this work does not commission TLS,
authorize public exposure, or change the broker's account/permission policy.
Do not broaden broker permissions to make an incompatible device connect.

## Configuration contract

Use the existing authenticated settings form (`GET /`, POST the complete form).
Keep HTTP settings authentication enabled. All fields are staged first; validation
failure returns HTTP 400 without changing active settings or EEPROM. A failed
EEPROM commit returns HTTP 500 without restarting or applying the staged config.
Only a successful Save commits the complete configuration and reboots.

| Form / `/settings` JSON field | Meaning / byte limit excluding terminating null |
| --- | --- |
| `mqttBrokerAddress` | Broker hostname/IP, maximum 199; not a URI with credentials |
| `mqttPort` | Decimal port, 1–65535 |
| `mqttUsername` | Exact per-device account username, maximum 99 |
| `mqttPassword` | New account secret, maximum 63; Home Monitor's 43-byte generated secret fits |
| `mqttClientId` | Exact `<username>:v<generation>` supplied by account metadata, maximum 121 |
| `mqttPublishTopic` | Exactly one concrete topic, maximum 79 |
| `mqttListenerTopic` | **Empty** for a Home Monitor publish-only DEVICE account |

Explicit client IDs require a matching username prefix and a positive decimal
generation (up to 20 digits, no leading zeros). The generation is persisted as
part of the **exact client-ID string**, not generated, incremented, or inferred
from the MAC address. Copy current metadata; do not guess account generations.
Home Monitor topics must be `sensors/<deviceId>/measur`, where device ID is 1–64
ASCII letters/digits, `_` or `-`. Do not derive it from the MAC, hostname or
username unless the account metadata actually specifies that value.

The configured concrete topic is the sole MQTT publication destination for both
new and replayed measurements. There is no shared-topic fallback, expansion,
fan-out, or automatic subscription. Empty/wildcard publish topics are not sent.
Existing buffered JSON is not rewritten; changing the topic routes its future
replay to the newly configured topic. The payload's existing MAC identity and
measurement schema remain unchanged. Plan backlog handling with the operator.

A blank explicit client ID preserves the legacy library-generated client-ID
behavior; migration does not opt existing installations into Home Monitor.
Legacy listener settings are retained, with room for 79 bytes. For Home Monitor,
clear any inherited listener before Save: a non-empty explicit client ID enforces
an empty listener and the concrete Home Monitor topic format.

## Secret handling and rotation

`/settings` returns `mqttPassword: ""`, never the stored MQTT password, and uses
`Cache-Control: no-store`. An omitted or blank password input keeps the saved
secret. This is intentional: do not overwrite a working secret with an empty
field when changing unrelated settings. Other pre-existing WiFi/HTTP password
fields still exist in this authenticated endpoint; **do not share its raw JSON**.

No real accounts or secrets are included in source/tests. Never paste a live
secret into a terminal command, issue, PR, screenshot, serial transcript, or test
fixture. Use the private authenticated form and permitted in-memory configuration
checks; keep browser/network request logging and shell tracing disabled.
Credentials remain stored unencrypted in EEPROM, so raw flash backups must be
private and treated as secret material.

For initial provisioning or rotation:

1. Have the authorized Home Monitor operator provision/rotate the DEVICE account
   through the existing administration workflow. Receive the new secret and
   exact current client ID privately; do not perform administration or rotate a
   production account just to run a firmware test.
2. In one form submission, enter username, new secret, exact client ID and the
   account's one granted measurement topic; clear listener topic. Leave unrelated
   settings as loaded. Enable MQTT publishing when the operator authorizes the
   intended permitted-operation test.
3. A changed explicit identity/generation requires a non-empty new secret input.
   A changed secret on an already explicit account also requires an updated
   client ID. Partial rotations are rejected without applying any settings.
   These checks ensure a coherent submission, not that a secret matches broker
   metadata; normal authenticated publication is the required verification.
4. Save & reboot is the supported update boundary. An existing connection is not
   hot-swapped while its settings are being edited. Every connection/reconnect
   sets the configured client ID and credentials before connecting.
5. Confirm a normal measurement at the receiver. MQTT QoS remains 0: queued
   publication is not a broker/receiver delivery acknowledgment.

## EEPROM V3 → V4 migration and recovery

The 16-byte header/magic, CRC algorithm, configuration offset (16) and emulated
EEPROM reservation (2084 bytes) remain unchanged. V3's 1420-byte payload contains
20-byte topic arrays and no client ID. V4 has 80-byte topic arrays and a 122-byte
client-ID field, and fits the same reservation. Frozen V3 topic sizes and
layout assertions prevent accidentally interpreting an expanded struct as V3.

Before an authorized flash, identify the actual device/build/layout and take a
verified private full-flash backup plus the matching firmware artifact. Do not
touch the LittleFS partition during this firmware update. Follow the backup
principles in [the LittleFS migration guide](littlefs-migration.md), but **do not
repeat filesystem conversion or upload a filesystem image** for this change.
Keep a second backup copy; never print EEPROM/flash contents to diagnostics.

On boot:

- V3 is accepted only with the expected header size, bounded payload, valid CRC
  and terminated strings. All existing WiFi/AP, HTTP, MQTT, NTP, power and
  measurement settings are copied. Expanded topics retain the original bytes;
  explicit client ID starts empty. The migration is in RAM only, with a
  secret-free notice. No automatic EEPROM commit occurs.
- V4 is loaded only with the correct size/CRC and terminated strings.
- Invalid, unsupported or allocation-failed loads do not replace the caller's
  configuration. Startup uses RAM defaults and reports that EEPROM was **not**
  overwritten. Stop the cutover and recover the saved installation settings;
  do not mistake default AP/settings for a successful migration.
- An explicit successful Save writes a complete CRC-protected V4 image. An
  explicit factory reset also writes defaults; it is not a migration/recovery
  step. The save writes the payload/header into the existing emulated sector;
  there is no new dual-bank/power-fail-safe journal.

Before the first V4 Save, the V3 EEPROM image remains intact across reboot.
After V4 Save, old firmware cannot interpret the expanded layout; older startup
code may overwrite it with defaults. **A firmware-only rollback after V4 Save is
unsafe.** Freeze and privately back up the current device first, preserve/export
new settings and any new LittleFS backlog, then restore a coherent compatible
firmware/EEPROM backup using the established operator recovery process.
Restoring an older full flash also rewinds filesystem contents and settings.
Keep filesystem format compatibility and current credential generations aligned:
an old secret/client ID is not made valid by restoring a device backup. Reconcile
account metadata through the normal authorized operator workflow.

Power loss during EEPROM commit can leave an invalid image. The new loader
preserves it rather than overwriting it automatically, but it cannot reconstruct
lost bytes. Use the verified backup or a reviewed forward fix; do not erase,
format, downgrade broker permissions or silently revert to anonymous MQTT.

## Verification and required hardware record

Automated host tests use **synthetic accounts and in-memory fakes only**:

- CRC-checked V3 conversion preserves every existing configuration section;
  migration does not commit, and corrupt/unsupported images leave input/EEPROM
  unchanged.
- V4 Save/load, simulated power cycle, 79-byte topic persistence, 43-byte secret
  persistence, credential/client-ID rotation and EEPROM commit failure.
- Settings staging rejects overflow, incoherent rotations and invalid topic/ID
  shapes without mutating the current account. Settings JSON preserves the full
  topic and client ID while returning no MQTT password.
- Normal simulated authenticated publication/reconnect uses the exact configured
  identity and one concrete topic; a publish-only account never subscribes.
  Diagnostics do not contain account secrets or the configured client ID.

Build with `pio run --environment nodemcuv2`. Run the existing formatting,
sanitizer and coverage gates documented in the root README. Coverage thresholds
remain scoped to production publishing code, not EEPROM/UI code.

**Before closing #20**, an authorized operator must record, without secrets:

| Evidence | Status for this change |
| --- | --- |
| Tested firmware commit/artifact SHA-256 | Flashed uncommitted working tree based on `734d0de`; artifact `fb228de5185c323ab2160b19fc078125482bebebd68faa428a66975d162bebe2`; private source snapshot retained |
| Device model/ID and existing EEPROM version | 4 MiB ESP8266/NodeMCU, MAC `84:f3:eb:5b:05:1b`, CP2104 serial `017D30C5`; V3, 1420-byte payload, CRC verified before writing |
| V3 migration, unchanged installation settings, V4 Save and cold power-cycle persistence | Real startup logged V3 migration in RAM; EEPROM was byte-identical in pre-boot readback. V4 Save, field-by-field runtime comparison and cold power-cycle persistence still pending |
| Exact metadata client ID/generation and concrete topic | Synthetic values only; real account selection pending |
| Normal authenticated measurement at Home Monitor/Camel receiver | Pending |
| Ordinary reconnect with the same identity/topic | Host verified only; hardware pending |
| Authorized rotation: new secret and client ID together, reboot and normal measurement | Host verified only; hardware pending |

### Firmware-only device update — 2026-11-29

A private 4 MiB backup was checked against device MD5 and copied to a second host
directory before writing. Only the firmware region was programmed. Full readback
verified the firmware bytes and unchanged LittleFS, EEPROM, SDK and all other
unwritten regions before reboot. No filesystem image was uploaded.

First boot reported V3 migration in RAM, BME680 initialization, a successful
LittleFS mount with auto-format disabled, HTTP server startup and WiFi connection.
MQTT remained disconnected during the 40-second capture; no authenticated Home
Monitor publication/reconnect or rotation result is claimed. No MQTT account,
secret, topic, client ID or persisted configuration was changed by the update.
An explicit settings Save is still required to persist V4.

The verified backup, actual firmware artifact, source snapshot, flash result and
private boot log are retained outside Git in the device backup directory. Do not
publish those raw artifacts: they contain installation settings and credentials.

Keep physical cutover paused on missing measurements, failed persistence,
unexpected identity/topic, listener activity for a publish-only account, or
inconsistent backend generations. No attack-style network scenarios, cross-device
publication attempts, or live-account secrets in test diagnostics are needed or
authorized by this firmware task.
