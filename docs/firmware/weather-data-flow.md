# Sending Sensor and GNSS data -> Weather -> APRS, MQTT and log

[ภาษาไทย](weather-data-flow_TH.md)

This document describes how it really works. For the file boundaries of weather, see
[Weather boundaries](weather.md).

## Overview

Each kind of data has one writer and one store of the **latest published value** in `Latest<T>`.
Readers copy it when their own cycle comes. There is no extra task, broker, queue per receiver, or callback
from sensor to network.

- taskSensor owns the rows `sen[]`, which are declared only in `src/sensors/row_table.h`,
  and publishes `fw::sensor::SensorSnapshot` (`include/sensors/snapshot.h`)
- taskGPS owns TinyGPS++ (`gps` is declared only in `src/gnss/parser.h`)
  and publishes `PositionData` (`include/position/data.h`, `include/position/gnss.h`)
- taskAPRS owns the WX cycle, the rain and gust history and `ReportFrame`
  (`include/weather/report.h`, `src/weather/adapter.cpp`)

```mermaid
flowchart LR
    subgraph S["taskSensor"]
        C["SensorCore + rows"] -->|publish| L[("Latest SensorSnapshot")]
    end
    subgraph G["taskGPS"]
        T["TinyGPS++"] -->|publish| P[("Latest PositionData")]
    end
    subgraph A["taskAPRS"]
        R["ReportPlan (one Read guard)"] --> F["ReportFrame"]
        L -->|copyCurrent| F
        P -->|capturePosition| F
        F -->|advance once| H["History + Summary"]
        H --> V["project"]
        F --> V
        V --> X["APRS WX"]
        V --> J["MQTT JSON"]
        F --> W["logWeather"]
    end
    L -->|copy| O["Web / display / telemetry / role logs"]
    P -->|copy| U["UI / tracker / IGate / Digi / BUOY"]
```

## Example of one cycle

A station uses slot 3 to measure temperature, slot 4 to measure humidity, and slot 7 to keep the total rain.
In the previous cycle Weather saw a total of 12.0 mm. In this cycle the total is 12.6 mm.

| Event | Who acts | What changes |
|---|---|---|
| Temperature and humidity answer in one transaction | Sensor | Publishes two rows together as revision 41 |
| The rain counter is ready | Sensor | Publishes revision 42: slot 7 is 12.6 mm, other rows keep their old measure time |
| The WX cycle is due | taskAPRS | Captures the plan under one `Read`, releases the guard, then `copyCurrent` gets revision 42 |
| Advance the history | Weather | `advance` once: adds 0.6 mm of rain and moves the gust window |
| Build APRS, MQTT sample and log | Three formatters | Use the same frame; each selects sample or average by its own rule |
| JSON average every 600 s, or a repeated render | taskAPRS | Uses `project` only: does not advance the history and does not count rain again |
| New data arrives while the text is being formatted | Sensor | Publishes revision 43 and does not change the values in the frame of this cycle |

The same revision means a picture that was published together. Each row may be measured at a different time,
so the time of each row is kept in `Observation`.

## Owners and boundaries

| Owner | Can write | How others use it |
|---|---|---|
| Sensor worker | raw input, calibration, sum, counter, sample, average, validity | Read the published `SensorSnapshot` or `SampleSnapshot` |
| GNSS task | parser, `locationSeq`, fix age and validity bits | Read `PositionData` through `copyLatest` or `capturePosition` |
| Weather in taskAPRS | cycle id, `History`, `Summary`, `ReportFrame` | No one else writes the frame |
| APRS adapter | TNC2 header, object, timestamp, sending into the queue | The TX queue owns its copy after the handover |
| MQTT and logger | topic, JSON format, CSV columns | Read from the frame or a snapshot, then release the lease before I/O |
| Web, display and telemetry | Their own output buffer | Copy a new snapshot on every render; do not keep values across frames |

The old exception remains. After a worker that was resting is deleted, loop withdraws the snapshots with
`withdrawSnapshots()`, so readers get `Empty` until there is a new result. The pulse ISR touches only the
counter. It does not call Weather or a mutex.

## APIs in use

| Contract | Location | Role |
|---|---|---|
| `Latest<T>` | `include/rtos/latest.h` | One static FreeRTOS mutex per owner, one slot, the reader chooses the wait time |
| `ReadStatus { Ok, Empty, Busy, ConfigChanged }`, `Snapshot<T>` | `include/core/snapshot.h` | A value with revision and `publishedMs` |
| `copyLatest`, `requestedInputsVersion` | `include/sensors/snapshot.h` | Copy of the whole set, checks `inputsVersion`, used by the web page |
| `copyCurrent` | `include/sensors/snapshot.h` | The same copy without rows that are over the limit, used for everything that is sent out or logged |
| `capturePosition`, `captureFixQuality`, `kPositionReadWaitTicks = 2` | `include/position/gnss.h` | Waits at most two ticks, then returns Busy |
| `LocationCursor` | `include/position/data.h` | The reader keeps the last `locationSeq` it saw itself |
| `ReportPlan`, `ReportFrame`, `readSensors`, `advanceCycle`, `renderAprs`, `renderJson` | `include/weather/report.h` | The WX cycle of taskAPRS |
| `advance`, `project`, `Summary`, `Cycle` | `src/weather/core.h` | Sans-I/O, tested on the host |
| `logValue` | `include/weather/logger.h` | Value selection rule of the old logger |

