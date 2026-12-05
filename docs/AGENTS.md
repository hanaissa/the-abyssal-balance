# AGENTS.md — CSEN 701 Embedded System Architecture

**Scope:** All student-authored firmware, headers, drivers, application logic, configuration and build changes in this repository. Applies to every human-directed or autonomous coding agent, subagent, reviewer and delegated implementation task. Read this file before planning or editing. These are repository-owner restrictions derived from the supplied GUC CSEN 701 course materials (Dr. Catherine M. Elias and the tutorial teaching team), not a claim that the university prohibits every unlisted language feature.

**Objective:** Produce correct, safe, understandable undergraduate embedded C that the student can explain and reproduce during evaluation. Prefer the course's actual examples over generic industry architectures. Do not optimize for sophistication, code volume or framework reuse.

## 1. Non-negotiable curriculum gate

1. Use ONLY the language constructs, external functions, macros, types, headers, peripheral APIs and build mechanisms authorized below, within their stated scope. A function being part of ISO C, Pico SDK or FreeRTOS does not automatically authorize it. A wildcard family name never authorizes every member of that family.
2. A new project-defined function, variable, enum member, pin constant, struct, header or source file is allowed if it is implemented solely with authorized constructs and APIs and is necessary for the assigned requirements. This rule does not allow wrapping, aliasing, copying, generating, or indirectly calling a foreign API to hide it. Inspect the complete call chain of any helper being newly adopted or changed. Project-specific register addresses, hardware commands and library dependencies must be verified and must pass this gate; component register values taken from a datasheet are hardware data, not automatically new C functions.
3. **If any proposed construct, call, macro, external type, header, library, build feature, hardware access mechanism or technique is not on the applicable allowlist, STOP before adding or using it. Ask the user for explicit permission first.** Uncertainty is treated as not authorized. If the supplied course files contain a relevant example omitted here, show the exact tutorial/lecture and page, request approval to update this allowlist before use. Do not silently widen the list.
4. Do not assume that a user saying "implement this", "fix everything", "proceed", "run autonomously" or invoking a goal authorizes an out-of-curriculum feature. Only express approval of the named exception and scope counts. Do not treat another agent's approval as the user's approval. If the user cannot respond, leave that part blocked and complete independent, compliant work only.
5. For every approved foreign use, insert a source comment immediately before or beside **each** affected statement, declaration, include, macro, configuration entry or call site. Use the exact marker `NOT IN CURRICULUM` and identify the symbol and reason. A note in a report alone is insufficient. Do not mark ordinary curriculum code as foreign. Do not add the comment to unapproved code as a substitute for permission.
6. Maintain an exception record in the existing project documentation or, if none exists, `docs/curriculum-exceptions.md` when the first exception is approved. Record symbol, reason, approved scope, affected files, and the user's approval reference/date if available. No standing exceptions are presumed. Approval for one usage does not authorize another context outside that scope. Never fabricate approval.
7. Existing code is not proof of curriculum coverage. Do not rewrite unrelated code or silently delete team interfaces. During the initial audit, list existing foreign code and whether it has prior documented approval. Leave unrelated legacy code unchanged; ask before adding, modifying, or newly calling unapproved foreign code. If an existing exception is needed for integration, request approval first. Do not remove safety mechanisms merely to make code appear curriculum-compliant.
8. Hardware safety and project requirements must not be sacrificed to obey a syntactic restriction. If no safe solution exists with the allowlist, stop and explain the conflict, offer the minimal external feature, and request approval. Never create a nonworking or unsafe fallback to avoid asking.

### Required permission request format

> **Curriculum exception approval required**  
> Symbol/feature: `[exact identifier(s) or syntax]`  
> Location: `[file/function]`  
> Why needed: `[concrete requirement]`  
> Curriculum alternative: `[alternative and why insufficient]`  
> Proposed usage and risk: `[small snippet or explanation]`  
> May I use this specific feature in this scope and annotate it as NOT IN CURRICULUM?

Example of the required C comment format **only after approval** (the symbol is intentionally not authorized by this example):

```c
/* NOT IN CURRICULUM: example_external_api; approved by user for this
   driver because the course API cannot meet its timeout requirement. */
example_external_api();
```

Use `// NOT IN CURRICULUM: ...` for one-line C comments, `/* NOT IN CURRICULUM: ... */` for C declarations/blocks, or `# NOT IN CURRICULUM: ...` directly above a CMake/config command. If a macro or helper contains a foreign call, mark the foreign implementation and any newly introduced use that depends on the approved exception; avoid hiding the exception behind a generic name.

## 2. Authority and source evidence

- Official project specification, assigned responsibilities, wiring and interface agreements determine **what** to implement. They do not override the owner’s exception gate without explicit approval.
- Supplied tutorials determine **how** to implement firmware. Lectures determine the concepts, behavioral models and timing analysis. Datasheets and installed SDK headers determine physical limits and actual API signatures, but do not extend the curriculum allowlist.
- Cite the tutorial number and PDF page in planning and review. See §15 for exact filenames. Page numbers refer to the printed PDF pages, not filename numbers.
- Use only the applicable source platform. Tutorial 2 p22 establishes the progression from AVR/Arduino Uno to RP2040. Tutorial 4 p21 establishes Pico SDK as MCAL and student drivers as HAL. Confirm the actual board/SDK from the repo before making hardware changes; do not port an existing project unilaterally.
- Tutorial 7 p27 explicitly identifies its appendices as self-study/project material; the specifically listed APIs from these appendices are authorized. Concepts shown only as diagrams or pseudocode are not automatically executable APIs.
- If exact source evidence is missing, ambiguous, or contradicted by the installed version, report it and seek approval. Do not hallucinate an API, signature, board, timing value or course rule.

## 3. C language allowlist

These categories are authorized for normal student firmware. The list covers the demonstrated core syntax plus the minimal conventional C spelling needed to use the demonstrated types and explicit control flow. Do not use the listed operators for clever, obscure or unsafe tricks. Source references: T2 pp9–18, 31–35, 38–40; T3 pp4,10; T4 pp4–29; T5 p21; T7 pp12–16,25,28–31; T8 pp10–22; T9 pp9–21.

