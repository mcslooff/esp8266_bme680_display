# SPIFFS to LittleFS: preserve first, switch offline

## Scope and safety contract

**Do not use a firmware-only OTA update as the migration. Do not run `uploadfs`,
`erase_flash`, or format the device to fix a mount error.** SPIFFS and LittleFS
share the same flash partition but have incompatible formats.

Inventory for this revision:

| User | Data / operation | Change |
| --- | --- | --- |
| `BufferedPublisher` | `buffer.json` (root), newline-delimited original JSON; append, seek/read, truncate a partial write, delete only after replay completes | Same file name, bytes, limits, and replay algorithm; injected FS is now LittleFS |
| `DisplayManager` | Filesystem total/used bytes; no files written | Reads LittleFS usage; mount failure displays `LittleFS error` |
| Sketch startup | Mount filesystem | Sets `LittleFSConfig::setAutoFormat(false)` **before** `begin()`; checks both configuration and mount |
| `ConfigManager` | EEPROM configuration, separate from the filesystem | Unchanged; do not overwrite its sector during migration |
| Web UI, measurement ring, logs | Embedded assets / RAM / serial | No filesystem files |

Inspect the actual device as well as the code inventory. The first migration
device contained `buffer.json`, `/buffer.jsonl`, `/test.txt`, `/at-it.txt` and
`/ohm.txt`. Only `buffer.json` is used by this revision; the other four historical
files must still be copied and verified, not deleted as unused.

No in-place or on-device SPIFFS conversion is implemented. A failed mount leaves
the partition untouched, logs `LittleFS mount failed; NOT formatted`, and keeps
the application running. **Buffering is unavailable** until recovery; failed live
publications cannot be persisted and are logged. Do not leave a production device
in this degraded state. New/unformatted devices also require explicit offline
provisioning of a LittleFS image.

The buffer's logical ceiling remains 2,000,000 bytes. Physical space and metadata
overhead can limit it earlier (the default partition below is only 1,024,000
bytes). Failed/partial appends are reported and truncated back where possible.
The OLED uses actual filesystem capacity, not the logical ceiling.

## Prerequisites: establish the actual layout

Arrange a maintenance window and serial access. These are **operator steps, not
commands run automatically by the firmware or CI**. Install this project's
Python requirements and activate `.venv`. Build the new firmware without upload:

```bash
pio run --environment nodemcuv2
pio pkg install --global --tool 'platformio/tool-mkspiffs@~1.200.0' \
  --tool 'platformio/tool-mklittlefs@~1.203.0'
```

Check both installed tools run (`--version`) before touching a device. On this
AArch64 host PlatformIO's SPIFFS package contains an ARM32 executable requiring
an unavailable loader. Use a supported maintenance host, or build a native
ESP8266-compatible tool in a new directory:

```bash
git clone --depth 1 --branch 0.2.0 https://github.com/igrr/mkspiffs.git \
  "$HOME/mkspiffs-esp8266-0.2.0"
make -C "$HOME/mkspiffs-esp8266-0.2.0" -j2 \
  CPPFLAGS=-DSPIFFS_USE_MAGIC_LENGTH=0
export SPIFFS_TOOL="$HOME/mkspiffs-esp8266-0.2.0/mkspiffs"
```

This core uses magic enabled, magic-length disabled, object metadata length zero
and aligned object index tables. Do not substitute an ESP32-configured tool.

The commands below apply **only** to a 4 MiB NodeMCU whose old and new builds both
use the repository's default `eagle.flash.4m1m.ld`:

- Filesystem flash offset: `0x300000`; size: `0xFA000` (1,024,000 bytes).
- SPIFFS/LittleFS tool geometry: page `256`, block `8192`.
- Linker symbols: `_FS_start = 0x40500000`, `_FS_end = 0x405FA000`,
  `_FS_page = 0x100`, `_FS_block = 0x2000`. These are mapped addresses, not the
  serial flash offsets. Confirm against the deployed build and its linker script,
  not merely the replacement firmware.
- Firmware starts at offset zero. Filesystem writes must end at `0x3FA000`;
  EEPROM and SDK sectors beyond it must remain untouched.

**Stop if the deployed layout, flash size, or filesystem geometry is unknown or
different.** Recover its build settings first and calculate the matching regions.
Keep the old firmware artifact, its configuration, commit ID and tool versions.
Raw backups contain credentials; use private storage and keep a second copy.

## 1. Freeze the device and back up before changing anything

Close serial monitors. Put the ESP into UART bootloader mode (GPIO0 low during
reset). Keep GPIO0 low through all flash operations, including verification, so
neither firmware boots between image writes. This also stops sampling/replay and
makes the snapshot consistent.

Use a **new, empty backup directory** per device/attempt:

