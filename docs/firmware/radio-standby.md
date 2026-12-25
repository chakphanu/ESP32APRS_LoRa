# Radio permission to rest and wake on the T-Beam 1W

[ภาษาไทย](radio-standby_TH.md)

## The T-Beam 1W circuit

GPIO40, active high, turns on the power of the radio. An empty transmit queue does not prove that no SPI
transfer or interrupt is pending. So a rest must always ask the radio library for permission first. The deep
sleep of Mode C uses the same rules.

[Schematic V1.0 pages 3 and 4](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/schematic/T-Beam_1W_V1.0.pdf)
ties GPIO40 to the LDO_EN of the module and to the path that switches on the power from the battery.
GPIO21 controls the LNA, and GPIO1 is DIO1 of the SX1262.
LoRa_IN has another VBUS path through D15, so checking the pin level must be kept apart from measuring the
voltage of the circuit.
The [board manual](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/docs/en/t_beam_1w_sx1262/t_beam_1w_sx1262.md)
defines the receive and transmit path switching and recommends a PA preparation time of more than 800 us.
A rest does not change the transmit power, the waveform or the ramp value of the modem.

## Operating contract

```mermaid
sequenceDiagram
    participant P as Power FSM in loop()
    participant R as radio library
    participant H as rails and CPU
    P->>R: APRS_rest(Hold or Asleep)
    alt OnAir, Receiving or Busy
        R-->>P: refused, no radio rests
        Note over P: RadioBusy, asks again after 1 s
    else granted
        R-->>P: RestClaim for all radios
        Note over P,H: Mode A leaves a radio in use alone. Mode B holds it, with its supply on
        P->>H: cuts the supply of the unused parts, sleeps
        H-->>P: wake: timer, button, PMU or a received frame
        P->>H: restores the rails, waits 100 ms if they were cut
        P->>R: APRS_resume()
        R->>R: reads the pin level, then the frame that woke the device
    end
```

- The Power FSM is the only place that holds the state of the device, and it is the one that asks. The radio
  library answers under its own lock. `APRS_rest(level)` asks and rests in one step. It does not wait for a lock
  or a frame. It rests all radios or none. There is no new task, mutex or queue for the rest.

  | level | chip | used when |
  |---|---|---|
  | `Hold` | keeps working, but nobody commands it | the CPU stops in light sleep |
  | `Asleep` | stops receiving, turns off the PA, rests the switch, then sleeps | the power is cut, or deep sleep |

- The answer `OnAir`, `Receiving` or `Busy` is not an error. The Power FSM defers the rest with
  `Reason::RadioBusy` and asks again in 1 second. `AT+POWERFSM?` shows this reason.
- `RestClaim` holds the permission to cut the power. `tryPowerOff()` refuses when there is no claim of level
  `Asleep`. If the code leaves before the power is cut, the destructor lets the radios work again. Once the power
  is cut, `commit()` passes that duty to `APRS_resume()`, which is called after the power has been stable for
  100 ms. If the power cannot be restored in five tries, the radios go on without waiting.
- During a rest, taskAPRS keeps packets in the queue and still sends through the Internet. It checks the queue
  again after it gets the permission. The frame age of 60 seconds, the digi history and the transmit delay stay
  as before.
- A frame that waits for a radio whose setup failed defers the rest only if the retry comes within 1 second.
  `Hold` keeps the frame. `Asleep` drops it and reports it. So a broken radio does not drain the battery.
- Mode A does not touch a radio that is in use. `APRS_radioInUse()` answers whether there is a radio that is
  turned on, or a driver that is not yet closed. That radio keeps its power and keeps working fully: receive,
  transmit, chip checks and reconfiguration. A received or transmitted frame wakes the system. The power does not
  go off, so TX can start without waiting for a wake. Keeping RX on uses more energy during the rest. The real
  current has not been measured.
- If no radio is in use, request `RadioRest::Asleep` before cutting the power, and call `APRS_resume()` after
  the power is stable. A radio that is turned on during that time wakes the system at once, so that setup does
  not run on a chip without power.