| Category | Authorized constructs / spelling |
|---|---|
| Basic types | `void`, `char`, `short`, `int`, `long`, `float`, `double`, `_Bool`, `bool`; `signed`/`unsigned` integer variants where required for range and formatting |
| Fixed-width and SDK types | `uint8_t`, `uint16_t`, `uint32_t`, `int16_t`, `int64_t`, `size_t`, `uint`; other fixed-width aliases of the explicitly taught `<stdint.h>` family only when needed: `int8_t`, `int32_t`, `uint64_t`. SDK/RTOS types explicitly authorized in §5–9. |
| Boolean and null values | `true`, `false`, `NULL`, `0`, `1` as appropriate |
| Declarations and initialization | Local/file-scope variables, function parameters, simple assignment and initialization, comma-separated declarations/initializers, aggregate initializers, function prototypes, explicit return types, `int main(void)` |
| Qualifiers/storage | `const`, `static`, `volatile` (only for actual observable hardware/ISR access, not synchronization by itself) |
| User-defined types | `struct`, `union` (introduced in T2 p9; use only if clearly justified), `enum`, `typedef`, `typedef enum { ... } name_t;`, member access `.` and `->` |
| Arrays and strings | Fixed-size arrays, indexing `a[i]`, array initializer lists, character arrays, string and character literals, NUL terminator `\0`, escapes `\n`, `\r`, and normal escaped quotes/backslashes needed for literals |
| Pointer operations | `T *p`, `void *`, `const T *`, address-of `&`, dereference `*`, array-to-pointer argument passing, bounded pointer arithmetic, pointer increment, callbacks with explicit typed parameters, `NULL` checks; no unsafe casts to suppress errors |
| Control flow | `if`, `else if`, `else`, `switch`, `case`, `break`, `return`, `for`, `while`, `while (true)`, `while (1)`, `for (;;)`, blocks `{ ... }`; use `default` for defensive invalid-state handling when appropriate (repository safety convention within the taught switch/case pattern) |
| Arithmetic | `+`, `-`, `*`, `/`, `%` for ordinary integer remainder when needed, unary `+`/`-`, `++`, `--`; verify bounds, promotion and division before use |
| Comparison | `==`, `!=`, `<`, `<=`, `>`, `>=` |
| Boolean logic | `!`, `&&`, `||` (short-circuit) |
| Bitwise operations | `&`, `|`, `^`, `~`, `<<`, `>>`, unsigned masks such as `1u << pin` |
| Assignment | `=`, `|=`, `&=`, `^=`; straightforward arithmetic compound assignment `+=`, `-=` as equivalent to explicit arithmetic; prefer explicit statements over chains |
| Conditional expression | `condition ? value1 : value2` (T8 p13); only simple readable selection |
| Conversion and size | C-style casts `(type)`, `sizeof`, `sizeof a / sizeof a[0]` only where `a` is an actual array |
| Literals | Decimal and hexadecimal, floating point, `u`/`f` suffixes, negative values where valid; binary `0b...` is taught as a GCC extension/C23 syntax (T2 p32), prefer hexadecimal or named masks for portability |
| Functions | Ordinary procedural functions, direct calls, arguments and return values, private `static` helpers, explicit pointer parameters, course callback signatures; no recursion by default |
| Preprocessor | `#include`, `#define`, `#ifndef`, `#endif`, object-like macros and header guards, simple named constant expressions, explicitly demonstrated register-access function-like macros only in the platform-reference scope (§10) |
| Comments | `/* ... */` and `// ...` |

Do not treat a heading such as “pointers” as permission for every advanced pointer idiom. No function-pointer tables, generic dispatch, unbounded pointer walks, arbitrary pointer casts, dynamic arrays/VLAs, recursion, varargs definitions, `goto`, `continue`, `do ... while`, additional storage specifiers, atomic operations, compiler intrinsics, inline assembly, attributes, anonymous structs/unions, bitfields, compound literals, designated initializers, macro metaprogramming, `#pragma once`, or additional directives/operators unless the user explicitly approves the particular feature. Ordinary arithmetic/remainder, defensive `default`, signed spellings and common fixed-width aliases listed above are repository-authorized completions of taught categories, not claims that every spelling appears verbatim in a slide. If the user requires literal-token-only enforcement, propose narrowing these entries before use. No C++, classes, templates, STL, exceptions, Rust, Python runtime, or Arduino framework in student firmware without explicit approval.

### C correctness rules (T2 pp11–18,31–38)

- Use fixed-width types for peripheral values and wire data. Use a signed loop counter when descending through zero. Never rely on an assumed `int` or pointer width across AVR and RP2040.
- Carry the length of an array to the function receiving its pointer. Check indexes, sizes, arithmetic overflow and zero denominators. Allocate space for the NUL terminator of a string. Initialize pointers, verify non-null before dereferencing when required, respect object lifetime; never return a local object's address.
- Do not use the heap in student application code by default. RTOS kernel allocations through the approved creation APIs are allowed when needed and checked. Avoid large local arrays and excessive stack use.
- Use bitwise operators for register bits and logical operators for conditions. Prefer named masks instead of unexplained literal values. Check shift width and signedness. Preserve unrelated bits.
- Use clear names and one logical operation per line. Prefer the repository's existing naming/formatting; T4 uses both `motor_control` and `LED_Init`. Neither is universally mandated. Keep braces and indentation consistent. Use short comments describing intent, physical units, polarity, timing, or constraints; no AI-style commentary on trivial lines.

## 4. C standard-library and header allowlist

Only external C library calls explicitly listed here are authorized. Project-defined equivalents may use the core C subset; do not reinvent complex libraries just to avoid approval.

| External function | Usage | Source |
|---|---|---|
| `printf` | Short diagnostics, formatting values, never in interrupt context; avoid timing-critical tasks and allow adequate stack | T2 pp10,13; T7 pp28–30; T8 p22; T9 p10 |
| `strlen` | Length of a valid, NUL-terminated string only | T2 p12 |

`sizeof` is a C operator, not a function. `strcpy` is mentioned on T2 p12 but not invoked in the demonstrated code; it is not authorized as an executable call by this list. `sprintf`, `snprintf`, `scanf`, `sscanf`, `memcpy`, `memset`, `strcmp`, `strncpy`, `strtol`, `atoi`, `malloc`, `calloc`, `realloc`, `free`, `abs`, `pow`, `sqrt`, `ceil`, `floor`, `assert` and other unlisted library calls require permission. Mathematical equations in lectures do not authorize math-library calls.

Authorized standard headers: `<stdint.h>`, `<stdbool.h>`, `<stddef.h>`, `<stdio.h>`; `<string.h>` solely to declare the taught `strlen`. Do not introduce additional APIs just because a header exposes them. Project-owned headers and the SDK/RTOS headers named below are authorized for their stated purposes. Include what is required; use proper prototypes instead of implicit declarations. `printf` format strings must match argument types (`%d`, `%u`, `%p`, `%zu`, `%f`/precision as demonstrated; cast only when needed and safe).

