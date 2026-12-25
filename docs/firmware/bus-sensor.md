# Bus and sensor architecture

[ภาษาไทย](bus-sensor_TH.md)

This document states the design and its reasons.

## Why the work starts with I2C

1. `setup()` calls `initEarlyHardware()` before it reads the config. Some boards use `setupPower()`
   to open Wire or Wire1 for the PMU. NAWS4 does this in `initPowerAfterSettings()`, after the config,
   because a radio can have the reset pin of its PMU. Only then are `initPrimaryI2c()` and `initSecondaryI2c()` called.
   Later the display, RTC and sensors all have a chance to access the same bus.
2. When the master has already started, `TwoWire::begin()` in [Arduino-ESP32 3.1.3](https://github.com/espressif/arduino-esp32/blob/3.1.3/libraries/Wire/src/Wire.cpp#L272-L311)
   and [3.3.6](https://github.com/espressif/arduino-esp32/blob/3.3.6/libraries/Wire/src/Wire.cpp#L276-L315)
   may return true and skip the setup of pins and frequency. So it must be known with which values the bus
   started the first time, and it must be checked again when there is evidence that the pins were moved.
3. The NAWS4 board uses Wire on pins 13/14 and BPF uses Wire on pins 8/9 for the PMU.
   Supreme uses Wire1 on pins 42/41, and T-Beam v1.2 uses Wire1 on pins 21/22.
   See the current values in `Profile::pmu` in `include/board/profiles/`.
   The speed at start may differ from the value that a sensor asks for, and the display may also change the
   speed for a while. So the confirmation of pins is separate from the choice of speed.

## Who holds what

| Data or resource | Owner | How it is used across the boundary |
|---|---|---|
| Values that the user wants | settings under Edit/Read | AT and Web edit the same source; save and reload keep the old format |
| The bus that is really open | one owner per physical bus | Publishes the state after the HAL confirms; checks the bus requester and the identity of the pins before I/O starts |
| Right to use the bus | the mutex or mechanism of that transport | RAII covers only the device transaction; release the lease on every exit path before waiting to rest |
| Values in use for measuring | sensor worker | Holds one snapshot until the end of the transaction, including callback and equation; separates taking new values from a real bus change |
| Measure time, average, read status and retry | SensorCore | Takes time and read results as data; uses one set of storage per row |
| Driver and answers from hardware | device adapter | Confirms bus type, address, channel and readiness; returns the raw result and the error cause |
| Published results | sensor owner | Sends a consistent copy to display, Web, telemetry, WX and log, without passing a pointer to a buffer that is being reused |

## Contracts between components

```mermaid
flowchart TB
    SET["Settings"] --> BIND["board binding"] --> HANDLE["device handle"] --> ADP
    SET --> IN["logical inputs"] --> CORE["SensorCore<br/>no I/O, no clock"]
    CORE -->|"plan(now): ReadRequest"| TASK["taskSensor"]
    TASK --> ADP["device adapter"]
    ADP <-->|lease| OWNER["bus owner"]
    OWNER <--> HAL["HAL"]
    ADP -->|ReadResult| TASK
    TASK -->|"apply(now)"| CORE
    CORE --> SNAP[("published snapshot")]
```

The FSMs share [Machine](../../include/core/fsm.h). Each bus and the sensor worker has its own instance.
System-wide events are not sent through a new task or queue. The parts that work Sans-I/O take time, events
and results from outside. The rules contain no `millis()`, GPIO, Arduino, FreeRTOS or waiting.

### Device handle

The board binding converts the old port number, the pins and the address from the config into a device handle
at the first system start or when new values arrive. `SensorCore` uses only a logical source code
and a measuring channel. It must never select Wire, GPIO or a controller number, or manage a mutex itself.
No hardware pointer is passed through `ReadRequest` or the results.

For example, BME280 at 0x76 and 0x77 on Wire1 use different device handles,
but both point to the same bus owner. If several values are read from 0x76, use a shared read.
The result must never flow to the row of 0x77. Keep the address number in one binding only for the work that
is in use. A config change requires the binding of that device to be checked again before further use.

A protocol written in this project takes the abilities that it needs, such as reading a register or doing a
write followed by a repeated START, through the device endpoint. For a library that requires a `TwoWire*`,
the library glue layer takes the pointer only from a successful lease. Even if the library keeps the pointer,
a lease must be asked for every time the driver is entered. The raw pointer must never be passed out for sensor logic to manage the
lifecycle itself. The same rule applies to the init request, normal reads and error recovery.

### Bus FSM

The lifecycle is kept separately per controller, such as Wire and Wire1.
It starts as Closed -> Starting -> Ready when a successful open is confirmed. If it fails it goes to Failed.
If the bus was already open before but the pins cannot be proven, it is Unverified.
When it is started again, check readiness without opening again. Check the reason of a pin conflict separately
from the disabled state of the requester. Closing one sensor should not cut the power or reset the shared bus
of the PMU and the display.
The real ownership of the mutex decides concurrent use. Avoid duplicate flags and a dispatch on every byte.

```mermaid
stateDiagram-v2
    [*] --> Closed
    Closed --> Starting: RequestStart, controller stopped
    Failed --> Starting: RequestStart, controller stopped
    Unverified --> Starting: RequestStart, controller stopped
    Closed --> Unverified: RequestStart, controller already runs
    Failed --> Unverified: RequestStart, controller already runs
    Starting --> Ready: BeginResult ok
    Starting --> Failed: BeginResult, controller stopped
    Starting --> Unverified: BeginResult, not proven
    Ready --> Failed: bus lost
    Ready --> Unverified: controller not proven
```

The board adapter checks the GPIO limits, the number of controllers and the abilities of each target.
If a new profile uses pins that do not match the bus that is really open, suspend the I/O of that requester
until the new binding can be confirmed. The success of a repeated begin must never be used as evidence of a
remap. Never call end or change the clock as a test
while there are other users. The lease must be released before work that goes across buses.

### Rest and power release of a shared bus

- Open the master once, as the board-approved profile says, and leave the bus idle when there is no work.
  Release the lease after the transaction ends, including the time of reading data that the driver keeps in a
  buffer. Call `Wire.end()` only for end of use or for a recovery in which the owner can confirm the right,
  because [Arduino-ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/i2c.html)
  releases the resources of the controller when end is called.
- Before rest, stop taking new work for the devices that are about to be powered off, and wait for the old
  transfer, including its callback and final result. If work is pending, postpone the rest. Keep the way to
  command the PMU until the power rail change command is done. Check from which rail the bus and pull-ups get
  power, including the case where a device has no power but the signal pins still have voltage. Check the
  circuit and datasheet of the real device before choosing how to isolate or change the GPIO.
- After light sleep, the owner confirms the controller and the pins in use before it gives a lease.
  If the device power was cut, the adapter waits as required, checks only the related devices,
  and restores the values that the chip lost. Keep `Bus Ready` separate from the read readiness of each device.
  On exit from deep sleep, start as a new boot. See [ESP-IDF Sleep Modes](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/system/sleep_modes.html)
- A NACK from a single device is not a reason to reset the whole bus. On a timeout or a stuck signal,
  check the power and the SDA/SCL levels before deciding on a recovery with a limited number of tries, under
  the right of the owner. Never scan all addresses or send clocks to recover the bus while another device is
  using it.
  See [ESP-IDF I2C](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/peripherals/i2c.html)
  and the [NXP I2C specification](https://www.nxp.com/docs/en/user-guide/UM10204.pdf)

For UART, check the physical channel against the users PPP, GNSS, TNC, AT and Modbus before giving a lease.
Keep the USB CDC alias separate from UART0. Keep DE until post transmission is done.
For SPI, confirm the bus host, pins and chip select of the radio, SD and TFT per model.
Keep the FIFO filling and the ISR timing until there is evidence that supports a change.

### Sensor FSM

The worker states control start, ready to read, reading and rest.
The result of a device start or a read is an event that can be checked.
A request that is sent out says the data source, the related rows and the generation of the settings.
When the result arrives, check that it is the request that is being waited for, before computing and advancing
the cycle. A device that can read several values gives its results only to the rows that belong to the same set.
For example, BME280 at different addresses on the same Wire are different devices.
Reading one ADC pin does not advance the time of another pin.

```mermaid
stateDiagram-v2
    [*] --> Boot
    Boot --> AwaitInputs: SetupComplete
    AwaitInputs --> Initializing: BeginInit
    Initializing --> InitPending: IssueInit
    InitPending --> Initializing: FinishInit, Cancel
    Initializing --> Ready: CompleteInit
    Ready --> Initializing: BeginInit, new inputs
    Ready --> ReadPending: IssueRead
    ReadPending --> Ready: FinishRead, Cancel
    Ready --> Parked: Park
    Parked --> Ready: CancelPark
    Parked --> AwaitInputs: Wake
    Parked --> Boot: Wake, setup was not complete
```

The diagram shows Park from Ready, but the worker can rest from any state with no pending request, and
CancelPark returns it to that previous state.

The user can edit the config during a read. Work that has started must release the DE pin, close the gate,
release the bus and finish its result under the old set of data before it accepts the new generation.
A device rest must wait until the same point.
Keep the atomic handoff between loop and the worker.
The worker changes its own state, which prevents two tasks from calling the same FSM.

Use fixed-size space according to the number of slots that exist. Avoid heap during each read.
Keep register conversion and device-specific library use in the adapter.
The core handles equations, averaging, rain counting and scheduling in one place only.
Keep the port numbers, the types of saved data, the units and the special conditions of each sensor as in the
examples with known results.

## Acceptance checks

- The host feeds time and results from simulated devices. Check repeated open, failed start, bus in use,
  config change in the middle of a cycle, rejection of expired results, cancel and resource release.
- QEMU uses real FreeRTOS on S3 and C3. Check the handover between the worker and loop,
  including the case of taking new values while waiting for an ACK, and when network or storage is not ready.
- A real board measures the ADC read frequency, heap, stack, bus hold time and read time under combined load.
  Check the waveforms of the pins and model-specific devices when that hardware is available.
  Keep mock test results separate from results measured on real pins.

## One driver per sensor name or model

Each model has an implementation file named after the model, such as `i2c/si7021.cpp` and
`i2c/ina219.cpp`, even though both use the same address 0x40.
The chip start method, read commands, unit conversion and model-specific error handling are kept in that file.
If one sensor can measure both temperature and humidity, both values are in one driver.
Connecting the same device model on Wire and Wire1 creates separate instances of the same driver.

The shared part assembles the system and distributes work. It keeps only the rules that are used in common,
such as holding the lease for the whole transaction, comparing the identity of data sources,
checking the generation, releasing slots that have no user, and setting the next read time.
Do not put the methods of every chip in one class and then spread only the function bodies over several files.
If there is only constant data and register decoding, use a file named after the model that can be computed
without the HAL. It is not necessary to create a class or a task for every device.

### Choosing the file to change

The file names below are relative to `src/sensors/`.

For SHT, which uses one port but supports several models, `i2c/sht.cpp` owns the search
and keeps the confirmed result per controller. `sht2x.cpp`, `sht3x.cpp`, `sht4x.cpp`
and `shtc1.cpp` hold the model-specific commands and conversions. Only the shared CRC and format are split out
into `sht_profile.cpp`. `temperature_humidity.h` sends a value pair that is fully checked
to the AHT20 or SHT row, as the ticket specifies.

| When you change | Go to | Boundary |
|---|---|---|
| A command or value conversion of an I2C chip | `i2c/<model>.cpp` | Drivers are split by chip name; use instances according to the real sources |
| Register reading of M701, M702 or PZEM | `modbus/m701.cpp`, `modbus/m702.cpp`, `modbus/pzem.cpp` | Each model selects block, word order and scale; `modbus.cpp` holds the lease, DE and ModbusMaster. PZEM reads with function 0x04 and tries 0x03 in the same cycle when the module answers exception 1 or 2, then remembers it per slave (REQUIRES HARDWARE MEASUREMENT) |
| NTC temperature conversion | `ntc.cpp` | Pure equations, used from `adc.cpp` and `fan.cpp` according to the board circuit |
| ADC use and fan control | `adc.cpp`, `fan.cpp` | Combining channels by pin is separate from the duty decision and the LEDC setup on 1W |
| Reading from the board | `battery.cpp`, `cpu_temperature.cpp`, `gnss.cpp`, `logic.cpp` | Use the data source of each board; only declarations are shared through `local_inputs.h` |
| Pulse counting | `pulse.cpp` | Counter in RTC, mux, ISR and read-and-clear are in the same place |
| Deciding which row receives a result | `binding.cpp` | Selects the mask before the transaction is opened; a driver can post results only to rows that the ticket allows |
| Start and read through a port | `sensor.cpp` | dispatch, fixed setup, sending results into core and showing check values |
| Scheduling and publishing results | `worker.cpp`, `core.cpp`, `rows.cpp` | Orders the real work; the worker sends time into core, which computes sample, average and deadline |

`PORT_DS1820` keeps its old behavior when OneWire is enabled: it returns success without reading.
There is no driver yet that talks to a real DS1820, so no file with only an empty placeholder is created.

## Splitting the I2C adapter

`src/sensors/i2c/adapter.cpp` talks to the worker through
`initializeI2cSensor` and `readI2cSensor` only.
The identity of a family and the driver selection come from a header generated from the catalog
([Product line](product-line.md#sensor-identity-and-driver)).
The address selection of rows stays in `sensors/i2c_binding.h`.
Reading data for several rows uses the receivers from `binding.cpp` and the same ticket as that measurement.

### Separate lifetimes

| Data | Owner | Ends or is checked again when |
|---|---|---|
| Pins and frequency at start | I2C owner | The HAL is checked before every lease; the start generation changes only when a start succeeded and the hardware was checked |
| Right to talk to the device | transaction or vendor lease | Ends when the result is read or the command is complete; released before sending ACK |
| The driver itself | adapter of that family | Kept for the whole use of the same source; some libraries must use the same object for the whole boot |
| Chip readiness | per-device data in the adapter | A successful start is checked under a lease that is still valid; checked again after return from a power cut or when the controller restarts |
| Equation, counter, averaging window and read time | SensorCore per row | Uses the row identity and the old reset rule; the whole group is not cleared when only a name changes |

### Data boundaries and memory

Separate by device type, controller number and the address that really takes effect.
Check row data at full width before converting it for the HAL. Do not create one driver per type of value read.
For example, temperature and humidity of BME280 at 0x76 on the same bus use one driver,
while 0x77, or 0x76 on another bus, is a different source.
Pin permission and user rights must be checked every time, even if the driver already exists.

- BME280, BMP280 and CCS811 use the address set in the row.
  While settings change, look at all rows that are still enabled before releasing a slot that has no users left.
  Use a fixed table that holds up to the number of rows that can be enabled at the same time.
  Moving rows or editing coefficients must not create a duplicate device.
- Si7021, INA219, AHT20, ADS1115 and MCP342x have the address defined by the adapter.
  The setting of ADS and MCP is a channel, not a device number.
  Keep drivers with a fixed address per controller that really exists.
  Check the resource release of the library again before destroying or restarting an object.
- SHT keeps the search order of the firmware and binds the type and address that were really found to the
  controller. A search request is not yet a device that answered; an address that is used to tell a status
  must never be sent to the HAL.
  Keep the wait for readiness between probes separate from holding the bus.
- Each family gets its lease through the project `I2cDevice`.
  If a library remembers the Wire pointer, it can be used only while there is a matching lease.
  Keep the master start and the recovery method with the bus owner.
  A device that does not answer should not start the master again.

### Order of init and retry

1. The worker takes a snapshot and finishes the old transaction before it cleans up drivers that are no longer
   used. Release the settings lock before calling a library, allocator or HAL.
2. An init cycle that was tried may end with the device still not ready.
   If a row is enabled or the source changes after that, start the device for real
   under the old read request when it is due. An init ticket must never be issued on top of a read ticket.
3. If it is still not ready, keep the old value and schedule a retry by the 30 s condition.
   If the start succeeds, read at once under the valid lease.
   The first measure time of 10 s after reset and the old schedule of warm wake stay the same.
4. After Mode B creates a new worker, or after the power rail returns in Mode A,
   keep the objects that can be reused, and make a newly checked readiness a condition of reading.
   Cancelling a rest before the power changes, and editing only a name or unit, are not power-off commands.
5. Special commands must keep their old boundary. For example, MCP does a general call reset on Wire0.
   It must not be sent for every additional channel or every time it is busy.
   Confirming the effect of a reset must also consider other devices that share the bus.

### Checks per family

Check again BME/BMP/CCS at different addresses, swapping Si and INA between the two buses,
SHT that probes several times, AHT that has to wait for ready, and channel selection of the external ADC.
Keep mock results separate from real devices. Check failed begin, bus busy, recovery between commands,
warm, cold, POST, reload, enable again and row moves.
Record the number of driver creations and the number that remain after switching beyond the table capacity.
Keep the ADS1115 rules, including gain selection, value conversion and the number of reads.
Check address numbers against the datasheet, and the origin of the settings, before changing.

### Cautions about libraries and addresses

It is not enough to confirm that the system rejects a read with the wrong driver. It must also be confirmed
that the newly set device can be read
when it is ready, and that a failed start does not add one more object in each cycle.

The [TI ADS1115 address table](https://www.ti.com/lit/ds/symlink/ads1115.pdf#page=20)
gives 7-bit addresses from 0x48 (72 in decimal) to 0x4B, according to the ADDR connection. A channel number
must never be stored over the real address.

A check of the local sources of Adafruit Si7021 1.5.3, AHTX0 2.0.6 and ADS1X15 2.6.2
found that destroying the object does not release every internal BusIO.
Reuse must be kept separate from the belief that the chip is still ready after sleep.
Even if the old object is kept, calling begin in some library families may still allocate or free heap.
Check the real numbers separately at start, on a repeated read and at recovery.