- `include/board/radio_supply.h` tells by which path a rest cuts the power of the radio. The T-Beam 1W uses
  GPIO40. The
  [T-Beam V1.2](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/schematic/LilyGo_TBeam_V1.2-lastest.pdf)
  uses ALDO2 (`LORA_VCC`), and the
  [T-Beam S3 Supreme](https://github.com/Xinyuan-LilyGO/LilyGo-LoRa-Series/blob/master/schematic/T-Beam-S3-Supreme/T-Beam-S3-Core.pdf)
  uses ALDO3. The radio of the T-Beam BPF is not powered by the PMU. It is turned on with GPIO16, which a rest
  does not touch. For the other boards this is still unknown, so Mode A cuts the power as before, without asking
  the radio.
- `rails` in the board profile (`include/board/profiles/`) tells what each AXP2101 power rail feeds on each
  board. `setupPower()` and the rest use the same table. The rest code only says which duties must stay powered.
  Mode A keeps the GNSS and the radios in use, Mode B keeps only the radios in use, and Mode C cuts every rail.
  ALDO3 of the BPF feeds an external connector, so it also stays on in Mode A and B, as it was before.
  Before it turns on a rail, the code reads the voltage that is set in the PMU. If it is not 3300 mV, the code
  sets it and reads it again. If it is still not right, the rail is not turned on.
- Mode B stops the CPU, so it asks the radio every time. A radio in use gets `RadioRest::Hold` and keeps its
  power. A radio that is not in use and has a known power source gets `RadioRest::Asleep` before the power is
  cut. A radio that never lost power works at once after a wake and does not wait for the other rails. Boards
  whose power source is still unknown wait until the power is restored.
- Mode B does not sleep while a USB host is connected to the own USB port of the chip (the USB Serial/JTAG of
  the S3, C3 and C6). That is a board whose USB connector is a port of the chip, whether the console is on that
  port or on UART0. The reason is that the light sleep of ESP-IDF turns off the USB pad without a disconnect from
  the host, so the port can be lost until the cable is plugged in again. The Power FSM defers with
  `Reason::UsbHost`. It asks before it rests the sensors, asks again in the last check before it stops work, and
  asks again in 1 second. When the cable is removed, the next check sleeps as usual. `AT+POWERFSM?` shows this
  reason. Mode A and C do not change. Chips without this port, such as the ESP32, do not ask.
- `usbHostConnected()` in `include/board/sleep_wake.h` calls `usb_serial_jtag_is_connected()` of ESP-IDF, which
  answers from the SOF of the host that a tick hook checks. The hook is registered at system start. No driver has
  to be installed and no monitor has to be open. A charger, a battery and a computer that suspends the port send
  no SOF, so the device can sleep as before. A board that does not have this pad connected, or a build that gives
  the PHY to USB OTG, sees no SOF either (CONFIRMED from source). The C6 does not yet have
  `SOC_USB_SERIAL_JTAG_SUPPORT_LIGHT_SLEEP` in ESP-IDF 5.5, so it must refuse in the same way. After a light
  sleep the answer is "not connected" until the host sends SOF again. The resume of the system postpones the check
  by StandBy Delay (default 60 seconds), so the host has time to enumerate, except when it is set to 0. If a
  computer is plugged in during a sleep, the host may give up the enumeration before the device wakes. Then the
  cable has to be plugged in again while the device is awake. On a T-Beam S3 1W, it does not sleep while a
  computer is connected, and sleeps as usual when there is no host (MEASURED). Real unplugging and plugging of
  the cable is still REQUIRES HARDWARE MEASUREMENT.
- A received frame wakes Mode B on every board. `APRS_wakePins()` tells the pins that go HIGH when a frame has
  been received: DIO0 of the SX127x, and DIO1 of the SX126x, SX128x and FIFO mode. It lists only radios that are
  receiving and are not G3RUH, because the sync word of that mode is only one byte, so noise makes this pin go high
  often (INFERRED, not yet measured). A device that uses G3RUH therefore sleeps in Mode B until the time is up
  or a button is pressed. `gpio_wakeup_enable()` in level mode is used the same way on every chip, because EXT0
  can use only one pin and does not exist on the C3, and `esp_deep_sleep_enable_gpio_wakeup()` works only for
  deep sleep.
- A pin that stays HIGH, or noise, must not keep the device awake all the time. `src/app/false_wakes.h` allows
  two wakes in a row without a packet. After that, every other sleep takes its full time, until a packet can be
  received.
- The PMU pulls its IRQ pin LOW from the first event until the status is cleared. So the status is cleared before
  every sleep, and this pin is not used to wake if it is still LOW.
- ESP-IDF lets every pin of the C3 and C6 float in light sleep (`CONFIG_ESP_SLEEP_GPIO_RESET_WORKAROUND`).
  So `APRS_rest()` keeps the level of NSS, RESET and the antenna switch pins. This has not been measured on a C3
  or C6 board.
- Mode C and the power-off button rest the radio with `Asleep` before cutting the power. `systemRestart()` and
  the low battery case of BUOY cannot be deferred, so they wait at most 10 seconds for a frame with
  `restRadios()` and then go on. A BUOY with a display turns the display off before cutting the power, and does
  not turn it on again in deep sleep.
- A wake on level changes the interrupt type of the radio pin. If it is left like that, the ISR runs without
  stopping. So `RadioWake` disables the interrupt before the sleep, and restores it as rising edge after
  esp_light_sleep_start returns, including the failure path and the timer. See
  [GPIO wake-up of ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.5.2/esp32s3/api-reference/system/sleep_modes.html#gpio-wakeup-light-sleep-only).
  `APRS_resume()` reads the pin level in place of the lost interrupt, so it reads the frame that woke the device
  before it reconfigures.
- The radio work manages the transmit permission from the state of the radio device and the related power
  restore. The fan uses a separate FSM in the sensor worker, which decides from the NTC and commands the PWM.
  The ready state is only information for checking that the fan works. The PA and TX do not read the state,
  temperature or duty of the fan to permit a transmission. The rest and wake of the system hand the permission to
  each domain, which works on its own.

## Code and tests

The rules that order RX, TX, timeout and reconfigure are in `RadioMachine`, which is Sans-I/O.
See the [radio rules](architecture.md#radios-rf1-and-rf2). `txSoon()` in the same file answers whether a frame is
on the air or about to be sent. The test suites `radio_poll`, `radio_pa`, `power_lifecycle` and `restart` cover
resting the radio.

## Not yet measured on a board

- There is a short gap between the last queue check and the time when the SDK stops the other core. A frame that
  enters the queue in that gap may wait until the wake (INFERRED).
- The real levels of DIO1, RESET, BUSY, SPI CS, LNA and the supply, on USB and on battery separately.
- The first frame after a wake and the real time needed before it can be sent. Results from a mock HAL do not
  confirm the electrical properties.
