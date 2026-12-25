# Reading sensor data from pins and local sources

[ภาษาไทย](local-sensors_TH.md)

Read this together with [Bus and sensor limits](bus-sensor.md).
All sources run on the same sensor worker. There is no separate task or engine per model.

## Pulse counter channels and digital pins

Separate RTC counters are used for CNT0 and CNT1. One channel can add up pulses from several pins.
The result of CNT and LOGIC goes to the first enabled row of each port.
`tests/sensor_pulse` and `tests/sensor_binding` guard this meaning.

```mermaid
flowchart TB
    PIN(["pins of CNT0 / CNT1"]) -->|rising edge| ISR["ISR<br/>only counts"]
    ISR --> CNT[("RTC counter<br/>under pulseMux")]
    CFG["settings snapshot"] --> PLAN["planPulses()<br/>pins for each channel"]
    PLAN -->|release first, then attach| PIN
    CNT -->|read and clear| ROW["first enabled row<br/>of the channel"]
    ROW -->|rain| SUM["sum"]
    ROW -->|other types| RATE["pulses per second"]
```

### Division of responsibility

- `src/sensors/worker.cpp` takes a complete snapshot, closes the settings guard
  and waits for the previous transaction to end before it changes the leases. GPIO must never be changed from
  the Web or from an ISR.
- A policy that is tested Sans-I/O computes the set of GPIO that CNT0 and CNT1 need
  from the enabled rows in that snapshot. It checks the whole number before converting it to a pin.
  It does not decide from label, row order, average or equation.
- `src/sensors/pulse.cpp` holds the mux, the counters, the ISR and the set of sources that the worker accepted.
  The board adapter manages pin leases, checks the HAL and controls interrupt registration.
  A GPIO that is really used must pass the board pin rules and the shared reservation with UART/ADC.
- When a new configuration is loaded, stop using the removed pins before asking for other pins.
  Release the pins that must go to the ADC before the ADC sync, and then ask for the pins that the ADC has just
  released. During initialization, start a pin when its turn really comes and check the rows that already
  started. In Ready, bind new pins as soon as the config is accepted, without waiting for the next sample
  cycle.
- Never count as ready until the lease and the setup are fully checked. Never send zero in place of a missing
  pin. A failed lease request must not block the reading of other sensors.
  Keep the old deadline of the worker and schedule the retry by the success of each request.

### Rules for repeated or changed config

| Situation | Rule used and reason |
|---|---|
| Several rows with the same channel and pin | Register once, keep the callback until there is no user |
| Several pins in one channel | Add up the edges of all pins, independent of the row that asks to read |
| One pin in both CNT0 and CNT1 | Reject the conflicting setting, because the HAL has one callback slot per pin. It is not silently given to the one that registers later |
| Only the name, unit or equation changes | Do not change the ISR or clear the pending raw count. Keeping the total in the row is the job of core, by the old rule |
| The set of pins that are counted together changes, or the channel is closed | Clear raw of the changed channel only, after the old callback is stopped, so that pulses of different sets are not mixed. If only some pins change, the pending total of the kept pins may be lost too, because the counter cannot separate the source per pin |
| Wake or create a new worker with the same set of pins | Do not detach and do not clear only because the lifecycle changed. Check again that the tag is still there, keep the RTC and the counter position. There is no guarantee that the CPU counts edges during light sleep |
| Converting raw to a value | Types other than rain give pulses per second over the real time since the previous read. The time starts again when the pins are fully bound, when the worker starts, and on wake from rest. Pulses before that time are not counted in the rate, but rain still gets all of them and counts them once. A period shorter than 1 second is not yet due for reading |
| Start after deep sleep | The first time a config is received, do not clear the RTC counter because of a comparison with empty RAM state. The old RTC data has no pin identifier, so the origin of a total from before reboot cannot be confirmed when the config has changed |

### Stopping callbacks and posting results

Arduino-ESP32 3.1.3 and 3.3.13 use one callback table per pin.
`attachInterrupt` and `detachInterrupt` return no success result.
In [ESP-IDF 5.3.2](https://github.com/espressif/esp-idf/blob/v5.3.2/components/esp_driver_gpio/src/gpio.c)
and [5.5.2](https://github.com/espressif/esp-idf/blob/v5.5.2/components/esp_driver_gpio/src/gpio.c),
the ISR reads the table without holding the spinlock of handler add and remove for the whole callback.
[GPIO HAL](https://github.com/espressif/esp-idf/blob/v5.5.2/components/hal/gpio_hal.c)
disables and clears the interrupt status of that pin only, but a callback on the other core may have already
started.

The adapter uses the return results of IDF for adding and removing the handlers that it owns.
It disables the interrupt first and waits for a callback that is running on another core to finish,
through [ESP-IDF IPC](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/system/ipc.html),
only when needed on the path that changes a binding. It does not hold a data lock or the settings guard while
waiting. It does not remove the shared service of the radio or the encoder.
If the stop fails, keep the old lease to handle it further, do not announce a new binding,
and do not remove the handler of another device.

Keep the ISR only for adding to the counter under the mux.
Read-and-clear must not eat a pulse that arrives while the result is being posted.
When a ticket is rejected, the total must not be lost, and a value that the ISR added in between must not be
overwritten. Depositing the total in the row, keeping the rain total and reading the WX history have separate
owners.

## Other data sources

- The chip temperature is read through `src/board/tsens.cpp` in one place, which holds the handle and mutex
  for sensor, Web and telemetry. A value that is not finite or failed to read is not used.
- SAT/HDOP come from the snapshot of the GNSS task through `captureFixQuality()`
- The battery voltage comes from `measureBattery()` of the board
- LOGIC uses the first enabled row, and does not read a pin that is used to control another device
- DS1820 has no driver yet. The port number is kept so that old settings files still work

Edges, latency and counting after wake are not yet measured on a real circuit.