## 5. Target architecture, GPIO and time basics

### Layering (T4 pp21–25)

```text
Application / main.c: behavior, FSM, task coordination, policies
                      |
HAL: student device drivers (.h + .c per device)
                      |
MCAL: Raspberry Pi Pico SDK peripheral API
                      |
RP2040 hardware: GPIO, ADC, PWM, UART, I2C, timer, NVIC
```

- Application code calls semantic device functions rather than manipulating hardware registers, pin polarity or wiring. Course examples that use SDK calls directly in `main` teach standalone peripherals; integrate them into HAL drivers in the actual modular project where appropriate. Application-level timing and approved task APIs may be used directly where needed.
- One public header and one implementation file per device, unless the existing agreed organization differs. Public header contains include guards, prototypes, required types and configurable pin constants; implementation includes its own header first and uses private `static` helpers/state. Preserve team contracts and file names. Do not add a generic registry, virtual device interfaces, custom MCAL, deep inheritance-like structures or excessive file fragmentation.
- The board's GPIO numbers are not physical header pin numbers. RP2040 GPIO is 3.3 V logic, not 5 V tolerant (T4 pp3,6,27). Verify supply, levels, wiring and polarity from actual hardware/datasheet. Never copy example GPIO numbers into real wiring without confirmation.

### Approved Pico SDK GPIO functions (T4 pp5,7,17,23–24; T8 pp11,21; T9 pp17–20)

Header: `"pico/stdlib.h"`; `"hardware/gpio.h"` explicitly referenced in T9 p17. Link: `pico_stdlib`.

| Exact function | Course use |
|---|---|
| `gpio_init(pin)` | Initialize pin as SIO GPIO; verify inactive state before drive |
| `gpio_set_dir(pin, out)` | Select input/output with `GPIO_IN` or `GPIO_OUT` |
| `gpio_put(pin, value)` | Write digital level |
| `gpio_get(pin)` | Read digital input/level |
| `gpio_xor_mask(mask)` | Toggle selected pins via mask |
| `gpio_pull_up(pin)` | Enable pull-up |
| `gpio_pull_down(pin)` | Enable pull-down |
| `gpio_disable_pulls(pin)` | Disable internal pulls |
| `gpio_set_function(pin, function)` | Select taught GPIO alternate functions (`GPIO_FUNC_PWM`, `GPIO_FUNC_UART`, `GPIO_FUNC_I2C`) |

Authorized GPIO symbols/types: `GPIO_IN`, `GPIO_OUT`, `GPIO_FUNC_PWM`, `GPIO_FUNC_UART`, `GPIO_FUNC_I2C`, `PICO_DEFAULT_LED_PIN`, `uint`, `bool`, `uint32_t`; additional IRQ symbols only in §9. `GPIO_FUNC_SPI`, `gpio_put_masked`, `gpio_init_mask`, `gpio_set_dir_out_masked`, `gpio_get_all`, and all other unlisted SDK symbols require approval. Choose a pull configuration based on the circuit; do not enable pull-ups indiscriminately. Keep active-low/active-high translation inside the HAL. Use semantic `is_triggered` functions, not raw voltage meanings in application logic.

### Approved general SDK functions (T4 pp7,13,19,25,28–29; T7 p12; T9 pp9–10,20)

| Exact function | Usage |
|---|---|
| `sleep_ms(ms)` | Simple bare-metal timing or explicitly necessary short electrical delay; not an ISR call and not a substitute for periodic RTOS timing |
| `stdio_init_all()` | Initialize SDK standard I/O where diagnostics are required |
| `tight_loop_contents()` | Idle/terminal loop in bare-metal main |
| `time_us_32()` | Unsigned 32-bit microsecond timestamp; elapsed difference with unsigned arithmetic as in T9 p20 |

Do not introduce `sleep_us`, `time_us_64`, `get_absolute_time`, `absolute_time_diff_us`, busy-wait calls or clock-query APIs without explicit permission, even though useful. The tutorial's discussion of a 64-bit hardware timer is not approval for an unshown SDK function. If millisecond granularity is insufficient, request the appropriate exception.

## 6. ADC, sensors, PWM and actuators

### Sensor/ADC (T3 pp9–17; T4 pp6–13,23–25)

Header: `"hardware/adc.h"` (also shown as `<hardware/adc.h>`). Link: `hardware_adc`.

| Exact function | Usage |
|---|---|
| `adc_init()` | Initialize ADC |
| `adc_gpio_init(pin)` | Prepare analog GPIO |
| `adc_select_input(input)` | Select ADC channel, not GPIO number |
| `adc_read()` | Read one conversion, returns `uint16_t` |

RP2040 12-bit ADC: 4096 codes (0–4095), nominal 3.3 V reference on the Pico; verify actual reference. GP26→ADC0, GP27→ADC1, GP28→ADC2; GP29/ADC3 board-specific/internal on Pico; channel 4 temperature sensor is a taught concept, but unlisted enable APIs still require approval. Do not feed a 5 V signal into the ADC. Resolution `Vref / 4096`, voltage estimate `raw * Vref / 4096`, endpoint scaling `raw * N / 4095` when intentionally mapping full-range codes to `0..N` (T4 p11). State which calculation is used. Do not mix AVR 10-bit 5 V formulas with Pico 12-bit formulas. Avoid integer overflow/truncation, and check sensor range and calibration. A sensor's actual output determines digital vs analog interfacing. Use a named active-level constant, measured against actual hardware; edge-detect when a level must generate only one event. No ADC DMA, FIFO or filtering library without permission.

### Hardware PWM (T4 pp15–19,27–29; L07; T3 pp21–22)

Header: `"hardware/pwm.h"`. Link: `hardware_pwm`.

| Exact function | Usage |
|---|---|
| `gpio_set_function(pin, GPIO_FUNC_PWM)` | Route pin to PWM |
| `pwm_gpio_to_slice_num(pin)` | Identify controlling slice |
| `pwm_set_wrap(slice, top)` | Set TOP |
| `pwm_set_clkdiv(slice, div)` | Set clock divider |
| `pwm_set_gpio_level(pin, level)` | Set compare level |
| `pwm_set_enabled(slice, on)` | Start/stop slice counter; check other channel ownership before disabling |

