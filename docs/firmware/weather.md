# Weather boundaries

[ภาษาไทย](weather_TH.md)

For how data moves between tasks, see [Sensor and GNSS data flow](weather-data-flow.md).

```mermaid
flowchart LR
    PLAN["ReportPlan<br/>settings of this cycle"] --> FRAME["ReportFrame"]
    SENS[("SensorSnapshot")] --> FRAME
    POS[("PositionData")] --> FRAME
    FRAME -->|advance once per cycle| HIST["History<br/>rain, gust"]
    HIST --> SUM["Summary"]
    FRAME --> PROJ["project()<br/>changes no state"]
    SUM --> PROJ
    PROJ --> APRS["aprs.cpp: APRS report"]
    PROJ --> JSON["json.cpp: MQTT"]
    FRAME --> LOG["logWeather"]
```

## Separated parts

| Part | What it owns | Boundary it should not cross |
|---|---|---|
| include/weather/data.h | WeatherData and the bit of each field | A data type that works in standard C++ |
| include/weather/binding.h | Binding, Plan and fieldCount, 26 slots | Plain data, does not read the config |
| include/weather/report.h | ReportPlan, ReportFrame and the API of the WX cycle | Only taskAPRS uses the frame |
| include/weather/logger.h | LogCell and logValue, with the old logger rules | Sans-I/O, used by storage |
| src/weather/core.h and fields.cpp | readValue from Readings, advance, project, Summary and Cycle | advance once per cycle id; project does not change state |
| src/weather/rain.cpp | Delta rule by sourceEpoch, 24-hour history and total since midnight UTC | Uses the time it is given, and space that the caller owns |
| src/weather/aprs.cpp and json.cpp | Build the payload into a buffer with a capacity and return the length | Take data as const; do not read clock, config or bus |
| src/weather/adapter.cpp | History, latest Summary, cycle id, ReportFrame, rain storage and the old facade | Holds no settings guard during copyCurrent, allocation or text formatting |
| src/aprs/weather_report.cpp | Captures ReportPlan, selects the position, TNC2 header and the MQTT average cycle | No String or heap on the report path |

**Abstraction approach**: use data structures and functions with explicit parameters,
instead of one service per transport or an extra virtual call per field.
The core takes a copied `SensorSnapshot`. The history is state that is passed by reference,
so several stations can be tested separately. The only caller in the firmware is taskAPRS.
`getRawWx` and `getWxJson` are project-only facades with no caller in the firmware.
The TNC2 parts and the MQTT sending stay in the APRS layer as before.

## Rules and tests

- Test all 26 fields. Check the averaging
  period, the pressure value with and without temperature, the five-cycle gust, the rain history of
  1,440 slots and the 86,400-second range, including the case where the history cannot be allocated.
- Keep the old `collect` reference in `tests/weather_core/legacy.*`, to compare the bytes
  of APRS and JSON with the new path.
- Keep the old differences between the APRS report, JSON and the logger. Keep the WX mask rule,
  the use of timestamps and the value selection rule of the logger.
- Test Busy, Empty, ConfigChanged, repeated render without advance, a long text followed by a short one
  in `frame.text`, and rain across calibration and interval edges.
- A value that is over its limit (older than the read period plus 30 s, as in `sampleOverdue`) is not in the
  MQTT report or the log. Each format shows it the same way as a row that is not valid. Rain that falls in
  between is counted once when the counter comes back.
- A sensor of type Current gives a value in A, and Power in W, for every model. The driver converts the chip
  unit itself. The APRS field `I`, the MQTT `Current` and the weather page are in mA; `project` converts in
  one place. The sensor page, the display and the log show these two types with three decimals, as set by
  `readingDigits`. A settings file whose `sensorUnits` key is lower than this version, or missing, is
  converted at load time by `config/normalize.cpp` and then saved once after start-up. The items that the
  user must check are in the [release notes](../release-notes.md).
- Check the formatter without Arduino, and test the adapter with the real caller.
