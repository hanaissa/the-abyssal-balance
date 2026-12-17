# Curriculum exceptions

Owner approval, Step 6, 2026-12-07. Scope is the standalone Camera_Preview
OCR reply and LCD display only.

| Approved use | Location | Reason |
|---|---|---|
| getchar_timeout_us(), stdio_usb_connected() | camera_preview/response.c, read_line | Bounded USB byte reads and disconnect detection |
| image_crc32() and its existing static inline implementation | camera_preview/crc32.h and response.c | Check reply integrity |
| lcd1602_init(), lcd1602_show_lines() | camera_preview/main.c | Initialize the display and replace both visible rows |
| Existing i2c_write_timeout_us(), sleep_us() calls | drivers/display/LCD1602.c | Retain bounded I2C writes and LCD enable/settling timing |

Approval reference: user's explicit four-item Step 6 approval in this session.

## Stage 2 production reuse, 2026-12-07

Approval reference: the owner selected **"Approve these Stage 2 scopes"** in
response to the named three-part curriculum request in this conversation.
This approval permits existing dependencies for the Stage 2 coordinator only;
it does not approve powered pump operation or production camera/OCR transport.

| Approved scope and symbols | Affected files | Reason |
|---|---|---|
| Existing pico-mfrc522 library; spi_init, spi_set_format, spi_read_blocking, spi_write_blocking; hardware/spi.h, hardware_spi, spi0, SPI_MSB_FIRST, GPIO_FUNC_SPI; existing memcpy/memset/memcmp, goto and compound literals | drivers/rfid/RC522.c/.h, CMakeLists.txt, src/StateMachine.c; retained third_party/pico-mfrc522 dependency | Read existing ABWL cards without rewriting the working SPI/library implementation. The course has no listed executable SPI alternative. Production coordinator never provisions cards. |
| lcd1602_init, lcd1602_show_levels, lcd1602_show_lines; existing i2c_write_timeout_us, sleep_us, snprintf | drivers/display/LCD1602.c, src/StateMachine.c | Retain bounded LCD writes, existing electrical timing and level formatting. |
| pump_init and pump_stop only; existing L298N gpio_set_outover, pwm_get_default_config, pwm_config_set_wrap, pwm_config_set_clkdiv, pwm_init, pwm_gpio_to_channel, pwm_set_both_levels, pwm_set_counter, clock_get_hz, busy_wait_us_32; associated existing PWM/clock/override headers, types/constants; retained Pump.c compound literals | drivers/motor/L298N.c, drivers/motor/Pump.c, src/StateMachine.c | Preserve initialization/shutdown safety. Stage 2 never calls pump_apply, pump_start_fill or pump_start_drain. |

RFID vendor implementation remains isolated and unchanged. Comments at its
student-owned adoption sites identify the approved dependency; retained motor
and LCD dependencies are annotated locally. Hardware behavior is unverified.
## Stage 3 manual balancing, 2026-12-08

Approval reference: owner's explicit "Stage 3 ? Scoped Pump Actuation Approval
and Safety Implementation" message in this conversation.

Approved only for manual BALANCING: `pump_apply()` calling existing
`l298n_apply()`, existing nonzero `pwm_set_both_levels()`, existing
`gpio_set_outover(..., GPIO_OVERRIDE_NORMAL)`, and existing
`busy_wait_us_32()` direction-switching delay with associated existing
headers, constants and types. Affected files: `src/StateMachine.c`,
`drivers/motor/Pump.c`, `drivers/motor/L298N.c`.

No penalty/Reset draining, new motor APIs, new PWM algorithms, pin changes or
direction-mapping changes are approved. The existing switching delay does
not establish mechanical stopping. Hardware operation and Reset stop latency
remain unverified. Optional typed safety callbacks and `sleep_ms()` use the
existing curriculum allowlist; the median filter, sample count/spacing and
calibration anchors are retained. LCD servicing reuses the previously approved
formatting and bounded I2C path.

## Stage 4A approved reuse ? Part A extraction

Approval reference: owner's explicit "Stage 4A ? Reuse Camera/OCR Transport
Without Duplicating Code" and "Stage 4A ? Approve Shared Camera Transport and
Synchronization Implementation" messages in this conversation.