```bash
PORT=/dev/ttyUSB0
CORE="${PLATFORMIO_CORE_DIR:-$HOME/.platformio}"
ESPTOOL="$CORE/packages/tool-esptoolpy/esptool.py"
SPIFFS_TOOL="${SPIFFS_TOOL:-$CORE/packages/tool-mkspiffs/mkspiffs}"
LITTLEFS_TOOL="$CORE/packages/tool-mklittlefs/mklittlefs"
BACKUP="$HOME/device-backups/nodemcu-before-littlefs"
umask 077
mkdir -p "$HOME/device-backups"
mkdir "$BACKUP"
python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset flash_id
python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset \
  read_flash 0 0x400000 "$BACKUP/flash-before.bin"
python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset \
  verify_flash 0 "$BACKUP/flash-before.bin"
dd if="$BACKUP/flash-before.bin" of="$BACKUP/spiffs-before.bin" \
  bs=4096 skip=768 count=250
sha256sum "$BACKUP/flash-before.bin" "$BACKUP/spiffs-before.bin" \
  > "$BACKUP/SHA256SUMS"
```

Check `flash_id` reports the expected 4 MiB device, the full dump is 4,194,304
bytes and the partition dump is 1,024,000 bytes. Stop on any failure. Copy the
verified backup and checksum manifest to another safe location before continuing.

## 2. Extract every file and verify the replacement image offline

Do not edit/reserialize `buffer.json`: its JSON semantics, CRLF bytes, record order
and any already-delivered prefix must be preserved. A RAM-only replay cursor is
not in the snapshot; replay after migration can duplicate that prefix.

```bash
mkdir "$BACKUP/extracted" "$BACKUP/verified"
"$SPIFFS_TOOL" -b 8192 -p 256 -s 1024000 -l "$BACKUP/spiffs-before.bin"
"$SPIFFS_TOOL" -b 8192 -p 256 -s 1024000 \
  -u "$BACKUP/extracted/" "$BACKUP/spiffs-before.bin"
"$LITTLEFS_TOOL" -a -b 8192 -p 256 -s 1024000 \
  -c "$BACKUP/extracted" "$BACKUP/littlefs.bin"
"$LITTLEFS_TOOL" -b 8192 -p 256 -s 1024000 \
  -u "$BACKUP/verified" "$BACKUP/littlefs.bin"
diff -r "$BACKUP/extracted" "$BACKUP/verified"
```

The trailing slash on the SPIFFS extraction directory is required: this version
of `mkspiffs` concatenates the directory and stored filename literally. Legacy
names such as `buffer.json` (without a leading `/`) would otherwise be written
beside the extraction directory and omitted from the converted image. Reconcile
the entire listing with extracted paths and sizes before packing.

Validate individual buffer lines as JSON as well as checking file bytes. An
observed legacy buffer had two JSON documents joined on one line and no final
newline. Do not silently discard or rewrite such data: retain the original raw
backup and obtain approval for repair. If repairing, use a separate staging
tree, add only the missing delimiters, and compare every original JSON document's
exact bytes and order with the repaired sequence. Archive repair offsets and
before/after checksums. A final newline also prevents the next append from joining
another record.

Check **all** commands succeed without errors, and reconcile the SPIFFS listing's
file names and sizes with the extracted tree. Expected project data is only
`buffer.json`; investigate/preserve any extra files rather than discarding them.
Inspect the buffer's size and record count against the outage/sampling history.
An unexpectedly absent/empty/truncated buffer is a stop condition, not permission
to provision an empty image. Tool extraction is not a filesystem integrity proof.
Keep the raw backup even after successful extraction.

Stop if extraction reports corruption, path conflicts, unsupported names or if
the LittleFS image cannot hold all files with free space for future appends.
Do not delete records to make it fit. Alternatively, restore/boot the old
SPIFFS firmware with its original partition, restore connectivity and let replay
drain. Confirm `Buffered replay drained`, then freeze/back up/extract again to
verify the file is absent before creating an empty replacement.

For a genuinely new device only, create the image from a deliberately empty
directory using the same LittleFS geometry; never treat a failed SPIFFS
extraction on an existing device as a new device.

## 3. Write both images, verify, then permit boot

Only after section 2 passes, with GPIO0 still low:

```bash
python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset \
  write_flash --flash_size keep 0 .pio/build/nodemcuv2/firmware.bin \
  0x300000 "$BACKUP/littlefs.bin"
python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset \
  verify_flash 0 .pio/build/nodemcuv2/firmware.bin \
  0x300000 "$BACKUP/littlefs.bin"
```

Stop on failure and retry/recover in the bootloader; never boot an incomplete
pair. Release GPIO0 and reset only after verification. Check the serial mount
message, EEPROM settings, OLED capacity, sampling and receiver delivery.
Once converted, future firmware-only updates with the same LittleFS layout
preserve the partition; filesystem uploads still replace it and are not routine
updates.

## Recovery and rollback