RP2040 has eight slices and two channels per slice. Pins sharing a channel carry the same waveform; channels in the same slice share frequency. Verify pin conflicts with team wiring before configuration. Standard configuration sequence: pin function, slice, TOP, divider, initial safe compare, enable. Formula `f_PWM = f_sys / (DIV * (TOP + 1))`; duty fraction `CC / (TOP + 1)`. Default 125 MHz clock is the tutorial assumption, not necessarily the repository configuration. TOP 255 gives 256 counts; CC 255 is 255/256, CC 256 is exactly 100% if representable. Clamp or reject out-of-range commands according to the agreed interface, and distinguish user units (percent, 0–255, etc.) from raw compare values. Do not blindly replace a working PWM setup or reconfigure a slice used by another device. No software PWM, DMA, PWM configuration-object APIs, channel-level APIs, or clock APIs unless separately approved.

### L298N DC motor / pump (T3 p22; T4 pp27–29)

The tutorial's reference driver interface is `void motor_init(void)` and `void motor_control(uint16_t speed, bool forward)`. These are **project-defined functions**, not SDK functions. Preserve existing interfaces such as pump commands/status types if the repository has them. The example uses GP8 (ENA), GP6 (IN1), GP7 (IN2), TOP 255, divider 24.4 and approx. 20 kHz at 125 MHz; they are reference values only.

| ENA | IN1 | IN2 | L298N channel behavior (course truth table) |
|---|---:|---:|---|
| PWM | 1 | 0 | Forward direction |
| PWM | 0 | 1 | Reverse direction |
| 1 | equal | equal | Fast brake |
| 0 | X | X | Coast / free stop |

- Confirm actual motor supply, common ground, ENA jumper removal, module ratings, flyback protection and actual direction wiring. Do not drive a motor directly from the MCU. Do not connect the module's 5 V output to a Pico GPIO. The labels fill/drain, forward/reverse must be confirmed against the real mechanics.
- Initialize to an electrically safe inactive state; keep ENA at zero while configuring direction and PWM. If an external circuit can activate a motor before firmware initializes, flag hardware mitigation; software alone is not a guarantee.
- Use explicit GPIO direction and hardware PWM. Validate commands, prevent unexpected activation, preserve stop/error behavior, and clamp/reject speeds per contract. Disable the PWM output (compare zero) before reversing. T4 p29's 1 ms gap is an electrical switching delay, not a sufficient mechanical stop interval. Application must ensure actual motor spin-down before changing direction. Never change direction under applied power. Do not assume coast vs brake is interchangeable.
- Keep actuator ownership clear, including emergency stop and fault handling. No PID, acceleration profile, controller framework or unapproved API merely to look advanced. If real safety/timing requires a missing feature, ask instead of weakening the implementation.

### Course-derived project-defined function examples

T4 pp7,23–29: `object_seen`, `infrared_sensor_init`, `infrared_sensor_is_triggered`, `LED_Init`, `LED_On`, `LED_Off`, `LED_Toggle`, `motor_init`, `motor_control`; T5 p21: `card_scanned` (must be implemented, not imported as SDK). T7: `led_task`, `adc_task`, `print_task`, `read_sensor`, `do_work`; T9: `alarm_callback`, `on_uart_rx`, `gpio_isr`, `blink_cb`. These names are illustrative, not a restriction on valid project-defined names. Never call a sample helper that has no actual implementation in the repository.

## 7. Modeling and application control flow

### FSM (L08; T5 pp7–8,10–21)

Define states `Z`, inputs `U`, outputs `Y`, transition `f`, output `g`, initial state `z0`. Every possible input in every valid state has a defined transition (including staying in state); guards are mutually exclusive. Use `typedef enum`, explicit current state, a switch with cases and breaks, and simple Boolean expressions. Keep initial state safe. The course's Moore output is computed from the current state before transition; Mealy output is computed from current state and input. Preserve that ordering intentionally instead of silently introducing a one-sample difference. Read inputs once per logical sample; do not count a held level as multiple events. Device outputs should be issued through the HAL in the integrated project. No generic FSM library, transition function-pointer array or dynamic event framework.

Example written for this standard, using only authorized syntax (device functions must be implemented locally):

```c
typedef enum { IDLE, ACTIVE } state_t;
static state_t state = IDLE;

void controller_step(bool event)
{
    bool output = (state == ACTIVE); /* Moore: current-state output */

    switch (state) {
        case IDLE:
            if (event) {
                state = ACTIVE;
            }
            break;
        case ACTIVE:
            if (event) {
                state = IDLE;
            }
            break;
        default:
            state = IDLE;
            output = false;
            break;
    }

    device_set_output(output);
}
```

### Statecharts (L09; T6 pp4–5,9–12,17–23,25)

Use hierarchy/superstates only when they simplify behavior. Every sequential region has one active state, while orthogonal regions each have their own active state. Clearly model entry, ongoing (`do`), exit, triggers, guards and actions. On a transition run old-state exit, transition action, new-state entry in that order. Preserve shallow/deep history and broadcast event semantics only where required by the agreed model. Use explicit state variables, flags and switch cases with deterministic evaluation order. Stateflow notation `after(...)`, `in(...)`, `when(...)`, `entry:`, `during:`, `exit:`, `H` and `H*` is modeling notation, not C syntax or an external API. Implement timed transitions with authorized timer/task mechanisms; do not invent callable Stateflow helpers or bring generated code into firmware without approval. Orthogonal states do not automatically require parallel threads or multiple cores.

## 8. Serial communication

### UART (L10–11a; T8 pp7–13; T9 pp17–18)

Header: `"hardware/uart.h"`. SDK peripheral link target `hardware_uart` is the matching dependency for the explicitly taught UART header/API when required by the existing build. T8 p11 explicitly shows USB/UART stdio routing options.

| Exact function | Usage |
|---|---|
| `uart_init(uart, baud)` | Initialize UART, default 8N1 |
| `uart_set_format(uart, data_bits, stop_bits, parity)` | Set matching frame format after init |
| `uart_is_readable(uart)` | Check RX data before polling read |
| `uart_getc(uart)` | Read one character; may wait |
| `uart_putc(uart, c)` | Write one character; may wait |
| `uart_puts(uart, text)` | Write NUL-terminated string |
| `uart_set_irqs_enabled(uart, rx, tx)` | Peripheral RX/TX interrupt enable (T9 p18) |