Approved reuse includes existing USB/protocol dependencies
`getchar_timeout_us`, `stdio_usb_connected`, `stdio_put_string`,
`pico/stdio_usb.h`, the existing response parser and `image_crc32` including
its `static inline` implementation. It also covers the existing OV7670 camera
implementation/dependencies itemized in sections 1?4 of the Stage 4 audit:
existing PicoCamera C++17, PIO/DMA/IRQ/SCCB/clock dependencies, allocation,
memory operations, sensor callbacks and retained configuration syntax.
This is reuse approval, not permission for new algorithms, USB backends or
vendor modifications. Part A newly adopts only the shared sender's existing
USB/CRC dependencies; other approved production uses remain deferred.

Affected Part A sites: `drivers/camera/CameraTransport.c/.h`, its source
registration in `camera_preview/target.cmake`, `camera_preview/main.c`, and
the existing CRC annotation in `camera_preview/crc32.h`. The frame wire format,
256-byte chunks and CRC algorithm are unchanged. `APP_OK` reports attempted
writes, never verified delivery. Cancellation/disconnect emits no further
payload or normal trailer after detection. The caller releases its frame on
all outcomes; no automatic retry or synchronization is provided in Part A.

The approved SYNC1/SYNC_ACK1/ARM1/READY1 implementation is Part B and must wait
for Part A review. No production reward sequencing, new deadline, powered
recovery, vendor changes or TinyUSB calls are included here.

## Stage 4A Part B ? corrected acknowledged sessions

Approval reference: owner accepted Part A and explicitly approved the corrected
space-separated SYNC1 S / SYNC_ACK1 S / ARM1 S R / READY1 S R / C R handshake
in this conversation. Both identifiers are laptop-generated uppercase 16-digit
hexadecimal values. No image or OCR1 packet format is changed.

Approved existing USB/CRC/camera/parser dependencies from Stage 4A are reused
in CameraTransport, response.c and the standalone preview. The preview also
reuses existing pump_init/pump_stop (including their approved L298N dependencies)
solely for startup/OFF safety, plus the allowlisted GPIO button/UV functions.
No movement, UV enable or production reward sequencing is added. Associated
adoption sites are annotated NOT IN CURRICULUM; vendor files are unchanged.

The owner's earlier explicit Part B permission for PySerial reset_input_buffer
is used only before SYNC1 in laptop/ocr/ocr.py, never after an acknowledgment.
It clears host input only; matching SYNC_ACK1 and READY1 form the barrier.
No TinyUSB calls, additional Pico SDK dependencies, scheduler or threads are
introduced. The new incremental byte collector uses only the existing C subset.

Standalone preview retains its existing two-second request and thirty-second
OCR budgets; the laptop retains its existing 60-second serial-read, 3-second
write and 120-second receive settings. These are not production/gameplay
policies. UNSYNCHRONIZED idle/operator waiting is indefinite but every poll
is bounded. Camera capture and SDK writes still block; cancellation is serviced
before/after capture and between payload writes, not immediately inside capture.

Use laptop/ocr/ocr.py --repeat --port COM3 --no-display for operator-authorized
sessions. Each Enter authorizes a new handshake/capture. Failure never retries;
a later Enter uses new random S/R. Capture-only c/t and legacy one-shot C remain
in the standalone preview's initial diagnostic dispatcher; they cannot bypass
the handshake after entering session mode. OCR recognition/response encoding
and exclusive, non-overwriting image saving remain unchanged.

SYNC received during sending is retained without an acknowledgment until the
sender returns and its frame is released. Cancellation retires current IDs and
partial reply bytes. READY binds both IDs and C is consumed once. Current IDs
and the most recently retired pair are checked; this is stale-transaction
isolation on one ordered connection with a cooperating fresh-ID laptop, not
an authenticated protocol or an unbounded replay database. The existing random
ID collision assumptions remain; all historical-ID replay defense would need
additional protocol/state design and is not claimed here.

## Stage 4B ? production coordinator integration