- **Failed LittleFS mount:** do not format. Stop the device in the bootloader,
  back up its current full flash, and investigate layout/image/corruption. The
  firmware does not repair it. Live samples during degraded operation may be
  unrecoverable, even though pre-existing flash bytes remain intact.
- **Before new measurements are accepted:** restore the original full dump to
  the **same device**, with GPIO0 low, then verify before booting:

  ```bash
  python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset \
    write_flash --flash_size keep 0 "$BACKUP/flash-before.bin"
  python "$ESPTOOL" --chip esp8266 --port "$PORT" --after no_reset \
    verify_flash 0 "$BACKUP/flash-before.bin"
  ```

  This restores old firmware, SPIFFS, EEPROM and SDK state together. Check the
  backup checksum first. An interrupted write can be retried from the UART
  bootloader with stable power; keep backups off-device.
- **After new measurements/configuration changes:** first freeze and back up
  current flash. Extract LittleFS with `mklittlefs -u` and archive its current
  buffer. Restoring the old snapshot alone would lose these newer records and
  settings. To keep pending records on-device, create a SPIFFS image from the
  verified current extracted tree using `mkspiffs -c`, unpack it and byte-compare
  every file, and write it together with the old firmware while held in the
  bootloader. Use the original geometry; stop if it does not fit or cannot be
  verified. Preserve current EEPROM by writing only firmware and FS regions.
  Otherwise arrange explicit receiver-side import before restoring the snapshot.
- **Never boot legacy firmware on a LittleFS partition.** Legacy `SPIFFS.begin()`
  may auto-format it. A firmware-only rollback is unsafe. Replayed records are
  at-least-once, not exactly-once; MQTT QoS 0 means queued, not receiver-acknowledged.
  Reconcile duplicates and delivery at the receiver; do not merge buffers blindly.

## Physical-device validation record (2026-11-29)

Device `84:f3:eb:5b:05:1b` (CP2104 serial `017D30C5`, 4 MiB ESP8266) was
migrated with a non-empty buffer using the layout above:

- Original full flash was backed up, checked against the device's MD5, and
  copied to a second host directory before writes.
- All five files listed above were extracted. With explicit operator approval,
  one joined pair of JSON records was split and a final CRLF was added in a
  separate staging copy: `buffer.json` grew from 812,594 to 812,598 bytes.
  All 1,822 JSON document byte sequences and their order were verified unchanged.
  The other four files were preserved byte-for-byte.
- The LittleFS image was unpacked and compared against the complete staging tree
  before programming. Firmware and filesystem were then checked using a full
  4 MiB device readback. EEPROM/SDK sectors and all other unwritten regions
  matched the original snapshot.
- Firmware SHA-256:
  `146de90377c8b24deeab5d2caeea7789243a4e74f430c0790dfee64fee41b6be`.
- Initial LittleFS image SHA-256:
  `92b8bc6aaca118b1a06279c845993a9f2ad22089f5935d21dd2462515c86b8d2`.
- First boot confirmed `LittleFS mounted (automatic formatting disabled)`,
  BME680 initialization and HTTP server startup. WiFi reached connected state.
  MQTT remained disconnected in the 45-second startup capture; no replay
  completion or receiver delivery was verified during that window.
- After startup, the operator confirmed that the device is up, running and
  responsive. This does not establish receiver-side delivery or completion of
  the remaining storage-full, interrupted-replay and rollback checks.

Private backup artifacts include `flash-before.bin`, `spiffs-before.bin`,
`migration-plan.json`, the original and repaired extracted trees,
`flash-after-verified.bin`, and `flash-result.json`. Keep them outside Git.
This verifies the actual non-empty image transition, not receiver delivery,
storage-full behavior or the complete rollback/restart checklist below.

## Required physical-device acceptance (partially performed)

Host fakes and offline image checks cannot satisfy this gate. Before declaring
#18 complete, record device ID, flash/layout, old/new commits, backup checksums,
buffer byte/record counts and receiver observations:

1. On legacy firmware, cause a controlled network outage and retain a **non-empty**
   buffer with identifiable records. Run sections 1–3; verify byte-identical
   extraction of the converted buffer before writing.
2. Keep the receiver unavailable on first LittleFS boot. Check mount/usage and
   that new samples append without deleting old records. Reset, then restore
   connectivity; verify all identified records arrive (duplicates are possible).
   Confirm the drained log and removal of the file after replay.
3. Repeat a controlled interrupted replay/reboot and a storage-full condition.
   Confirm retained unacknowledged records, explicit append failures and sane
   OLED capacity; run the existing outage/recovery smoke test too.
4. Using the preserved SPIFFS image on a test device, boot the new firmware
   without conversion: confirm the error and unchanged FS bytes with before/after
   partition readback, including a second boot. Do not test this on the only
   copy of production data.
5. Exercise rollback with the matching snapshot before booting legacy firmware.
   Also rehearse preservation/export of newly buffered LittleFS records before
   a later rollback. Archive results; do not claim hardware validation from CI.