Authorized identifiers: `uart0`, `uart1`, `uart_inst_t`, `uart_parity_t`, `UART_PARITY_NONE`, `UART_PARITY_EVEN`, `UART_PARITY_ODD`, `GPIO_FUNC_UART`, `UART0_IRQ`. Only the actual board's pin mapping and supported configuration may be used. Match baud, parity, data bits and stop bits; TX→RX, RX←TX, common ground. Standard examples use 115200 or 9600 baud, not mandated. When UART0 is occupied by a device, ensure diagnostics do not corrupt its traffic; route stdio to USB when appropriate. Do not block application timing waiting for a byte without justification. The T9 one-character ISR mailbox example may drop bytes; do not claim it is a lossless receiver. No `uart_write_blocking`, `uart_read_blocking`, `uart_is_writable`, FIFO config or other unlisted UART calls without permission.

### I2C (L11b–12; T8 pp14–22; T7 p25)

Header: `"hardware/i2c.h"`. Link: `hardware_i2c`.

| Exact function | Usage |
|---|---|
| `i2c_init(bus, baud)` | Initialize the controller |
| `i2c_write_blocking(bus, addr, src, len, nostop)` | Write byte array; check result |
| `i2c_read_blocking(bus, addr, dst, len, nostop)` | Read byte array; check result |
| `gpio_set_function(pin, GPIO_FUNC_I2C)` | Assign SDA/SCL function |
| `gpio_pull_up(pin)` | GPIO pull-up API is allowed; use only when appropriate to the physical I2C circuit |

Authorized identifiers: `i2c0`, `i2c1`, `PICO_ERROR_GENERIC`, `GPIO_FUNC_I2C`. Use 7-bit address, not the address byte shifted with R/W. Both lines require appropriate pull-ups and 3.3 V compatibility; internal pull-ups are not necessarily adequate. Verify device addressing and register map. Typical register read: write register with `nostop=true`, then read with `nostop=false` to produce repeated START and final STOP. Check the count of bytes transferred and do not consume invalid data; ensure error handling leaves the bus in a usable state. Hold a shared-bus mutex across the complete transaction including both halves, not separately. Do not invent timeout variants, bus recovery calls or custom bit-banging. If the blocking API cannot satisfy a deadline or safe bus recovery, ask for the necessary exception.

### SPI and other protocols (T8 pp24–25)

SPI is taught conceptually: synchronous, full-duplex, SCK/COPI/CIPO/CS, active-low chip select, shared bus, modes 0–3, no address/ACK. No executable SPI SDK calls are demonstrated in the supplied Tutorial 8. **No `spi_*` function, `hardware/spi.h`, `hardware_spi`, `GPIO_FUNC_SPI`, or SPI-specific external type/macro is authorized until the user explicitly approves the exact symbols.** CAN, USB protocol stacks, wireless networking, PIO and DMA are likewise not automatically authorized by a conceptual mention. USB stdio configuration explicitly shown by the course is allowed. Do not confuse protocol knowledge with permission to import a library.

## 9. Timing, interrupts and FreeRTOS

### Timers and alarms (T9 pp8–10,20–21)

Header: `"pico/stdlib.h"` (course examples). Approved functions:

| Exact function | Purpose |
|---|---|
| `add_alarm_in_ms(ms, callback, user_data, fire_if_past)` | One-shot or callback-rescheduled alarm |
| `add_alarm_in_us(us, callback, user_data, fire_if_past)` | Microsecond counterpart explicitly described on p9 |
| `add_repeating_timer_ms(delay_ms, callback, user_data, &timer)` | Repeating callback |
| `cancel_repeating_timer(&timer)` | Stop repeating timer |
| `time_us_32()` | Microsecond elapsed time/debounce |

Approved types/signatures: `alarm_id_t`; `int64_t callback(alarm_id_t id, void *user_data)`; `repeating_timer_t`; `bool callback(repeating_timer_t *rt)`; `NULL` data where not required. Check alarm creation: positive ID success, zero has special elapsed/no-fire meaning, negative failure; check repeating-timer return status. One-shot callback returns 0 when finished; repeating callback returns true to continue and false to stop. Negative repeating interval is start-to-start; positive is end-to-start. Keep timer objects alive in static or global storage. Never write the free-running RP2040 hardware counter. Use modular unsigned subtraction for elapsed 32-bit timestamps, and reason about wrap and maximum interval. No other alarm pool, absolute-time, raw timer or cancel API without approval.

### Interrupts (T9 pp12–21)

Headers: `"hardware/irq.h"`, `"hardware/gpio.h"`, `"pico/stdlib.h"` and `"hardware/uart.h"` for UART. Match existing SDK build (no extra library without need).

| Exact function | Usage |
|---|---|
| `irq_set_exclusive_handler(num, fn)` | Register IRQ handler |
| `irq_set_enabled(num, enabled)` | Enable/disable NVIC line |
| `irq_set_priority(num, priority)` | Set hardware IRQ priority |
| `gpio_set_irq_enabled_with_callback(gpio, events, enabled, cb)` | Register/enable GPIO interrupt callback |
| `uart_set_irqs_enabled(uart, rx, tx)` | Enable UART peripheral interrupt |

Allowed identifiers: `GPIO_IRQ_EDGE_RISE`, `GPIO_IRQ_EDGE_FALL`, `GPIO_IRQ_LEVEL_HIGH`, `GPIO_IRQ_LEVEL_LOW`, `IO_IRQ_BANK0`, `UART0_IRQ`, `TIMER_IRQ_0`, `TIMER_IRQ_1`, `TIMER_IRQ_2`, `TIMER_IRQ_3`, `ADC_IRQ_FIFO`, `PICO_HIGHEST_IRQ_PRIORITY`. IRQ names listed in T9 p17 do not authorize unshown setup APIs for ADC FIFO or raw timer interrupts. GPIO callback signature `void cb(uint gpio, uint32_t events)`; ordinary exclusive handler `void handler(void)`. Verify event and pin; one callback may handle multiple GPIOs. Clear/acknowledge the actual interrupt source according to the approved API and hardware semantics. Peripheral and NVIC enables must both be correct; the taught GPIO convenience call handles both. Hardware IRQ priority values 0x00, 0x40, 0x80, 0xC0; lower numeric value means higher urgency (distinct from RTOS priorities). Do not overwrite another handler without integration review.