Sizes measured on the target: `Readings` 328 B, `SensorSnapshot` 336 B, `Samples` 96 B
and `PositionData` 64 B.

## One WX cycle

1. **Capture the plan.** `captureWeatherPlan` holds `fw::settings::Read` once and copies the 26 slot bindings,
   `requestedInputsVersion()`, `wx_interval`, the fixed position, mycall/ssid/path, comment, object,
   timestamp, send channels, MQTT, `LOG_WX` and the columns of the logger. If `Read` fails while
   `editsAvailable()`, skip the cycle and try again in 10 s.
2. **Release the guard before everything else.** `copyCurrent`, `time()`, allocation, text formatting and I/O
   are done after `Read` is released. The report writes no value back into `config`. An object always has a
   time as the plan says, without changing the value that the user set.
3. **Read the sensors.** `readSensors` copies into the frame only an `Ok` whose version matches the plan.
4. **Select the position.** A fixed position uses the values from the plan. GNSS mode uses `capturePosition`.
   The altitude changes only when SAT > 5 and HDOP < 5 from the same publication.
5. **Advance the history.** `advanceCycle` builds `Cycle{++id, time(), utcDay, rainStorage()}`
   and calls `advance` once. A repeated id or id 0 does not change the state.
6. **Render.** `formatWeatherReport` writes the TNC2 text into `frame.text[500]` with a bounded appender.
   If it exceeds the capacity, it returns length 0. Then the logger uses the same frame, and the MQTT sample
   renders over the same `frame.text`.

The MQTT average cycle every 600 s captures its own plan and snapshot, then uses only `renderJson(average)`.
It does not call `advance`.

## Read status and retry

| Status | Effect |
|---|---|
| `Ok` and the row is valid | Used as new data |
| `Empty`, `Busy` | No history advance, no render, no record. Try again in 10 s |
| `ConfigChanged` or version does not match | Same as Busy, and capture a new plan in the next cycle. New units are not mixed with old samples |
| GNSS `Busy`, `Empty` or no fix | No APRS sending, no record, no history advance. Try again in 10 s. Old coordinates are not used |
| SAT/HDOP row when `captureFixQuality` returns `Empty` | The row becomes invalid; sample, average and averaging window are cleared. Try again in 30 s. The first value after it comes back starts a new average |
| SAT/HDOP row when `Busy`, or another sensor fails to read | Keep the old value and try again in 30 s |
| Value older than the read period plus 30 s (`sampleOverdue`) | The web page still shows it and says that it is old. The display shows `--`. APRS, position telemetry, MQTT and log treat the row as not valid. If no value is left, the report goes out as if there is no valid sensor. A new value brings the row back by itself. The period used is the period at the time the value was read. If the gap is longer than the averaging window, the earlier values do not take part in the average. Rain keeps its total |
| The rain history cannot be allocated | Rain is not counted in that cycle; allocation is tried again |

A failed read leaves the previous frame untouched. The next read captures a fresh plan and snapshot.

When the transmit queue is full, taskAPRS retains one TNC2 line before reusing frame.text for MQTT.
It retries the enqueue after 10 seconds without advancing history, logging or publishing MQTT again.
A settings change, disabling WX or exceeding the report interval or TX age limit discards the pending line.
Only a successful enqueue triggers the TX display. A station with no transmit channels keeps its normal
log and MQTT schedule.

## Rain and gust

- Rain is bound to the `sourceEpoch` of the row. If the slot or epoch changes, set a new base for that row only,
  from the first valid value. That jump is not counted. The 1,440-slot history and the total since midnight
  are kept.
- The same epoch keeps the same base. So a total that the producer keeps across calibration counts only
  new pulses.
- The first source after a new `History` starts counts from 0, by the old rule.
- `advance` does not use `wx_interval`, so the total is not counted twice at the interval edge. The field `r`
  is still the raw row value.
- Gust is the peak of five completed cycles. Busy cycles and renders do not count.
  Changing the channel, averaging mode or sourceEpoch of the gust row starts a new window.
- APRS uses gust and rain from `Summary` for the same revision and inputsVersion.
  Live can use a later revision when the inputsVersion and gust source still match.

## Logger

`logWeather(const WeatherLog&)` uses the same frame as the report and selects values with `logValue`,
which keeps the old logger rule on purpose.

~~~text
sample  if (binding.average && averagerate <= samplerate) || !hasAverage(row)
average otherwise, including when binding.average is false
~~~

This rule differs from APRS and JSON.
The tracker, IGate and Digi logs use `copyCurrent` with the old `*_tlm_avg` rule
(select average when `averagedMs > 0`). If the row is not valid or the snapshot is not ready, the cell is
empty, and the number of columns and the header stay the same. This rule applies to all log files, in place
of the old `0.00` value. If `Read` is not free, the latest copy of the plan of that file is used
(3 x 112 B in `.bss`).

`getRawWx` and `getWxJson` are project-only facades with no caller in the firmware.

## Known limits

- The topic of the MQTT sample still reads `config.mqtt_topic` without holding the guard.
- Stack high-water, time and heap of a real cycle are not yet measured on a board.
