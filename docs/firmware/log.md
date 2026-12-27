# The log in RAM

[ภาษาไทย](log_TH.md)

The logs of the tracker, IGate, Digi and weather are kept in RAM by default. They are not written to flash.
This applies to every env that has `LOG_FILE`. The other envs have no logger.

**The log in RAM is lost completely on a reboot, deep sleep, power loss, a firmware update or a crash.**
A tracker that wakes from deep sleep therefore sees only the rows written since the last wake.
When the log is full, the oldest rows are dropped first.

Turn on `LOG_FLASH` to write monthly files in LittleFS as well. The write runs in the APRS transmit path
of taskAPRS and wears the flash. Earlier board measurements gave a p95 of about 130 ms and a maximum
of 156 ms per tracker row. The revised header check has yet to be timed on hardware.

A change to a column name or sensor unit adds a new header before the next row. Each column uses the
unit of the sensor row. The sole writer, taskAPRS, caches the hash of the filename and header and the
expected file size in RAM for each log type. On restart or an unexpected size change, it checks for
the latest header in a bounded suffix of the file. When uncertain, it repeats the header. CSV readers
should apply the most recent preceding header to each row.

The logger reads the system clock. Only taskGPS adjusts it from GNSS. Speed and course come from
the same snapshot as the position. Both cells are empty for missing GNSS motion and zero for a
fixed station.

## Settings

`config.log` (JSON `logFile`) is a bit mask.

| bit | value | name | meaning |
|---:|---:|---|---|
| 0 | 1 | `LOG_TRACKER` | keep tracker rows |
| 1 | 2 | `LOG_IGATE` | keep IGate rows |
| 2 | 4 | `LOG_DIGI` | keep Digi rows |
| 3 | 8 | `LOG_WX` | keep weather rows |
| 4 | 16 | `LOG_STATUS` | no user |
| 5 | 32 | `LOG_FLASH` | also write the selected rows to the monthly files |

After an upgrade, a device that had the log on stops writing files until bit 5 is turned on, because the old
config does not have this bit. The exception is a device whose mask was already set through `AT+LOG` to include
bit 5. The old files can still be opened, downloaded and deleted on the Storage page.

## Data owners

| part | owner | job |
|---|---|---|
| `storage/log_format.cpp` | the caller | Formats the header and the row into a buffer of limited size. Text that does not fit is dropped as a whole line |
| `storage/log.cpp` | taskAPRS | Holds a workspace of 1,152 bytes, takes the settings, time and position, sends to the store and the file |
| `storage/log_ring.cpp` | `LogStore` | Sans-I/O FIFO. Every row points to its header and to the next row of the same type |
| `storage/log_store.cpp` | storage | RAM allocation, lock and counters |
| `web/log_page.cpp` | AsyncTCP | The table on the Storage page and `/logram` |
| `commands/log_commands.cpp` | the AT caller | `AT+LOGSTAT?` and `AT+LOGREAD=` |

```mermaid
flowchart LR
    REP["tracker, IGate, Digi, weather<br/>reports of taskAPRS"] --> FMT["log_format.cpp<br/>header and row"]
    FMT --> STORE[("LogStore in RAM<br/>PSRAM 64 KiB or 8 KiB")]
    FMT -->|only with LOG_FLASH| FILE[("monthly file<br/>in LittleFS")]
    STORE -->|one line for each lock| WEB["Storage page, /logram"]
    STORE -->|one line for each lock| AT["AT+LOGREAD, AT+LOGSTAT"]
    FILE --> DL["Storage page"]
```

- The first row allocates 64 KiB of PSRAM. Without PSRAM it uses 8 KiB of internal RAM. The memory is held
  until reboot. A device with the log off allocates nothing. If the allocation fails, the row is dropped,
  counted in `NOMEM`, and the allocation is tried again every 10 minutes. APRS transmission continues as normal.
- A reader copies one line at a time under the lock and sends it after releasing the lock. A reader that reads
  in a loop gives way to a new row that is waiting. So for each reader, taskAPRS waits for no more than one line,
  or the skipping of 16 rows.
- Never format text, allocate heap, do I/O or write to the log while holding the lock of the store.
- The web sends one log at a time. A request that overlaps gets 503.

## Web page and AT

- System > Log File has the **Save to flash** box.
- Storage has the **RAM LOG** table, which shows the number of rows and the first and latest time. VIEW shows the
  latest 100 rows. DOWNLOAD gives all rows as `trk-ram.csv`, `igate-ram.csv`, `digi-ram.csv` or `wx-ram.csv`,
  and CLEAR RAM LOG deletes only what is in RAM. If rows are overwritten or deleted during the transfer, the
  last line starts with `#` and gives the number of missing rows.
- `AT+LOGREAD` replies with whole lines only, and gives the number of rows sent and found in the first line. Each
  transport only passes the length it can take to `handleATCommand()`. The rule for cutting rows is in one place
  only, in `log_commands.cpp`. See the [command table](../atCommand.md#log-commands).

## Check results

**MEASURED**: release build compared with the same tree with the log work removed. The unit is bytes.

| board | static RAM | change | Flash | change |
|---|---:|---:|---:|---:|
| t_beam_s3_1w | 79,152 | +288 | 2,359,379 | +8,584 |
| NAWS4-ESP32S3 | 71,624 | +288 | 2,184,379 | +8,388 |
| heltec_htit_tracker | 77,804 | +288 | 2,231,443 | +8,248 |
| t_beam_s3_supreme | 78,732 | +288 | 2,255,935 | +8,536 |
| ttgo-lora32-v1_8MB (no PSRAM) | 84,852 | +288 | 2,614,103 | +8,072 |
| lora-tracker, ttgo-t-beam-v1_2 (no logger) | unchanged | 0 | unchanged | 0 |

The heap that is added at the first row is the workspace of 1,152 bytes and the store of the size given above.
Stack frame on the S3 1W: `logTelemetry` 896 to 544 bytes, `logWeather` 800 to 128 bytes, and `taskAPRS` is
1,360 bytes as before.

Checked on the host (**MEASURED**): with `LOG_FLASH` off, the logger makes no LittleFS call. With it on, the
result of 60,000 random rows matches the old logger byte for byte. A reader of one line in a full ring takes a
p50 of 30 ns, compared with 2,410 ns before, when it had to walk past the rows of the other types.

**MEASURED** on a T-Beam 1W with RF and network off: the time before `pkgTxPush` of WX and tracker has a p50 of
about 2 ms, compared with about 30 ms before, and there is no flash write.

**REQUIRES HARDWARE MEASUREMENT**: lock wait time when a reader collides with a push, a push during a download
through the web, the stack high-water of AsyncTCP, a full ring, the largest free block of a board without PSRAM
after the 8 KiB allocation, and a download through a real browser.