ISR rules: short, bounded, no `sleep_ms`, long `printf`, blocking UART/I2C operations, mutex take, regular FreeRTOS APIs, complex computation or unbounded work. Prefer a simple flag and defer work to main/task. `volatile` makes ISR-modified flags observable but does not make a compound operation atomic, guarantee event delivery, or solve data races. If a flag can lose events or data consistency cannot be guaranteed, propose an approved safe design; ask before introducing a missing synchronization API. T7 p36 refers to `...FromISR` versions generally, but does not enumerate exact callable symbols; every specific unlisted FromISR API (including any required yield macro) needs explicit permission. No custom IRQ registration or compiler intrinsic workarounds.

### FreeRTOS (T7 pp3–4,11–16,25,27–31,36; L13–16)

Use RTOS only if required by the project/task timing; do not force it into a simple driver or replace an agreed existing scheduler. Course configuration is single-core RP2040 FreeRTOS with preemption. Application tasks are `void task(void *pvParameters)` functions, each with a bounded unit of work and a regular blocking point. Initialize shared devices and resources with clear ownership before concurrent access. Never return from a permanent task.

Authorized headers: `<FreeRTOS.h>`, `<task.h>`, `<queue.h>`, `<semphr.h>`; equivalent quoted form if required by existing include setup. Approved type names: `TickType_t`, `QueueHandle_t`, `SemaphoreHandle_t`. Approved constants/macros: `pdMS_TO_TICKS`, `pdPASS`, `portMAX_DELAY`, `NULL`. Other handle types/macros not explicitly listed require approval, even if common. `xTaskCreate` can use `NULL` when no handle is needed.

| Exact external function/macro | Usage | Evidence |
|---|---|---|
| `xTaskCreate(function, name, stack, param, priority, handle)` | Create task; check `pdPASS` | T7 p12,16,30 |
| `vTaskStartScheduler()` | Start kernel after creation | T7 p12,30 |
| `vTaskDelay(ticks)` | Relative blocking delay | T7 pp12–14 |
| `vTaskDelayUntil(&last_wake, period)` | Fixed periodic release | T7 pp14,16,28–29 |
| `xTaskGetTickCount()` | Initialize per-task release timestamp | T7 pp14,16,29 |
| `pdMS_TO_TICKS(ms)` | Convert milliseconds to ticks | T7 pp12,14,16,28–29 |
| `vTaskSuspend(task_handle)` | Deliberate task suspension, described | T7 p13 |
| `vTaskResume(task_handle)` | Resume suspended task, described | T7 p13 |
| `xSemaphoreCreateMutex()` | Create a mutex before scheduling; check non-null | T7 p25 |
| `xSemaphoreTake(mutex, ticks)` | Acquire shared resource | T7 p25 |
| `xSemaphoreGive(mutex)` | Release shared resource | T7 p25 |
| `vTaskSuspendAll()` | Scheduler suspension (NPCS concept) | T7 p25 |
| `xTaskResumeAll()` | End scheduler suspension | T7 p25 |
| `xQueueCreate(length, item_size)` | Create typed-data queue; check non-null | T7 pp28,30 |
| `xQueueOverwrite(queue, &value)` | Latest-value mailbox, queue length exactly one | T7 pp28–29 |
| `xQueueReceive(queue, &value, ticks)` | Block for incoming data | T7 pp28,30 |
| `uxTaskGetStackHighWaterMark(task_handle)` | Stack measurement explicitly named in self-study | T7 p36 |
| `vApplicationStackOverflowHook(...)` | Application-defined RTOS hook named in appendix; use actual installed signature | T7 p31 |

The following are NOT automatically authorized: `xQueueSend`, `xQueueSendToBack`, `xQueuePeek`, `xSemaphoreCreateBinary`, `xSemaphoreCreateCounting`, `xTaskNotify`, `ulTaskNotifyTake`, `vTaskDelete`, `vTaskPrioritySet`, `xTaskCreateStatic`, event groups, software timer APIs, `taskENTER_CRITICAL`, `taskEXIT_CRITICAL`, other synchronization primitives, all unnamed FromISR variants, and SMP/dual-core APIs. This is a non-exhaustive list of disallowed examples; the positive allowlist controls. If the installed FreeRTOS API changes (e.g. a new function replacing `vTaskDelayUntil`), seek approval before switching. Do not force-cast handles or use an unverified prototype.

#### Scheduling rules

- Periodic tasks: document period, worst-case execution time, relative deadline, priority, resource use and blocking; use `vTaskDelayUntil` rather than `vTaskDelay` for fixed release intervals. Avoid busy polling at high priority. FreeRTOS task priority larger number = higher priority; course RM examples label T1 as highest, not the same numeric API convention.
- RM: shorter period → higher fixed priority when the RM model's assumptions hold. For independent periodic tasks with implicit deadlines under ideal preemptive single-core RM, sufficient utilization bound `U = sum(e_i/p_i) <= n*(2^(1/n)-1)`. Exceeding this bound is not proof of failure; perform time-demand analysis. Account for resource blocking, actual overhead and jitter when applicable. Never claim schedulability merely because code compiles.
- EDF: earliest absolute deadline wins; L15/T7 teach the scheduling concept, not a general EDF implementation API. Do not claim default FreeRTOS fixed-priority scheduling is EDF. Do not create a custom EDF kernel or dynamic priority changes without project requirement and approval of any foreign APIs. Aperiodic/sporadic tasks: model release and deadline, use appropriate course concept (background/polling/deferrable server) only when required; no unshown server library.
- Shared devices: mutex with priority inheritance when suitable; data transfer between tasks: queue. A one-element overwrite queue intentionally drops older samples and is not an event history. If all events must be preserved, request missing queue functions rather than misusing overwrite. Never use a mutex from an ISR. Check creation and acquisition before accessing a resource; release on every exit. Keep critical sections short and lock order consistent to prevent deadlock. Scheduler suspension is not a general interrupt lock; never block while suspended. Do not use `volatile` as a substitute for queue/mutex.
- Stack sizes are in stack words (4 bytes on course RP2040 setup). Use justified sizes and check failures; printf needs more stack than simple tasks. Use the course overflow-check option if applicable. RTOS task timing and IRQ priority are separate concepts.

## 10. Platform-specific register reference (not the RP2040 application default)

T2 pp26–40 and T3 pp3–4,10 teach AVR registers and bitwise read/modify/write. T4 pp4,10 presents RP2040 bare-metal excerpts explicitly labeled extra/reference. For an RP2040 project, use Pico SDK unless the user specifically requests a bare-metal exercise and confirms scope. Do not introduce AVR register symbols into RP2040 firmware.

Authorized only for the relevant platform and explicitly required register-level exercise:

| Platform | Source symbols / idioms |
|---|---|
| AVR | `<avr/io.h>`, `DDRB`, `DDRC`, `DDRD`, `PORTB`, `PORTC`, `PORTD`, `PINB`, `PINC`, `PIND`; symbolic pins and the documented set/clear/toggle/test operations |
| RP2040 reference GPIO (T4 p4) | `REG(a)`, `SIO_BASE`, `GPIO_IN`, `GPIO_OUT`, `GPIO_OUT_SET`, `GPIO_OUT_CLR`, `GPIO_OUT_XOR`, `GPIO_OE`, `GPIO_OE_SET`, `GPIO_OE_CLR`, `GPIO_CTRL(n)`, `FUNC_SIO` as locally defined teaching macros |
| RP2040 reference ADC (T4 p10) | `ADC_BASE`, `ADC_CS`, `ADC_RESULT`, `CS_EN`, `CS_START_ONCE`, `CS_READY`, `CS_AINSEL`; local teaching helpers `adc_start`, `adc_sample` (not SDK APIs) |

`GPIO_IN`/`GPIO_OUT` in bare-metal examples are register macros, while in Pico SDK they are direction constants: never mix those definitions. Verify the peripheral's real access semantics; use atomic SET/CLR/XOR registers as shown for RP2040 rather than inappropriate read-modify-write. Do not overwrite a shared register; whole-register initialization only when safe and owned. Excerpts rely on SDK start-up having released peripherals from reset, not complete startup code. Direct addresses beyond the shown references, CMSIS/assembly, and additional registers need approval. A datasheet can confirm the semantics of approved register use, not waive the permission gate.

## 11. Build and configuration allowlist

Use the repository's existing CMake/Pico SDK project structure and target. Do not replace it or change the toolchain version without approval. Include every new implementation file in the target and link the relevant library. CMake commands authorized by T4 p22, T7 p31, T8 pp11,21:

- `cmake_minimum_required`, `include`, `project`, `pico_sdk_init`, `add_executable`, `target_include_directories`, `target_compile_definitions`, `target_link_libraries`, `pico_add_extra_outputs`, `pico_enable_stdio_usb`, `pico_enable_stdio_uart`.
- Course build inputs: `pico_sdk_import.cmake`, `FreeRTOS_Kernel_import.cmake`, `FreeRTOSConfig.h`, `FreeRTOSConfig_examples_common.h`, `FREERTOS_KERNEL_PATH`, `CMAKE_CURRENT_LIST_DIR`, `PRIVATE`, `VERSION`, `C CXX ASM` in the project declaration (not permission to write application C++/assembly).
- Approved dependencies: `pico_stdlib`, `hardware_adc`, `hardware_pwm`, `hardware_i2c`, `FreeRTOS-Kernel-Heap4` when required, and `hardware_uart` as minimal build linkage for the explicitly taught UART API. The UART linkage entry is an implementation-support allowance rather than a literal T8 CMake example. Use existing valid SDK link configuration for GPIO/IRQ/time instead of adding unnecessary targets.
- T7 p31 config identifiers: `configNUMBER_OF_CORES=1`, `configUSE_PREEMPTION`, `configTICK_RATE_HZ`, `configUSE_MUTEXES`, `configTOTAL_HEAP_SIZE`, `configCHECK_FOR_STACK_OVERFLOW`. Confirm the repo's installed kernel support; do not change existing configuration blindly. Course example uses 1000 Hz tick and overflow checking value 2 during development.
- New CMake functionality, libraries, SDK modules or alternate build systems require approval when not listed. Preserve existing generated/vendor import files; do not rewrite or strip dependencies inside them. Normal use of the established build/test tools (shell, compiler, Git read-only, CMake invocation, diagnostics) is not a firmware language exception; this does not authorize destructive commands, dependency installations, flashing hardware or unrelated changes. Ask before actions that need hardware access or affect external/shared state.

## 12. Implementation workflow required of every agent

1. Read this file, all applicable repository/subdirectory instructions, project requirements, existing source, actual wiring/pin map and build configuration. Never let a subagent override the curriculum gate. If repository instructions conflict, report the conflict instead of choosing the more permissive rule.
2. Inspect source references relevant to the task; identify tutorial number/page, allowed APIs, platform, current interfaces and assigned file scope. Do not assume that all lecture material is implemented in this project.
3. Perform a read-only preflight: identify existing unapproved constructs, foreign dependencies, hardware conflicts, incomplete interfaces, timing and safety constraints. Plan the smallest compliant solution. Separate existing foreign issues from newly proposed exceptions.
4. Before editing, list the intended files, API symbols, assumptions, expected behavior, and any required curriculum exception. Request user approval for each new exception; do not write it while waiting. If no exceptions are required, proceed with the requested implementation.
5. Implement one focused change at a time. Preserve unrelated code and public interfaces; ask before breaking changes. Use the exact established SDK signatures from installed headers. Prefer explicit functions and conditions over framework or generic abstraction. Do not add unused features.
6. Review every new or modified line, header, macro, type, call, configuration entry and dependency against the allowlist. Inspect helpers, callbacks and generated changes so a foreign feature cannot be smuggled in. If a new unknown symbol is found, remove/revert only the agent's unauthorized change and ask for permission before reintroducing it. Preserve unrelated user changes.
7. Build with the real project's toolchain; check warnings, signatures and target libraries. Run available tests in scope. Do not claim physical hardware testing unless actually performed. Check timing, startup, shutdown, bounds, invalid commands, transition behavior, pin conflicts and concurrency where relevant.
8. Report modified files, how the code works in plain language, tutorial citations, checks actually run, failures/blockers, hardware tests outstanding, and approved exceptions with annotation locations. Show the student how to explain the code. A successful build is not a substitute for correct wiring, correct control logic or a verified deadline.

## 13. Review and acceptance checklist

Every implementation and review must answer these before claiming completion:

