# Integration plan

1. Confirm wiring and electrical levels, especially the PCF8574T LCD backpack and OV7670 camera.
2. Implement and demonstrate each driver through its independent test target.
3. Keep pump output disabled until L298N supply, grounds, flyback protection, and emergency-stop behavior are verified.
4. Integrate initialization in a defined order, then add cooperative periodic tasks using Pico SDK timing.
5. Connect state-machine events only after module contracts and tests are stable.
6. Treat camera/OCR as a feasibility track: the RP2040 may capture data, but OCR may require a second processor or host service.

Risks: camera GPIO/timing budget is unknown; LCD voltage compatibility is unverified; sensor calibration is unknown; current stubs do not claim hardware functionality.

## Stage 2 software integration, 2026-12-07

`src/main.c` now defines only `main()`: it initializes the machine, calls
`state_machine_start()`, and repeats `state_machine_poll()`. All application
decisions remain in `StateMachine.c`. Startup initializes the existing pump
driver in its stopped state, initializes UV OFF, then buttons, water sensor,
potentiometer, RFID and LCD. There is no camera capture or OCR transport in
this stage. The LCD initializes I2C1 until camera ownership is integrated later.

The coordinator reads an RFID target directly on the calibrated 0..1000 scale,
reads calibrated sensor levels, observes the existing potentiometer command,
and shows target/current levels. A Submit uses a fresh, valid sensor snapshot.
`state_machine_set_tolerance()` must be called with an explicitly agreed value
before submissions can be evaluated. Startup does not use the legacy tolerance
macro or select a replacement value. Tests use explicitly labeled synthetic
tolerances, which are not project defaults.

Every coordinator iteration stops pumps and keeps UV OFF. No fill/drain/apply
command is called, including after a successful comparison. Fault reporting
requests shutdown before writing an LCD message. Raw Reset is checked around
driver operations; no maximum response latency is claimed. Reset remains in
`STATE_RESETTING` until an externally verified `RESET_COMPLETE` event. Failure
recovery remains pending. No penalty, empty threshold, drain duty or duration
has been selected.

Hardware calibration is deferred. The existing dry/half/three-quarter/full
ADC constants remain unchanged and provisional; only actual sensor samples are
converted. RFID values 500, 750 and 1000 are never ADC-converted. The ABWL byte
layout is unchanged, and target read/provision validation now uses 0..1000.

Host integration tests run the actual water calibration, potentiometer mapping,
button debounce and UV functions against simulated ADC/GPIO. RFID transactions,
LCD output and pump interfaces are mocked. A separate test exercises the actual
ABWL decoder, including 500/750/1000 records and malformed records. Pump mocks
reject/count any movement API call; UV GPIO mocks record any enable attempt.
These checks do not verify physical wiring, level accuracy, flow or UV switching.

After configuring the existing host build, run:

```powershell
cmake --build build-main-host
.\build-main-host\tests\StateMachine_Test.exe
.\build-main-host\tests\Stage2Integration_Test.exe
.\build-main-host\tests\RFIDTargetRecord_Test.exe
.\build-main-host\tests\WaterLevelConversion_Test.exe
ctest --test-dir build-main-host --output-on-failure
```

The four named executables run directly; CTest retains the five previously
registered tests. Production reuse approval is recorded in
`docs/curriculum-exceptions.md`. The newer Team 12 diagram remains a provisional
integration baseline. Powered pump integration, reward/UV timing, production
USB/OCR integration and final recovery behavior are outside Stage 2.