Owner request: "Proceed toward Stage 4B ? production camera/OCR integration"
in this conversation authorizes connecting the approved existing camera,
USB/CRC/handshake/parser implementations to StateMachine.c. Existing adopted
APIs are annotated at startup, byte polling, capture, frame access/release and
transmission sites. UV uses only the existing allowlisted uv_led_set GPIO path.
Camera owns I2C1: camera_init precedes LCD init, and lcd1602_init_shared_bus prevents
a second initialization without changing the ordinary standalone LCD interface. Existing USB stdio routing is enabled on abyssal_core
as well as the executable, using the existing approved Pico build mechanism;
there are no new SDK/USB backend APIs or vendor changes.

No tolerance, UV settling duration, communication budget, drain criterion or
Reset-completion rule is selected. state_machine_set_reward_budgets explicitly
configures handshake/send/OCR deadlines; defaults remain unconfigured. Only
tests supply synthetic budgets. state_machine_reward_ready requires the current
session and UV already ON: an approved external UV-readiness and feedback
condition must call it before capture. No production source currently supplies
that condition or calls either configuration function. Until configured, correct
submission retains Submitted/Correct! with outputs OFF. After UV ON, readiness
waits remain pending and Reset-serviced; a maximum UV-on policy is unresolved.

Ordinary capture/communication/OCR errors enter READ_FAILED with outputs OFF
and no fabricated text; hardware/input/LCD faults remain latched FAULT. The
existing RESET_COMPLETE interface is preserved for externally confirmed safe
recovery; no automatic completion/draining is added. Real capture and USB writes
remain blocking, with no claim of measured Reset latency. Frame release occurs
after sender return on every capture outcome. Shared sender/parser have explicit
unsupported host I/O paths; host coordinator tests compile their real logic
against mocks. main.c, approved protocol formats and the laptop are unchanged.

Connection idle before SYNC and UV-readiness waiting are explicitly pending,
Reset-serviced conditions, not silently assigned deadlines. The UV ON maximum
and the source of readiness must be approved before deploying this path on
hardware. Current compiled defaults do not enable reward USB/UV automatically.
Tests confirm two games only after externally supplied RESET_COMPLETE; they do
not establish that releasing Reset physically drains or empties the tank.

The existing startup, polling, and reward call sites now live in `src/main.c`.
The recorded approvals continue to cover those same calls and purposes.

## Reset draining and submission tolerance

The owner approved reusing `pump_apply` and its existing L298N PWM path for
Reset draining at 50% with a 10-second safety cutoff as bench settings. The
application commands drain only and stops at calibrated empty, on timeout, or
on a fault. The owner also selected the existing 10-unit tolerance and a
camera reward only for a correct level. The successful reward retains UV until
Reset, with output shutdown on a fault or read failure. Production UV and
camera timing were initially left unconfigured pending hardware validation.

The owner confirmed the emitter is enclosed and requested UV shutdown when the
OCR result is displayed. The initial bench setting uses 100 ms of settling
and a 10-second total UV window, serviced between existing driver calls. The
game announces a correct submission with an allowlisted printf notice so the
laptop can start the existing acknowledged transport. Frame and OCR reply
formats and existing scoped USB calls are preserved.

## Milestone 3 RTOS, 2026-12-17

Approval reference: owner's message "u can add not in curiclum code but just
give me a brief explanantion on what it does". The tutorial primitives are
used everywhere else (tasks, vTaskDelayUntil, queues, mutexes). Round 3
replaced xQueuePeek and xTaskGetSchedulerState with course APIs.

| Approved use | Location | What it does |
|---|---|---|
| stdio_usb_connected(), getchar_timeout_us() | src/AppRtos.c usb_task, src/main.c, drivers/camera/CameraTransport.c | USB versions of uart_is_readable / uart_getc (Tutorial 8). USB is the only link to the laptop without extra hardware. |
| xQueueSend() | src/AppRtos.c, LCD queue and USB byte queue | Same queue as Tutorial 7 but adds to the back instead of overwriting, so no LCD message or laptop byte is lost. |
| gpio_set_drive_strength(12 mA) | drivers/water/WaterLevel.c | The water sensor needs more than the default 4 mA; the calibration table was measured at 12 mA. |
| FreeRTOS-Kernel V11.1.0 (vendored) | third_party/FreeRTOS-Kernel, CMakeLists.txt | The RTOS itself, RP2040 port and heap_4. |