- [ ] All new C language features and external symbols are authorized by the correct section, or approved by the user and annotated at each use.
- [ ] No hidden foreign dependencies, invented functions, implicit declarations or unapproved wrappers. Existing foreign code is documented and not expanded without approval.
- [ ] The design follows the course's application/HAL/MCAL layering and preserves team agreements.
- [ ] Correct board, pin numbers, electrical levels, hardware configuration and units verified; example values are not assumed to be the project's actual values.
- [ ] Drivers start inactive and handle invalid commands and stop/fault conditions safely. Motor reversal is electrically and mechanically safe.
- [ ] ADC/PWM formulas, limits and slice/channel ownership are correct if used.
- [ ] FSM transitions are deterministic, complete and consistent with output timing; no duplicate event caused by a held signal.
- [ ] Serial protocol framing, addressing and transfer results are checked; bus access is coherent.
- [ ] Interrupt callbacks are short and nonblocking, with correct flags/ownership and no unapproved RTOS operations.
- [ ] RTOS periods, deadlines, priorities, stack/heap use, synchronization and blocking are justified when applicable.
- [ ] Build configuration includes required files/dependencies; actual compilation/tests performed or blockers documented.
- [ ] No unrelated edits; every new function is understandable at course level; report contains the exact relevant source pages and known limitations.

**Final response format for agents:** Summary | Course references | Files changed | Allowed APIs used | Exceptions (none / approved + location / pending) | Build and tests | Hardware verification pending | Explanation for evaluation. If a required exception is pending, explicitly mark the affected task BLOCKED, not complete.

## 14. Explicitly prohibited shortcuts

Do not introduce an AI-generated abstraction layer simply because it is a common pattern; do not use libraries that hide electrical or scheduling behavior; do not import unrelated tutorial example projects wholesale; do not copy reference pins or default clock values as actual hardware facts; do not create an alias to disguise a foreign call; do not implement a fake function stub to make a build pass; do not claim every SDK function is covered by the course; do not suppress compiler warnings with unsafe casts; do not use a general-purpose OS or RTOS framework outside the established course/project configuration; do not bypass the user approval gate when autonomous.

This file provides behavioral instructions to agents. It is not itself a compiler/linter, cannot guarantee agent compliance and does not enforce changes from tools that ignore repository instructions. For stronger enforcement, the owner may separately approve a source-audit/lint check derived from these allowlists. Do not install one without authorization.

## 15. Source map — all supplied PDFs

The supplied collection contains 25 uploads: nine tutorials and 16 lecture uploads, including three copies of Lecture 15 (two redundant copies). The internal titles below, not the misleading filenames, identify the course material. Store the PDFs in an accessible reference directory if available; do not assume paths exist in the actual repo. If a referenced PDF is missing locally, ask for it or use this file's explicitly established allowlist without inventing further coverage.

| Ref | Internal title | Uploaded PDF filename | Key implementation pages |
|---|---|---|---|
| T1 | Introduction | `tut1.pdf` | pp4–11 constraints and sense–decide–act |
| T2 | Embedded C and GPIO | `tut2(1).pdf` | pp9–18 C/types/arrays/pointers; p22 platform; pp26–40 AVR and masks |
| T3 | Sensors and Actuators | `tut3(1).pdf` | pp3–5 GPIO/polarity; pp9–17 sensor/ADC; pp21–22 PWM/L298N |
| T4 | RP2040 Introduction | `tut4(1).pdf` | pp3–7 GPIO; pp9–13 ADC; pp15–19 PWM; pp21–25 HAL/MCAL; pp27–29 motor driver |
| T5 | UML and FSM | `tut 5(3).pdf` | pp7–8 formal FSM; pp10–21 examples; p21 C implementation |
| T6 | Statecharts | `tut 6(2).pdf` | pp4–5 actions; pp9–23 hierarchy/orthogonality/history/broadcasting; p25 Stateflow notation |
| T7 | Scheduling, RTOS and Resource Management | `GUC_313_70_70257_2026-11-14T08_00_40.pdf` | pp3–9 timing/RM; pp11–16 tasks; p25 mutexes; pp27–31 queues/build; p36 pitfalls |
| T8 | Communication: UART, I2C and SPI | `GUC_313_70_70257_2026-11-28T07_58_20 (1).pdf` | pp7–13 UART; pp14–22 I2C; pp24–25 SPI concept only |
| T9 | Timers and Interrupts | `GUC_313_70_70257_2026-11-28T07_48_02.pdf` | pp8–10 alarms; pp17–21 IRQs/repeating timers |
| L01 | Introduction to Embedded Systems | `lec1(3).pdf` | System characteristics, real-time constraints, V-Model |
| L02 | Microcontrollers and Microprocessors | `lec2(1).pdf` | Hardware/software layers, processors and I/O |
| L03 | RP2040 Architecture | `lec4(1).pdf` | Board and MCU architecture, datasheet-first approach |
| L05 | Sensors Fundamentals | `lec5(1).pdf` | Signals and sensor interfacing |
| L06 | Sensors and ADC | `lec6(2).pdf` | Measurement and ADC theory |
| L07 | Actuators & PWM | `lec7(1).pdf` | H-bridge, PWM and motor concepts |
| L08 | System Modeling using FSMs | `lecture 8.pdf` | FSM formalism, Mealy/Moore |
| L09 | System Modeling using Statecharts | `lec9(2).pdf` | Statecharts and reactive-system behavior |
| L10–11a | Serial Communication (1) | `GUC_313_64_47036_2024-11-05T08_17_22 (1).pdf` | Communication, UART |
| L11b–12 | Serial Communication (2): I2C | `GUC_313_64_47036_2024-11-09T09_58_06 (1).pdf` | I2C signaling and transactions |
| L13 | Introduction to Multitasking | `lecture 10(2).pdf` | Concurrency and tasks |
| L14 | RTOS Scheduling: RM | `lecture 11(3).pdf` | Fixed-priority scheduling, utilization and TDA |
| L15 | RTOS Scheduling (2): EDF | `lec12(2).pdf`, `lec12(3).pdf`, `GUC_313_61_34517_2023-12-08T20_24_50.pdf` | EDF and aperiodic scheduling; same lecture content |
| L16 | Resource Sharing | `GUC_313_67_58065_2025-12-29T14_41_54.pdf` | Blocking and priority inheritance |

**Coverage limitation:** The supplied PDFs, especially Tutorials 2–9, provide this evidence-based list; no actual project repository, lab source archive, project specification, board wiring or installed SDK/kernel configuration was inspected when drafting this file. Lecture 04 is not separately identified among the supplied internal titles. The allowlist is deliberately conservative, not a claim of exhaustive coverage of all teaching material or a guarantee that every library symbol exists in the installed version. Project-specific values, safety requirements, additional sources and existing exceptions must be checked before implementation. Do not assume authorization merely because an unlisted function is common.

**Core rule: use the course's demonstrated tools and patterns; when in doubt, ask the user BEFORE using a foreign feature and mark each approved use `NOT IN CURRICULUM`.**
